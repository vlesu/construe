// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/eval_common.h"
#include "regen/hole_tables.h"
#include "regen/owned_groups.h"
#include "sketch/data.h"

#include "base_geom/geom2.h"
#include "kernel/algorithms.h"
#include "kernel/kernel_boolean.h"
#include "kernel/kernel_build.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_mass.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_topology.h"
#include "kernel/profile_build.h"
#include "base_util/number_format.h"
#include "kernel/kernel_fwd.h"
#include "regen/regen.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <map>
#include <numbers>

namespace construe::regen {

using namespace detail;

namespace {

Motion3 frameInverse(const ConnectionFrame& f) {
    Motion3 m;
    m.R.row(0) = f.X.transpose();
    m.R.row(1) = f.Y.transpose();
    m.R.row(2) = f.Z.transpose();
    m.t = -(m.R * f.O);
    return m;
}

std::string partOfName(const PartState& v, const std::string& name) {
    std::string best;
    for (const auto& p : v.assemblyParts)
        if (name.size() > p.path.size() && name.compare(0, p.path.size(), p.path) == 0 && name[p.path.size()] == '/' &&
            p.path.size() > best.size())
            best = p.path;
    return best;
}

struct Face {
    const kernel::Shape* shape = nullptr;
    int face = -1;
    int entry = -1;
};

std::optional<Face> resolveFace(const kernel::Kernel& k, const PartState& v, const std::string& name, std::optional<Error>& err) {
    const auto r = resolveRef(k, v, name, naming::EntityKind::Face, SplitPolicy::None);
    if (r.fate != naming::RefFate::Resolved) {
        err = r.error(name);
        return std::nullopt;
    }
    const auto& fe = v.names.faces.at(r.entities.front().index);
    return Face{&v.bodies.at(fe.body).shape, fe.face, r.entities.front().index};
}

std::optional<int> resolveEdgeEntry(const kernel::Kernel& k, const PartState& v, const std::string& name, std::optional<Error>& err) {
    const auto r = resolveRef(k, v, name, naming::EntityKind::Edge, SplitPolicy::None);
    if (r.fate != naming::RefFate::Resolved) {
        err = r.error(name);
        return std::nullopt;
    }
    return r.entities.front().index;
}

std::vector<int> faceEdgeEntries(const PartState& v, int entry) {
    std::vector<int> out;
    const int body = v.names.faces.at(size_t(entry)).body;
    for (size_t i = 0; i < v.names.edges.size(); ++i) {
        const auto& e = v.names.edges[i];
        if (e.body == body && (e.f1 == entry || e.f2 == entry)) out.push_back(int(i));
    }
    return out;
}

double faceOuterRadius(const kernel::Kernel& k, const PartState& v, int entry, const ConnectionFrame& F) {
    auto rad = [&](const Point3& p) {
        const Vec3 d = p - F.O;
        return (d - d.dot(F.Z) * F.Z).norm();
    };
    double out = 0;
    for (int ei : faceEdgeEntries(v, entry)) {
        const auto& e = v.names.edges[size_t(ei)];
        const kernel::Shape& shape = v.bodies.at(size_t(e.body)).shape;
        const auto ci = kernel::geometry(k).edgeCurve(shape, e.logical);
        if (ci.kind == kernel::CurveInfo::Kind::Line) {
            out = std::max({out, rad(ci.p1), rad(ci.p2)});
        } else if (ci.kind == kernel::CurveInfo::Kind::Circle) {
            out = std::max(out, rad(ci.center) + ci.radius);
        } else {
            for (int j = 0; j < 16; ++j) {
                const double a = j * std::numbers::pi / 8;
                kernel::CurveSet q;
                q.edge = e.logical;
                if (auto p = kernel::geometry(k).extremePoint(shape, q, std::cos(a) * F.X + std::sin(a) * F.Y)) out = std::max(out, rad(*p));
            }
        }
    }
    return out;
}

kernel::Profile polygonProfile(const Plane& pl, std::vector<Point2> poly) {
    if (geom2::signedArea(poly) < 0) std::reverse(poly.begin(), poly.end());
    std::vector<Point3> world;
    world.reserve(poly.size());
    for (const Point2& q : poly) world.push_back(pl.toWorld(q));
    return kernel::polygonProfile(pl, world, 1);
}

using ProfileArcs = std::map<size_t, Point2>;

ProfileArcs arcsOf(const Json& d) {
    ProfileArcs out;
    if (d.contains("arcs"))
        for (const auto& a : d["arcs"]) out[a["to"].get<size_t>()] = Point2(a["through"][0].get<double>(), a["through"][1].get<double>());
    return out;
}

kernel::Profile arcProfile(const Plane& pl, std::vector<Point2> poly, ProfileArcs arcs) {
    if (arcs.empty()) return polygonProfile(pl, std::move(poly));
    std::vector<Point2> withArcs;
    for (size_t i = 0; i < poly.size(); ++i) {
        if (const auto it = arcs.find(i); it != arcs.end()) withArcs.push_back(it->second);
        withArcs.push_back(poly[i]);
    }
    if (geom2::signedArea(withArcs) < 0) {
        const size_t n0 = poly.size();
        std::reverse(poly.begin(), poly.end());
        ProfileArcs ra;
        for (const auto& [to, m] : arcs) ra[(n0 - to) % n0] = m;
        arcs = std::move(ra);
    }
    kernel::Profile prof;
    prof.plane = pl;
    const size_t n = poly.size();
    for (size_t i = 0; i < n; ++i) {
        const Point2 a = poly[(i + n - 1) % n], b = poly[i];
        kernel::Segment3 s;
        s.id = "s" + std::to_string(i + 1);
        const auto it = arcs.find(i);
        if (it == arcs.end()) {
            s.kind = kernel::Segment3::Kind::Line;
            s.p1 = pl.toWorld(a);
            s.p2 = pl.toWorld(b);
        } else {
            const Point2 m = it->second;
            const double ax = a.x(), ay = a.y(), bx = m.x(), by = m.y(), cx = b.x(), cy = b.y();
            const double dd = 2 * (ax * (by - cy) + bx * (cy - ay) + cx * (ay - by));
            const double ux = ((ax * ax + ay * ay) * (by - cy) + (bx * bx + by * by) * (cy - ay) + (cx * cx + cy * cy) * (ay - by)) / dd;
            const double uy = ((ax * ax + ay * ay) * (cx - bx) + (bx * bx + by * by) * (ax - cx) + (cx * cx + cy * cy) * (bx - ax)) / dd;
            const Point2 c(ux, uy);
            const bool ccw = (m.x() - a.x()) * (b.y() - a.y()) - (m.y() - a.y()) * (b.x() - a.x()) > 0;
            s.kind = kernel::Segment3::Kind::Arc;
            s.center = pl.toWorld(c);
            s.radius = (a - c).norm();
            s.start = pl.toWorld(ccw ? a : b);
            s.end = pl.toWorld(ccw ? b : a);
            s.reversed = !ccw;
            s.p1 = pl.toWorld(a);
            s.p2 = pl.toWorld(b);
        }
        prof.outer.segments.push_back(s);
    }
    return prof;
}

std::vector<Point2> points(const std::vector<std::pair<double, double>>& v) {
    std::vector<Point2> out;
    for (const auto& [a, b] : v) out.push_back(Point2(a, b));
    return out;
}

Result<kernel::OpResult> revolveTool(const kernel::Kernel& k, const ConnectionFrame& f, const std::vector<std::pair<double, double>>& rz,
                                     const ProfileArcs& arcs = {}) {
    Plane pl;
    pl.origin = f.O;
    pl.x = f.X;
    pl.y = f.Z;
    pl.normal = f.X.cross(f.Z);
    return kernel::build(k).revolve(arcProfile(pl, points(rz), arcs), kernel::Axis{f.O, f.Z}, kernel::RevolveExtent{kernel::RevolveExtent::Kind::Full, 0});
}

Result<kernel::OpResult> boxTool(const kernel::Kernel& k, const ConnectionFrame& f, const std::array<double, 6>& b) {
    Plane pl;
    pl.origin = f.at(0, 0, b[4]);
    pl.x = f.X;
    pl.y = f.Y;
    pl.normal = f.Z;
    const std::vector<Point2> poly{Point2(b[0], b[2]), Point2(b[1], b[2]), Point2(b[1], b[3]), Point2(b[0], b[3])};
    kernel::Extent e;
    e.kind = kernel::Extent::Kind::Blind;
    e.depth = b[5] - b[4];
    return kernel::build(k).extrude(polygonProfile(pl, poly), e, false);
}

struct ToolGeom {
    enum class Kind { Revolve, Box, Prism } kind = Kind::Revolve;
    std::vector<std::pair<double, double>> pts;
    ProfileArcs arcs;
    std::array<double, 6> box{};
    double twist = 0;
};

ToolGeom geomOf(const solutions::CutPlan& c) {
    ToolGeom g;
    g.kind = c.revolve ? ToolGeom::Kind::Revolve : c.prism ? ToolGeom::Kind::Prism : ToolGeom::Kind::Box;
    g.pts = c.polygon;
    for (const auto& [i, m] : c.arcs) g.arcs[i] = Point2(m.first, m.second);
    g.box = c.box;
    g.twist = c.twist;
    return g;
}

ToolGeom geomOf(const Json& d) {
    ToolGeom g;
    if (d.contains("revolve")) {
        for (const auto& v : d["revolve"]) g.pts.emplace_back(v[0].get<double>(), v[1].get<double>());
    } else if (d.contains("prism")) {
        g.kind = ToolGeom::Kind::Prism;
        for (const auto& v : d["prism"]["profile"]) g.pts.emplace_back(v[0].get<double>(), v[1].get<double>());
        g.box[4] = d["prism"]["z"][0].get<double>(), g.box[5] = d["prism"]["z"][1].get<double>();
        g.twist = d["prism"].value("twist", 0.0);
    } else {
        g.kind = ToolGeom::Kind::Box;
        for (int a = 0; a < 3; ++a)
            for (int b = 0; b < 2; ++b) g.box[size_t(2 * a + b)] = d["box"][std::string(1, char('x' + a))][b].get<double>();
    }
    g.arcs = arcsOf(d);
    return g;
}

void toolFields(const ToolGeom& g, Json& j) {
    auto pairs = [](const std::vector<std::pair<double, double>>& v) {
        Json a = Json::array();
        for (const auto& [x, y] : v) a.push_back(Json::array({x, y}));
        return a;
    };
    if (g.kind == ToolGeom::Kind::Revolve) {
        j["revolve"] = pairs(g.pts);
    } else if (g.kind == ToolGeom::Kind::Prism) {
        j["prism"] = {{"profile", pairs(g.pts)}, {"z", Json::array({g.box[4], g.box[5]})}};
        if (g.twist != 0) j["prism"]["twist"] = g.twist;
    } else {
        Json bx = Json::object();
        bx["x"] = Json::array({g.box[0], g.box[1]});
        bx["y"] = Json::array({g.box[2], g.box[3]});
        bx["z"] = Json::array({g.box[4], g.box[5]});
        j["box"] = bx;
    }
    if (!g.arcs.empty()) {
        Json arcs = Json::array();
        for (const auto& [to, m] : g.arcs) arcs.push_back({{"to", to}, {"through", Json::array({m.x(), m.y()})}});
        j["arcs"] = arcs;
    }
}

Result<kernel::OpResult> prismTool(const kernel::Kernel& k, const ConnectionFrame& f, const ToolGeom& g) {
    Plane pl;
    pl.origin = f.at(0, 0, g.box[4]);
    pl.x = f.X;
    pl.y = f.Y;
    pl.normal = f.Z;
    kernel::Extent e;
    e.kind = kernel::Extent::Kind::Blind;
    e.depth = g.box[5] - g.box[4];
    if (g.twist == 0) return kernel::build(k).extrude(arcProfile(pl, points(g.pts), g.arcs), e, false);
    kernel::PathSegment axis;
    axis.id = "z";
    axis.a = f.at(0, 0, g.box[4]);
    axis.b = f.at(0, 0, g.box[5]);
    kernel::SweepOptions o;
    o.twist = g.twist * std::numbers::pi / 180;
    return kernel::build(k).pipeSweepWith(arcProfile(pl, points(g.pts), g.arcs), {axis}, o);
}

Result<kernel::OpResult> buildTool(const kernel::Kernel& k, const ConnectionFrame& f, const ToolGeom& g) {
    switch (g.kind) {
        case ToolGeom::Kind::Revolve: return revolveTool(k, f, g.pts, g.arcs);
        case ToolGeom::Kind::Prism: return prismTool(k, f, g);
        case ToolGeom::Kind::Box: break;
    }
    return boxTool(k, f, g.box);
}

ConnectionFrame toolFrame(const ConnectionFrame& F, const solutions::CutPlan& c) {
    ConnectionFrame t = F;
    if (c.angle != 0) {
        const double a = c.angle * std::numbers::pi / 180, ca = std::cos(a), sa = std::sin(a);
        t.X = ca * F.X + sa * F.Y;
        t.Y = F.Z.cross(t.X);
        const auto [px, py] = c.pivot;
        t.O = F.at(px - (ca * px - sa * py), py - (sa * px + ca * py), 0);
    }
    if (c.axis == 'z') {
        t.O = t.at(c.origin[0], c.origin[1], c.origin[2]);
        return t;
    }
    ConnectionFrame d;
    if (c.axis == 'c') {
        d = t;
        d.O = t.at(c.origin[0], c.origin[1], c.origin[2]);
        return d;
    }
    d.O = t.at(c.origin[0], c.origin[1], c.origin[2]);
    d.Z = c.axis == 'x' ? t.X : t.Y;
    d.X = t.Z;
    d.Y = d.Z.cross(d.X);
    return d;
}

std::optional<std::array<double, 4>> vWedge(const std::vector<std::pair<double, double>>& poly) {
    const size_t n = poly.size();
    if (n < 3) return std::nullopt;
    for (size_t iv = 0; iv < n; ++iv) {
        const auto [vx, vy] = poly[iv];
        if (!(vx > 0) || std::abs(vy) > 1e-12) continue;
        const auto [ax, ay] = poly[(iv + n - 1) % n];
        const auto [bx, by] = poly[(iv + 1) % n];
        if (std::abs(ax - bx) > 1e-9 || std::abs(ay + by) > 1e-9 || !(std::abs(ay) > 1e-9) || !(ax > vx)) continue;
        double sideEnd = std::hypot(ax, ay), outer = sideEnd;
        for (size_t i = 0; i < n; ++i) {
            const auto [px, py] = poly[i];
            const auto [qx, qy] = poly[(i + 1) % n];
            outer = std::max(outer, std::hypot(px, py));
            if (i == iv || (i + 1) % n == iv) continue;
            const double dx = qx - px, dy = qy - py, l2 = dx * dx + dy * dy;
            const double t = l2 > 0 ? std::clamp(-(px * dx + py * dy) / l2, 0.0, 1.0) : 0.0;
            sideEnd = std::min(sideEnd, std::hypot(px + t * dx, py + t * dy));
        }
        if (sideEnd > vx + 1e-9) return std::array<double, 4>{vx, std::atan2(std::abs(ay), ax - vx), sideEnd, outer};
    }
    return std::nullopt;
}

struct KnurlGroup {
    size_t first = 0, last = 0, plus = 0, minus = 0;
    bool crossed = false;
    int count = 0;
    std::array<double, 4> wedge{};
};

std::optional<KnurlGroup> knurlGroupAt(const std::vector<solutions::CutPlan>& cuts, size_t i) {
    auto copies = [&](size_t a) -> size_t {
        size_t j = a;
        while (j + 1 < cuts.size() && cuts[j + 1].index == cuts[a].index && cuts[j + 1].copy == cuts[j].copy + 1) ++j;
        return j;
    };
    auto shaped = [&](const solutions::CutPlan& c) {
        return c.copy == 1 && !c.revolve && c.prism && c.axis == 'z' && c.arcs.empty() && c.about.empty();
    };
    auto fullTurn = [&](size_t a, size_t b) {
        const int n = int(b - a + 1);
        for (size_t q = a; q <= b; ++q)
            if (std::abs(cuts[q].angle - (cuts[q].copy - 1) * 360.0 / n) > 1e-9) return false;
        return n >= 3;
    };
    const auto& c = cuts[i];
    if (!shaped(c)) return std::nullopt;
    const auto w = vWedge(c.polygon);
    if (!w) return std::nullopt;
    const size_t j = copies(i);
    if (!fullTurn(i, j)) return std::nullopt;
    KnurlGroup g;
    g.first = i, g.last = j, g.plus = i, g.count = int(j - i + 1), g.wedge = *w;
    if (c.twist != 0 && j + 1 < cuts.size()) {
        const auto& d = cuts[j + 1];
        if (shaped(d)) {
            const size_t m = copies(j + 1);
            bool same = d.polygon.size() == c.polygon.size() && d.parts == c.parts && std::abs(d.box[4] - c.box[4]) < 1e-12 &&
                        std::abs(d.box[5] - c.box[5]) < 1e-12 && std::abs(d.twist + c.twist) < 1e-9 && int(m - j) == g.count && fullTurn(j + 1, m);
            for (size_t q = 0; same && q < c.polygon.size(); ++q)
                same = std::abs(d.polygon[q].first - c.polygon[q].first) < 1e-12 && std::abs(d.polygon[q].second - c.polygon[q].second) < 1e-12;
            if (same) {
                g.crossed = true, g.last = m;
                if (c.twist < 0) g.plus = j + 1, g.minus = i;
                else g.minus = j + 1;
            }
        }
    }
    if (!g.crossed && c.twist < 0) return std::nullopt;
    return g;
}

kernel::KnurlSpec knurlSpec(const std::array<double, 4>& w, int count, double z0, double z1, double twistDeg, bool crossed, const ConnectionFrame& F) {
    kernel::KnurlSpec k;
    k.origin = F.O, k.axis = F.Z, k.xDir = F.X;
    k.vertex = w[0], k.half = w[1], k.sideEnd = w[2], k.outer = w[3];
    k.count = count, k.z0 = z0, k.z1 = z1, k.twist = std::abs(twistDeg) * std::numbers::pi / 180;
    k.systems = crossed ? 2 : 1;
    return k;
}

Error cutMissed(const std::string& name, const std::string& part, const ConnectionFrame& f, const ToolGeom& g) {
    double r = 0, z0 = 0, z1 = 0;
    if (g.kind == ToolGeom::Kind::Revolve) {
        for (size_t i = 0; i < g.pts.size(); ++i) {
            r = std::max(r, g.pts[i].first);
            z0 = i == 0 ? g.pts[i].second : std::min(z0, g.pts[i].second);
            z1 = i == 0 ? g.pts[i].second : std::max(z1, g.pts[i].second);
        }
    } else if (g.kind == ToolGeom::Kind::Prism) {
        for (const auto& [x, y] : g.pts) r = std::max(r, std::hypot(x, y));
        z0 = g.box[4];
        z1 = g.box[5];
    } else {
        for (int i = 0; i < 4; ++i) r = std::max(r, std::abs(g.box[size_t(i)]));
        z0 = g.box[4];
        z1 = g.box[5];
    }
    return Error("SOL_CUT_MISSED")
        .with("name", name)
        .with("part", part)
        .with("x", f.O.x())
        .with("y", f.O.y())
        .with("z", f.O.z())
        .with("dx", f.Z.x())
        .with("dy", f.Z.y())
        .with("dz", f.Z.z())
        .with("r", r)
        .with("z0", z0)
        .with("z1", z1);
}

Result<kernel::OpResult> grownTool(const kernel::Kernel& k, const ConnectionFrame& f, ToolGeom g) {
    const double t = solutions::SOL_READY_TOL;
    if (g.kind == ToolGeom::Kind::Revolve) {
        for (auto& v : g.pts)
            if (v.first > 0) v.first += t;
        for (auto& [i, m] : g.arcs)
            if (m.x() > 0) m.x() += t;
    } else if (g.kind == ToolGeom::Kind::Prism) {
        Point2 c(0, 0);
        for (const auto& [x, y] : g.pts) c += Point2(x, y);
        c /= double(g.pts.size());
        auto grow = [&](Point2 p) {
            const Point2 d = p - c;
            const double n = d.norm();
            return n > 0 ? Point2(p + d * (t / n)) : p;
        };
        for (auto& v : g.pts) {
            const Point2 q = grow(Point2(v.first, v.second));
            v = {q.x(), q.y()};
        }
        for (auto& [i, m] : g.arcs) m = grow(m);
    } else {
        g.box[0] -= t, g.box[1] += t, g.box[2] -= t, g.box[3] += t;
    }
    return buildTool(k, f, g);
}

bool readyPlace(const kernel::Kernel& k, const std::vector<Body>& bodies, const kernel::Shape& grown, const Cancel* cancel) {
    const BBox3 tb = kernel::measure(k).bbox(grown);
    for (const auto& b : bodies) {
        const BBox3 bb = kernel::measure(k).bbox(b.shape);
        bool apart = tb.isEmpty() || bb.isEmpty();
        for (int a = 0; a < 3 && !apart; ++a)
            apart = tb.max()(a) + REGEN_TOOL_GAP < bb.min()(a) || bb.max()(a) + REGEN_TOOL_GAP < tb.min()(a);
        if (apart) continue;
        auto r = kernel::booleans(k).boolean(kernel::BoolKind::Subtract, b.shape, grown, cancel);
        if (r && booleanChanged(*r)) return true;
    }
    return false;
}

bool clearanceHole(const kernel::Kernel& k, const std::vector<Body>& bodies, const ConnectionFrame& f, const ToolGeom& g,
                   const Cancel* cancel) {
    if (g.kind != ToolGeom::Kind::Revolve || g.pts.empty()) return false;
    const double t = solutions::SOL_READY_TOL;
    double r = 0, z0 = std::numeric_limits<double>::max(), z1 = std::numeric_limits<double>::lowest();
    for (const auto& [pr, pz] : g.pts) r = std::max(r, pr), z0 = std::min(z0, pz), z1 = std::max(z1, pz);
    if (!(z1 > z0)) return false;
    const Vec3 Z = f.Z.normalized();
    std::vector<std::pair<double, double>> spans;
    double wall = std::numeric_limits<double>::max();
    for (const auto& b : bodies) {
        const int nf = kernel::topology(k).counts(b.shape).faces;
        for (int fi = 0; fi < nf; ++fi) {
            const auto si = kernel::geometry(k).faceSurface(b.shape, fi);
            if (si.kind != kernel::SurfaceInfo::Kind::Cylinder || si.radius < r - t) continue;
            const Vec3 d = si.dir.normalized();
            auto off = [&](double z) {
                const Vec3 v = Vec3(f.O + z * Z - si.point);
                return (v - d * v.dot(d)).norm();
            };
            if (off(z0) > solutions::SOL_COAX_TOL || off(z1) > solutions::SOL_COAX_TOL) continue;
            const auto rg = kernel::axialRange(k, b.shape, fi, f.O, Z);
            if (!rg) continue;
            const double lo = std::max(rg->first, z0), hi = std::min(rg->second, z1);
            if (hi <= lo) continue;
            spans.emplace_back(lo, hi);
            wall = std::min(wall, si.radius);
        }
    }
    if (spans.empty()) return false;
    std::sort(spans.begin(), spans.end());
    std::vector<std::pair<double, double>> gaps;
    double at = z0;
    for (const auto& [lo, hi] : spans) {
        if (lo > at + t) gaps.emplace_back(at, lo);
        at = std::max(at, hi);
    }
    if (z1 > at + t) gaps.emplace_back(at, z1);
    for (const auto& [lo, hi] : gaps) {
        if (hi - lo <= 2 * t) continue;
        ToolGeom c;
        c.kind = ToolGeom::Kind::Revolve;
        c.pts = {{0, lo + t}, {wall + t, lo + t}, {wall + t, hi - t}, {0, hi - t}};
        ConnectionFrame cf = f;
        cf.Z = Z;
        const auto tool = buildTool(k, cf, c);
        if (!tool || readyPlace(k, bodies, tool->shape, cancel)) return false;
    }
    return true;
}

ConnectionFrame moved(const Motion3& M, const ConnectionFrame& f) {
    ConnectionFrame r;
    r.O = M.apply(f.O);
    r.X = M.applyDir(f.X), r.Y = M.applyDir(f.Y), r.Z = M.applyDir(f.Z);
    return r;
}

Json vecJson(const Vec3& v) { return Json::array({v.x(), v.y(), v.z()}); }
Vec3 vecOf(const Json& j) { return Vec3(j[0].get<double>(), j[1].get<double>(), j[2].get<double>()); }

}

Json frameJson(const ConnectionFrame& f) {
    return {{"origin", vecJson(f.O)}, {"x", vecJson(f.X)}, {"y", vecJson(f.Y)}, {"z", vecJson(f.Z)}};
}

void sharedPartWarnings(detail::Ctx& c, Json& report);

bool framesNear(const Json& a, const Json& b) {
    for (const char* k : {"origin", "x", "y", "z"})
        for (size_t i = 0; i < 3; ++i)
            if (std::abs(a[k][i].get<double>() - b[k][i].get<double>()) > solutions::SOL_SYNC_TOL) return false;
    return true;
}

ConnectionFrame frameFromJson(const Json& j) {
    ConnectionFrame f;
    f.O = vecOf(j["origin"]);
    f.X = vecOf(j["x"]), f.Y = vecOf(j["y"]), f.Z = vecOf(j["z"]);
    return f;
}

std::string libraryCopyElement(const doc::LibraryPart& lp) {
    if (!lp.document) return {};
    for (const auto& el : lp.document->elements())
        if (el.kind() == "part") return el.id();
    return {};
}

Motion3 connectionPartMotion(const ConnectionFrame& f0, const solutions::PartPlan& p) {
    ConnectionFrame f = f0;
    if (p.angle != 0) {
        const double a = p.angle * std::numbers::pi / 180;
        f.X = std::cos(a) * f0.X + std::sin(a) * f0.Y;
        f.Y = f0.Z.cross(f.X);
    }
    if (p.tilt != 0) {
        const double t = p.tilt * std::numbers::pi / 180;
        const Vec3 y = f.Y, z = f.Z;
        f.Z = std::cos(t) * z - std::sin(t) * y;
        f.Y = std::cos(t) * y + std::sin(t) * z;
    }
    const bool across = p.axis == 'x' || p.axis == 'y' || p.axis == 'r';
    Vec3 y = across ? (p.axis == 'x' ? f.X : f.Y) : p.in ? f.Z : Vec3(-f.Z);
    Vec3 x = across ? (p.axis == 'r' ? Vec3(-f.Z) : f.Z) : f.X;
    if (p.axis == 'f') y = f.Y, x = f.X;
    if (p.axis == 'g') y = f.Y, x = -f.X;
    const Vec3 z = x.cross(y);
    Motion3 m;
    m.R.col(0) = x;
    m.R.col(1) = y;
    m.R.col(2) = z;
    m.t = f.at(p.x, p.y, p.z);
    return m;
}

solutions::TableData libraryCopyTable(const doc::LibraryPart& lp) {
    solutions::TableData out;
    out.kind = lp.kind;
    if (!lp.document) return out;
    const doc::Document& D = *lp.document;
    const doc::VariantTable* t = D.variantTable(lp.sizesTable);
    if (!t) return out;
    for (const auto& c : t->columns) {
        const doc::Variable* v = D.variable(c);
        out.columns.push_back(v ? v->name : c);
    }
    const expr::DocumentUnits units = documentUnits(D);
    for (const auto& r : t->variants) {
        doc::Document dr = D;
        for (auto& vt : dr.variantTables())
            if (vt.id == lp.sizesTable) vt.active = r.name;
        const expr::VariableTable vars = documentVariables(dr);
        solutions::TableRow row;
        row.name = r.name;
        row.texts = r.values;
        for (const auto& name : out.columns) {
            const auto* e = vars.find(name);
            row.values.push_back(e ? e->value : Result<expr::Quantity>(Error("EXPR_UNKNOWN_NAME")));
        }
        row.designation = expr::substitute(doc::expandLibraryTitle(lp.designation, lp.title), vars, units);
        for (const auto& e : vars.entries)
            if (e.isString()) row.strings.emplace(e.name, e.text);
        out.rows.push_back(std::move(row));
    }
    return out;
}

solutions::TableProvider connectionTables(const doc::Document& d, const doc::SolutionCopy& copy, const Json& tableMap) {
    const solutions::Definition def = solutions::parseDefinition(copy.definition);
    auto files = std::make_shared<std::map<std::string, solutions::DataTable>>(solutions::copyTables(copy));
    std::map<std::string, const doc::LibraryPart*> libs;
    for (const auto& t : def.tables)
        if (!t.library.empty() && tableMap.is_object() && tableMap.contains(t.id) && tableMap[t.id].is_string())
            libs[t.id] = d.libraryPart(tableMap[t.id].get<std::string>());
    if (tableMap.is_object())
        for (auto it = tableMap.begin(); it != tableMap.end(); ++it)
            if (solutions::isLibraryTableId(it.key()) && it.value().is_string()) libs[it.key()] = d.libraryPart(it.value().get<std::string>());
    auto defs = std::make_shared<std::vector<solutions::TableDef>>(def.tables);
    return [defs, files, libs](const std::string& id) -> std::optional<solutions::TableData> {
        if (solutions::isLibraryTableId(id)) {
            auto it = libs.find(id);
            if (it == libs.end() || !it->second) return std::nullopt;
            return libraryCopyTable(*it->second);
        }
        for (const auto& t : *defs) {
            if (t.id != id) continue;
            if (!t.builtin.empty())
                return t.builtin == "tapDrills" ? solutions::tapDrillsTable(holeTables(), threadCoarsePitch) : solutions::holesTable(holeTables());
            if (!t.file.empty()) {
                auto it = files->find(id);
                return it == files->end() ? std::nullopt : std::optional(solutions::fileTable(it->second));
            }
            auto it = libs.find(id);
            if (it == libs.end() || !it->second) return std::nullopt;
            return libraryCopyTable(*it->second);
        }
        return std::nullopt;
    };
}

PackCache::Pack measurePack(const kernel::Kernel& k, const PartState& v, const ConnectionFrame& F, const kernel::Motion& toFrame,
                            double rho, const std::string& endPart, std::optional<double> endPlane, const Cancel* cancel);

ConnectionPlan planConnection(const kernel::Kernel& k, const solutions::Definition& def, const solutions::TableProvider& tables,
                              const Json& inputs, const Json& choices, const PartState& v, const Cancel* cancel,
                              PackCache* cache) {
    ConnectionPlan out;
    auto fail = [&](Error e) {
        out.plan.error = std::move(e);
        return out;
    };
    auto given = [&](const std::string& id) { return !id.empty() && inputs.is_object() && inputs.contains(id); };
    for (const auto& in : def.inputs)
        if (!in.optional && !given(in.id)) return fail(Error("SOL_INPUT_MISSING").with("name", in.id));
    std::vector<solutions::Value> measures;
    std::optional<Plane> face, packEnd;
    std::optional<Face> packEndFace;
    std::optional<std::pair<Point3, Vec3>> axis;
    std::map<std::string, std::pair<Point3, Vec3>> cylinders;
    std::map<std::string, std::pair<Point3, Vec3>> cylinderAxes;
    std::map<std::string, Point3> faceCentroids;
    std::optional<Plane> split;
    std::optional<Face> frameFace;
    std::map<std::string, int> faceEntries;
    std::map<std::string, Vec3> faceNormals;
    int edgeEntry = -1;
    for (const auto& in : def.inputs) {
        if (!given(in.id)) continue;
        const Json& val = inputs[in.id];
        if (in.type == "point") {
            if (!val.is_array()) return fail(Error("SOL_INPUT_GEOMETRY").with("name", in.id));
            continue;
        }
        if (!val.is_string()) return fail(Error("SOL_INPUT_GEOMETRY").with("name", in.id));
        std::optional<Error> err;
        if (in.type == "edge") {
            const auto ee = resolveEdgeEntry(k, v, val.get<std::string>(), err);
            if (!ee) return fail(*err);
            edgeEntry = *ee;
            out.inputParts[in.id] = partOfName(v, val.get<std::string>());
            continue;
        }
        const auto fc = resolveFace(k, v, val.get<std::string>(), err);
        if (!fc) return fail(*err);
        out.inputParts[in.id] = partOfName(v, val.get<std::string>());
        const auto si = kernel::geometry(k).faceSurface(*fc->shape, fc->face);
        if (in.type == "face") {
            if (si.kind != kernel::SurfaceInfo::Kind::Plane) return fail(Error("SOL_INPUT_GEOMETRY").with("name", in.id));
            faceCentroids[in.id] = kernel::measure(k).faceCentroid(*fc->shape, fc->face);
            faceEntries[in.id] = fc->entry;
            faceNormals[in.id] = kernel::geometry(k).faceNormalAt(*fc->shape, fc->face, faceCentroids[in.id]).normalized();
            if (in.id == def.frameFace || in.id == def.framePackEnd || in.id == def.frameSplit) {
                Plane pl;
                pl.origin = kernel::measure(k).faceCentroid(*fc->shape, fc->face);
                pl.normal = kernel::geometry(k).faceNormalAt(*fc->shape, fc->face, pl.origin).normalized();
                (in.id == def.frameFace ? face : in.id == def.frameSplit ? split : packEnd) = pl;
                if (in.id == def.framePackEnd) packEndFace = *fc;
                if (in.id == def.frameFace) frameFace = *fc;
            }
        } else {
            if (si.kind != kernel::SurfaceInfo::Kind::Cylinder) return fail(Error("SOL_INPUT_GEOMETRY").with("name", in.id));
            const Vec3 a = si.dir.normalized();
            double len = 0;
            Point3 mid = si.point;
            if (auto rg = kernel::axialRange(k, *fc->shape, fc->face, si.point, a)) {
                len = rg->second - rg->first;
                mid = si.point + 0.5 * (rg->first + rg->second) * a;
            }
            measures.push_back({in.id + ".diameter", {2 * si.radius, expr::LENGTH}});
            measures.push_back({in.id + ".length", {len, expr::LENGTH}});
            cylinders[in.id] = {mid, a};
            if (in.id == def.frameAxis) axis = std::pair<Point3, Vec3>{si.point, a};
            cylinderAxes[in.id] = std::pair<Point3, Vec3>{si.point, a};
        }
    }
    if (!face) return fail(Error("SOL_INPUT_MISSING").with("name", def.frameFace));
    ConnectionFrame& F = out.frame;
    const Vec3 n = face->normal;
    bool edgeFrame = false;
    if (!def.frameEdge.empty()) {
        if (edgeEntry < 0) return fail(Error("SOL_INPUT_MISSING").with("name", def.frameEdge));
        auto edgeFail = [&] { return fail(Error("SOL_INPUT_GEOMETRY").with("name", def.frameEdge)); };
        const auto& ee = v.names.edges.at(size_t(edgeEntry));
        const kernel::Shape& shape = v.bodies.at(size_t(ee.body)).shape;
        const auto ci = kernel::geometry(k).edgeCurve(shape, ee.logical);
        if (ci.kind != kernel::CurveInfo::Kind::Line || (ci.p2 - ci.p1).norm() <= 0) return edgeFail();
        const Vec3 d = (ci.p2 - ci.p1).normalized();
        const Point3 mid = ci.p1 + 0.5 * (ci.p2 - ci.p1);
        struct Side {
            Vec3 n, u;
        };
        std::array<Side, 2> sides;
        const std::array<int, 2> fs = {ee.f1, ee.f2};
        for (size_t i = 0; i < 2; ++i) {
            const auto& fe = v.names.faces.at(size_t(fs[i]));
            const kernel::Shape& fsh = v.bodies.at(size_t(fe.body)).shape;
            if (kernel::geometry(k).faceSurface(fsh, fe.face).kind != kernel::SurfaceInfo::Kind::Plane) return edgeFail();
            const Vec3 nn = kernel::geometry(k).faceNormalAt(fsh, fe.face, mid).normalized();
            Vec3 u = d.cross(nn).normalized();
            constexpr double probe = 0.01;
            if (kernel::geometry(k).distanceToFace(fsh, fe.face, mid + probe * u) > probe / 2) u = -u;
            sides[i] = {nn, u};
        }
        if (!(sides[0].u.dot(sides[1].n) > solutions::SOL_PERP_TOL)) return edgeFail();
        int fi = -1;
        for (int i = 0; i < 2; ++i)
            if (frameFace && fs[size_t(i)] == frameFace->entry) fi = i;
        if (fi < 0) return edgeFail();
        const Vec3 uf = sides[size_t(fi)].u;
        F.X = -(sides[0].u + sides[1].u).normalized();
        F.Z = d.cross(F.X).dot(uf) > 0 ? d : Vec3(-d);
        F.O = ci.p1.dot(F.Z) <= ci.p2.dot(F.Z) ? ci.p1 : ci.p2;
        F.Y = F.Z.cross(F.X);
        double height = 0;
        for (int ei : faceEdgeEntries(v, frameFace->entry)) {
            const auto& e = v.names.edges[size_t(ei)];
            kernel::CurveSet q;
            q.edge = e.logical;
            const kernel::Shape& esh = v.bodies.at(size_t(e.body)).shape;
            const auto ec = kernel::geometry(k).edgeCurve(esh, e.logical);
            if (ec.kind == kernel::CurveInfo::Kind::Line) {
                height = std::max({height, (ec.p1 - F.O).dot(uf), (ec.p2 - F.O).dot(uf)});
            } else if (auto p = kernel::geometry(k).extremePoint(esh, q, uf)) {
                height = std::max(height, (*p - F.O).dot(uf));
            }
        }
        const double angle = std::acos(std::clamp(sides[0].u.dot(sides[1].u), -1.0, 1.0));
        measures.push_back({def.frameEdge + ".length", {(ci.p2 - ci.p1).norm(), expr::LENGTH}});
        measures.push_back({def.frameEdge + ".angle", {angle, expr::ANGLE}});
        measures.push_back({def.frameEdge + ".height", {height, expr::LENGTH}});
        edgeFrame = true;
    } else if (!def.frameAlong.empty()) {
        auto cy = cylinders.find(def.frameAlong);
        if (cy == cylinders.end()) return fail(Error("SOL_INPUT_MISSING").with("name", def.frameAlong));
        const auto& [q, a] = cy->second;
        if (std::abs(a.dot(n)) > solutions::SOL_PERP_TOL) return fail(Error("SOL_FRAME").with("name", def.frameAlong));
        F.O = q - (q - face->origin).dot(n) * n;
        F.Z = -n;
        F.Y = (a - a.dot(n) * n).normalized();
        F.X = F.Y.cross(F.Z);
        edgeFrame = true;
    } else if (axis && given(def.frameAxis)) {
        const auto& [q, a] = *axis;
        if (a.cross(n).norm() > solutions::SOL_PERP_TOL) return fail(Error("SOL_FRAME").with("name", def.frameAxis));
        F.O = q + ((face->origin - q).dot(n) / a.dot(n)) * a;
    } else if (given(def.framePoint)) {
        const Json& p = inputs[def.framePoint];
        const Point3 P(p[0].get<double>(), p[1].get<double>(), p[2].get<double>());
        F.O = P - (P - face->origin).dot(n) * n;
    } else {
        return fail(Error("SOL_INPUT_MISSING").with("name", def.frameAxis.empty() ? def.framePoint : def.frameAxis));
    }
    if (!edgeFrame) {
        F.Z = -n;
        Vec3 e = Vec3::UnitX();
        for (const Vec3& c : {Vec3(Vec3::UnitY()), Vec3(Vec3::UnitZ())})
            if (std::abs(c.dot(F.Z)) < std::abs(e.dot(F.Z))) e = c;
        F.X = (e - e.dot(F.Z) * F.Z).normalized();
        F.Y = F.Z.cross(F.X);
    }
    if (split && !edgeFrame) {
        const Vec3 m = split->normal;
        if (std::abs(m.dot(F.Z)) > solutions::SOL_PERP_TOL) return fail(Error("SOL_FRAME").with("name", def.frameSplit));
        F.X = F.Z.cross(m).normalized();
        if ((split->origin - F.O).dot(F.X) < 0) F.X = -F.X;
        F.Y = F.Z.cross(F.X);
        measures.push_back({def.frameSplit + ".offset", {(split->origin - F.O).dot(F.Y), expr::LENGTH}});
    }
    if (!def.frameToward.empty() && !edgeFrame) {
        double dist = 0;
        if (given(def.frameToward)) {
            Vec3 w = Vec3::Zero();
            if (const auto it = faceCentroids.find(def.frameToward); it != faceCentroids.end()) {
                const Vec3& m = faceNormals.at(def.frameToward);
                w = (it->second - F.O).dot(m) * m;
            } else {
                const Json& p = inputs[def.frameToward];
                w = Point3(p[0].get<double>(), p[1].get<double>(), p[2].get<double>()) - F.O;
            }
            w -= w.dot(F.Z) * F.Z;
            dist = w.norm();
            if (dist <= solutions::SOL_PERP_TOL) return fail(Error("SOL_FRAME").with("name", def.frameToward));
            F.X = w / dist;
            F.Y = F.Z.cross(F.X);
        }
        measures.push_back({def.frameToward + ".distance", {dist, expr::LENGTH}});
    }
    for (const auto& [id, qa] : cylinders) {
        const auto& [q, a] = qa;
        const Vec3 w = q - F.O;
        const double b = a.dot(F.Z), den = 1 - b * b;
        double z = w.dot(F.Z);
        if (den > solutions::SOL_PERP_TOL) z = (w.dot(F.Z) - b * w.dot(a)) / den;
        measures.push_back({id + ".offset", {z, expr::LENGTH}});
    }
    if (axis && given(def.frameAxis) && !edgeFrame)
        for (const auto& in : def.inputs)
            if (auto it = faceEntries.find(in.id); in.type == "face" && it != faceEntries.end())
                measures.push_back({in.id + ".outer", {faceOuterRadius(k, v, it->second, F), expr::LENGTH}});
    std::string endPart;
    if (packEnd) {
        if (packEnd->normal.cross(F.Z).norm() > solutions::SOL_PERP_TOL || (packEnd->origin - F.O).dot(F.Z) <= solutions::SOL_PACK_GAP)
            return fail(Error("SOL_PACK_END").with("name", def.framePackEnd));
        endPart = out.inputParts[def.framePackEnd];
    }
    double endZ = 0, endDist = 1e300;
    if (packEnd && packEndFace) {
        endZ = (packEnd->origin - F.O).dot(F.Z);
        endDist = kernel::geometry(k).distanceToFace(*packEndFace->shape, packEndFace->face, F.O + endZ * F.Z);
    }
    char frameKey[160];
    std::snprintf(frameKey, sizeof frameKey, "%.9f,%.9f,%.9f/%.9f,%.9f,%.9f", F.O.x(), F.O.y(), F.O.z(), F.Z.x(), F.Z.y(), F.Z.z());
    const kernel::Motion toFrame = toKernel(frameInverse(F));
    for (const auto& in : def.inputs) {
        if (in.type != "face" || !given(in.id)) continue;
        const std::string& path = out.inputParts[in.id];
        const std::string dkey = path + "|" + frameKey;
        double zmax = 0;
        if (cache && cache->depths.count(dkey)) {
            zmax = cache->depths.at(dkey);
        } else {
            for (const auto& body : v.bodies) {
                if (partOfName(v, body.id) != path) continue;
                auto t = kernel::build(k).transform(body.shape, toFrame);
                if (t) zmax = std::max(zmax, kernel::measure(k).bbox(t->shape).max().z());
            }
            if (cache) cache->depths[dkey] = zmax;
        }
        measures.push_back({in.id + ".depth", {zmax, expr::LENGTH}});
        if (in.id != def.frameSplit) measures.push_back({in.id + ".offset", {(faceCentroids.at(in.id) - F.O).dot(F.Z), expr::LENGTH}});
    }
    solutions::PackMeasure pack = [&](double rho) -> Result<std::vector<solutions::Value>> {
        char rk[96];
        std::snprintf(rk, sizeof rk, "|%.9f|%.9f|", rho, endZ);
        const std::string pkey = std::string(frameKey) + rk + endPart;
        if (cache) {
            if (auto it = cache->packs.find(pkey); it != cache->packs.end()) {
                if (it->second.error) return *it->second.error;
                out.pack = it->second.parts;
                return it->second.values;
            }
            if (!cache->measure) return Error("SOL_PACK_UNMEASURED");
            ++cache->probes;
        }
        const std::optional<double> endPlane = !endPart.empty() && endDist <= rho + solutions::SOL_PACK_GAP ? std::optional<double>(endZ) : std::nullopt;
        auto measured = measurePack(k, v, F, toFrame, rho, endPart, endPlane, cancel);
        if (measured.error && measured.error->code == "SOL_PACK_END") measured.error->with("name", def.framePackEnd);
        if (!measured.error || measured.error->code != "KERNEL_CANCELLED")
            if (cache) cache->packs[pkey] = measured;
        if (measured.error) return *measured.error;
        out.pack = measured.parts;
        return measured.values;
    };
    out.plan = solutions::evaluate(def, choices, measures, tables, pack);
    for (auto& c : out.plan.cuts) {
        if (c.about.empty() || out.plan.error) continue;
        const auto it = cylinderAxes.find(c.about);
        if (it == cylinderAxes.end()) continue;
        const auto& [q, a] = it->second;
        if (a.cross(F.Z).norm() > solutions::SOL_PERP_TOL) return fail(Error("SOL_FRAME").with("name", c.about));
        const Point3 C = q + ((F.O - q).dot(F.Z) / a.dot(F.Z)) * a;
        c.pivot = {(C - F.O).dot(F.X), (C - F.O).dot(F.Y)};
    }
    double trimSize = 0;
    for (auto& x : out.plan.parts) {
        if (x.trim.empty() || out.plan.error) continue;
        const auto pc = faceCentroids.find(x.trim);
        if (pc == faceCentroids.end()) return fail(Error("SOL_INPUT_MISSING").with("name", x.trim));
        if (trimSize == 0) {
            BBox3 all;
            for (const auto& b : v.bodies) all.extend(kernel::measure(k).bbox(b.shape));
            trimSize = 2 * (all.isEmpty() ? 0.0 : (all.max() - all.min()).norm()) + 1;
        }
        const Vec3 w = pc->second - F.O, nn = faceNormals.at(x.trim);
        x.trimPoint = {w.dot(F.X), w.dot(F.Y), w.dot(F.Z)};
        x.trimNormal = {nn.dot(F.X), nn.dot(F.Y), nn.dot(F.Z)};
        x.trimSize = trimSize;
    }
    return out;
}

PackCache::Pack measurePack(const kernel::Kernel& k, const PartState& v, const ConnectionFrame& F, const kernel::Motion& toFrame,
                            double rho, const std::string& endPart, std::optional<double> endPlane, const Cancel* cancel) {
    PackCache::Pack res;
    {
        BBox3 all;
        for (const auto& b : v.bodies) all.extend(kernel::measure(k).bbox(b.shape));
        const double L = 2 * (all.isEmpty() ? 0.0 : (all.max() - all.min()).norm()) + 1;
        auto probe = revolveTool(k, F, {{0, -L}, {rho, -L}, {rho, L}, {0, L}});
        if (!probe) {
            res.error = probe.error();
            return res;
        }
        struct Hit {
            std::string path;
            double a, b;
            size_t order;
        };
        std::vector<Hit> hits;
        for (size_t pi = 0; pi < v.assemblyParts.size(); ++pi) {
            const std::string& path = v.assemblyParts[pi].path;
            double a = 1e300, b = -1e300;
            for (const auto& body : v.bodies) {
                if (body.id.compare(0, path.size() + 1, path + "/") != 0 || partOfName(v, body.id) != path) continue;
                auto x = kernel::booleans(k).boolean(kernel::BoolKind::Intersect, body.shape, probe->shape, cancel);
                if (!x) {
                    if (x.error().code == "KERNEL_CANCELLED") {
                        res.error = x.error();
                        return res;
                    }
                    continue;
                }
                if (kernel::mass(k).volume(x->shape) <= solutions::SOL_PROBE_MIN_VOLUME) continue;
                auto t = kernel::build(k).transform(x->shape, toFrame);
                if (!t) continue;
                const BBox3 bb = kernel::measure(k).bbox(t->shape);
                a = std::min(a, bb.min().z()), b = std::max(b, bb.max().z());
            }
            if (endPlane) {
                if (a >= *endPlane - solutions::SOL_PACK_GAP) continue;
                b = std::min(b, *endPlane);
            }
            if (b >= a && a >= -solutions::SOL_PACK_GAP) hits.push_back({path, a, b, pi});
        }
        std::stable_sort(hits.begin(), hits.end(), [](const Hit& x, const Hit& y) { return x.a < y.a; });
        std::vector<Hit> chain;
        double reach = 0;
        for (auto h : hits) {
            if (!endPart.empty()) {
                chain.push_back(h);
                reach = std::max(reach, h.b);
                if (h.path == endPart) break;
                continue;
            }
            if (chain.empty() ? h.a > solutions::SOL_PACK_GAP : h.a > reach + solutions::SOL_PACK_GAP) break;
            chain.push_back(h);
            reach = std::max(reach, h.b);
        }
        if (!endPart.empty() && (chain.empty() || chain.back().path != endPart)) {
            res.error = Error("SOL_PACK_END");
            return res;
        }
        if (chain.empty()) {
            res.error = Error("SOL_PACK_EMPTY");
            return res;
        }
        for (const auto& h : chain) res.parts.push_back(h.path);
        if (endPlane) reach = *endPlane;
        res.values = {{"pack.thickness", {reach, expr::LENGTH}},
                      {"pack.count", {double(chain.size()), expr::DIMLESS}},
                      {"pack.firstThickness", {chain.front().b - chain.front().a, expr::LENGTH}},
                      {"pack.lastThickness", {chain.back().b - chain.back().a, expr::LENGTH}},
                      {"pack.lastStart", {chain.back().a, expr::LENGTH}}};
    }
    return res;
}

Result<std::optional<std::vector<Point3>>> connectionSketchPoints(const doc::Element& el, const PartState& v,
                                                                  const solutions::Definition& def, const Json& inputs) {
    std::optional<std::vector<Point3>> none;
    if (def.framePoint.empty() || !inputs.is_object() || !inputs.contains(def.framePoint)) return none;
    const Json& in = inputs[def.framePoint];
    if (!in.is_object() || !in.contains("sketch") || !in["sketch"].is_string()) return none;
    const std::string id = in["sketch"];
    const auto f = el.find(id);
    const auto it = v.sketches.find(id);
    if (!f || !f->sketchData() || it == v.sketches.end()) return Error("REGEN_INPUT_ERROR").with("id", id);
    std::vector<Point3> out;
    std::vector<Point2> taken;
    for (const auto& pid : sketch::holePointCandidates(*f->sketchData())) {
        const auto p = it->second.result.state.points.find(pid);
        if (p == it->second.result.state.points.end()) continue;
        bool dup = false;
        for (const auto& q : taken) dup = dup || (q - p->second).norm() < HOLE_POINT_MERGE_TOL;
        if (dup) continue;
        taken.push_back(p->second);
        out.push_back(it->second.frame.toWorld(p->second));
    }
    if (out.empty()) return Error("SOL_NO_POINTS").with("name", def.framePoint).with("id", id);
    return std::optional(std::move(out));
}

Json inputsAtPoint(const solutions::Definition& def, const Json& inputs, const Point3& p) {
    Json out = inputs;
    out[def.framePoint] = Json::array({p.x(), p.y(), p.z()});
    return out;
}

std::string pointOutput(const std::string& output, size_t k) { return k == 0 ? output : output + "_p" + std::to_string(k + 1); }

bool isAxisList(const Json& v) {
    if (!v.is_array() || v.empty()) return false;
    return std::all_of(v.begin(), v.end(), [](const Json& a) { return a.is_string() && !a.get<std::string>().empty(); });
}

bool isPointsSketch(const solutions::Definition& def, const Json& inputs) {
    if (def.framePoint.empty() || !inputs.is_object() || !inputs.contains(def.framePoint)) return false;
    const Json& in = inputs[def.framePoint];
    return in.is_object() && in.contains("sketch") && in["sketch"].is_string();
}

std::vector<Json> axisPositions(const solutions::Definition& def, const Json& inputs) {
    std::vector<Json> out;
    if (def.frameAxis.empty() || !inputs.is_object() || !inputs.contains(def.frameAxis)) return out;
    const Json& ax = inputs[def.frameAxis];
    const bool mixed = isPointsSketch(def, inputs);
    if (!isAxisList(ax) && !(mixed && ax.is_string() && !ax.get<std::string>().empty())) return out;
    for (const auto& a : ax.is_array() ? ax : Json::array({ax})) {
        Json in = inputs;
        in[def.frameAxis] = a;
        if (mixed) in.erase(def.framePoint);
        out.push_back(std::move(in));
    }
    return out;
}

Json withoutAxis(const solutions::Definition& def, const Json& inputs) {
    Json out = inputs;
    if (!def.frameAxis.empty() && out.is_object()) out.erase(def.frameAxis);
    return out;
}

Result<std::vector<Json>> connectionPositions(const doc::Element& el, const PartState& v, const solutions::Definition& def,
                                                   const Json& inputs, bool* byAxes) {
    if (byAxes) *byAxes = false;
    std::vector<Json> out = axisPositions(def, inputs);
    if (!out.empty() && isPointsSketch(def, inputs)) {
        auto pts = connectionSketchPoints(el, v, def, inputs);
        if (!pts) return pts.error();
        for (const auto& p : **pts) out.push_back(inputsAtPoint(def, withoutAxis(def, inputs), p));
        return out;
    }
    if (!out.empty()) {
        if (byAxes) *byAxes = out.size() > 1;
        return out;
    }
    auto pts = connectionSketchPoints(el, v, def, inputs);
    if (!pts) return pts.error();
    if (*pts)
        for (const auto& p : **pts) out.push_back(inputsAtPoint(def, inputs, p));
    else
        out.push_back(inputs);
    return out;
}

void mergeCoincidentPositions(const kernel::Kernel& k, const PartState& v, const solutions::Definition& def,
                              std::vector<Json>& positions) {
    struct Place {
        bool axis = false;
        Point3 q;
        Vec3 a;
    };
    auto placeOf = [&](const Json& in) -> std::optional<Place> {
        if (!in.is_object()) return std::nullopt;
        if (!def.frameAxis.empty() && in.contains(def.frameAxis) && in[def.frameAxis].is_string()) {
            std::optional<Error> err;
            const auto fc = resolveFace(k, v, in[def.frameAxis].get<std::string>(), err);
            if (!fc) return std::nullopt;
            const auto si = kernel::geometry(k).faceSurface(*fc->shape, fc->face);
            if (si.kind != kernel::SurfaceInfo::Kind::Cylinder) return std::nullopt;
            return Place{true, si.point, si.dir.normalized()};
        }
        if (!def.framePoint.empty() && in.contains(def.framePoint)) {
            const Json& p = in[def.framePoint];
            if (p.is_array() && p.size() == 3 && p[0].is_number() && p[1].is_number() && p[2].is_number())
                return Place{false, Point3(p[0].get<double>(), p[1].get<double>(), p[2].get<double>()), Vec3::Zero()};
        }
        return std::nullopt;
    };
    auto same = [](const Place& x, const Place& y) {
        if (x.axis && y.axis) return x.a.cross(y.a).norm() <= HOLE_AXIS_ANGLE_TOL && (y.q - x.q).cross(x.a).norm() <= HOLE_AXIS_TOL;
        if (x.axis) return (y.q - x.q).cross(x.a).norm() <= HOLE_AXIS_TOL;
        if (y.axis) return (x.q - y.q).cross(y.a).norm() <= HOLE_AXIS_TOL;
        return (x.q - y.q).norm() <= HOLE_AXIS_TOL;
    };
    if (positions.size() < 2) return;
    std::vector<Json> kept;
    std::vector<Place> places;
    for (auto& in : positions) {
        const auto p = placeOf(in);
        if (p && std::any_of(places.begin(), places.end(), [&](const Place& o) { return same(o, *p); })) continue;
        if (p) places.push_back(*p);
        kept.push_back(std::move(in));
    }
    positions = std::move(kept);
}

Json mergePointReports(const std::vector<Json>& reports, const char* countKey) {
    if (reports.empty()) return Json::object();
    Json out = reports.front();
    if (reports.size() == 1) return out;
    for (size_t k = 1; k < reports.size(); ++k)
        for (const char* key : {"cuts", "parts"})
            for (Json e : reports[k][key]) {
                e["output"] = pointOutput(e["output"].get<std::string>(), k);
                if (e.contains("partOutput")) e["partOutput"] = pointOutput(e["partOutput"].get<std::string>(), k);
                out[key].push_back(std::move(e));
            }
    out[countKey] = double(reports.size());
    return out;
}

Json connectionReport(const ConnectionPlan& p, const std::map<std::string, std::string>& libraries,
                           const std::vector<std::vector<std::string>>& changed, const PartState* partsOf) {
    Json r = Json::object();
    Json values = Json::array();
    for (const auto& v : p.plan.values)
        values.push_back({{"name", v.name}, {"value", v.q.value}, {"dim", expr::dimToString(v.q.dim)},
                          {"text", expr::format(v.q, expr::DocumentUnits{}, solutions::SOL_PREVIEW_PRECISION)}});
    r["values"] = values;
    Json rows = Json::array();
    for (const auto& x : p.plan.rows) rows.push_back({{"rule", x.rule}, {"table", x.table}, {"row", x.row}});
    r["rows"] = rows;
    r["pack"] = p.pack;
    Json cuts = Json::array();
    for (size_t i = 0; i < p.plan.cuts.size(); ++i) {
        const auto& c = p.plan.cuts[i];
        Json j = {{"output", c.id}, {"title", c.title}};
        std::vector<std::string> parts;
        if (c.parts == "pack") parts = p.pack;
        else if (c.parts == "packFirst" && !p.pack.empty()) parts = {p.pack.front()};
        else if (c.parts == "packLast" && !p.pack.empty()) parts = {p.pack.back()};
        else if (c.parts == "packButLast" && p.pack.size() > 1) parts.assign(p.pack.begin(), p.pack.end() - 1);
        else if (auto it = p.inputParts.find(c.parts); it != p.inputParts.end()) parts = {it->second};
        j["parts"] = parts;
        if (c.parts.rfind("output:", 0) == 0) {
            const std::string out = c.parts.substr(7);
            for (const auto& x : p.plan.parts)
                if (x.id == out) {
                    j["partOutput"] = out;
                    j["frame"] = frameJson(moved(inverse(connectionPartMotion(p.frame, x)), toolFrame(p.frame, c)));
                    j["tool"] = Json::object();
                    toolFields(geomOf(c), j["tool"]);
                }
        }
        j["changed"] = i < changed.size() ? changed[i] : std::vector<std::string>{};
        if (c.add) j["operation"] = "add";
        if (c.revolve && c.axis == 'z' && !c.add) {
            double dmin = 0;
            for (const auto& [rr, z] : c.polygon)
                if (rr > 0 && (dmin == 0 || 2 * rr < dmin)) dmin = 2 * rr;
            j["diameter"] = dmin;
        }
        if (c.thread) j["thread"] = {{"d", (*c.thread)[0]}, {"pitch", (*c.thread)[1]}, {"length", (*c.thread)[2]}};
        if (!c.fit.empty()) j["fit"] = c.fit;
        std::optional<KnurlGroup> kg;
        bool inGroup = false;
        if (partsOf) {
            kg = knurlGroupAt(p.plan.cuts, i);
            for (size_t q = 0; q < i && !inGroup; ++q)
                if (auto g = knurlGroupAt(p.plan.cuts, q); g && g->first < i && i <= g->last) inGroup = true;
        }
        if (partsOf) {
            Json owned = Json::array();
            if (kg) j["pattern"] = kg->crossed ? Json{{"count", kg->count}, {"crossed", true}} : Json{{"count", kg->count}};
            for (const auto& src : inGroup ? std::vector<std::string>{} : parts)
                for (const auto& ap : partsOf->assemblyParts)
                    if (ap.path == src && !doc::isLibraryRef(ap.file)) {
                        const Json frame = frameJson(moved(inverse(ap.world), toolFrame(p.frame, c)));
                        auto same = std::find_if(owned.begin(), owned.end(), [&](const Json& e) {
                            return e["element"] == ap.element && e["file"] == ap.file && framesNear(e["frame"], frame);
                        });
                        if (same != owned.end()) {
                            if (!same->contains("sources")) (*same)["sources"] = Json::array({(*same)["source"]});
                            (*same)["sources"].push_back(src);
                            continue;
                        }
                        owned.push_back({{"source", src}, {"element", ap.element}, {"file", ap.file}, {"frame", frame}});
                    }
            j["owned"] = owned;
            j["tool"] = Json::object();
            toolFields(geomOf(c), j["tool"]);
        }
        cuts.push_back(j);
    }
    for (const auto& x : p.plan.parts) {
        if (x.trim.empty() || x.trimSize <= 0) continue;
        const ConnectionFrame& F = p.frame;
        ConnectionFrame t;
        t.O = F.at(x.trimPoint[0], x.trimPoint[1], x.trimPoint[2]);
        t.Z = (x.trimNormal[0] * F.X + x.trimNormal[1] * F.Y + x.trimNormal[2] * F.Z).normalized();
        const Vec3 any = std::abs(t.Z.dot(F.X)) < 0.9 ? F.X : F.Y;
        t.X = (any - any.dot(t.Z) * t.Z).normalized();
        t.Y = t.Z.cross(t.X);
        const double S = x.trimSize;
        Json j = {{"output", x.id}, {"title", x.title}, {"parts", Json::array()}, {"changed", Json::array()}, {"trim", x.trim}};
        j["partOutput"] = x.id;
        j["frame"] = frameJson(moved(inverse(connectionPartMotion(F, x)), t));
        j["tool"] = {{"box", {{"x", Json::array({-S, S})}, {"y", Json::array({-S, S})}, {"z", Json::array({0.0, S})}}}};
        cuts.push_back(j);
    }
    r["cuts"] = cuts;
    Json parts = Json::array();
    for (const auto& x : p.plan.parts) {
        const Motion3 M = connectionPartMotion(p.frame, x);
        Json w = Json::array();
        for (int i = 0; i < 9; ++i) w.push_back(M.R(i / 3, i % 3));
        for (int i = 0; i < 3; ++i) w.push_back(M.t[i]);
        auto lib = libraries.find(x.table);
        parts.push_back({{"output", x.id}, {"title", x.title}, {"table", x.table}, {"library", lib != libraries.end() ? lib->second : std::string()},
                         {"row", x.row}, {"designation", x.designation}, {"world", w}});
        if (!x.vars.empty()) {
            Json v = Json::object();
            for (const auto& [name, value] : x.vars) v[name] = value;
            parts.back()["vars"] = v;
        }
    }
    r["parts"] = parts;
    r["cut"] = partsOf ? "parts" : "assembly";
    return r;
}

EvalPtr RegenEngine::evalConnection(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut) {
    const Json& d = c.f.pattern()->def();
    const doc::SolutionCopy* copy = c.d.solution(d["solution"].get<std::string>());
    if (!copy) {
        c.error(Error("SOL_NOT_FOUND").with("id", d["solution"].get<std::string>()), "/solution");
        return finish(c, input);
    }
    if (auto s = solutions::checkDefinition(copy->definition); !s) {
        c.error(s.error());
        return finish(c, input);
    }
    const solutions::Definition def = solutions::parseDefinition(copy->definition);
    const Json tableMap = d.contains("tables") ? d["tables"] : Json::object();
    std::vector<Json> perPoint;
    bool byAxes = false;
    {
        auto pos = connectionPositions(c.d.active(), *input, def, d["inputs"], &byAxes);
        if (!pos) {
            c.error(pos.error(), "/inputs/" + def.framePoint);
            return finish(c, input);
        }
        perPoint = std::move(*pos);
        mergeCoincidentPositions(k_, *input, def, perPoint);
    }
    const solutions::TableProvider tables = connectionTables(c.d, *copy, tableMap);
    std::vector<ConnectionPlan> plans;
    for (const auto& in : perPoint) {
        plans.push_back(planConnection(k_, def, tables, in, d["choices"], *input, c.cancel));
        const ConnectionPlan& plan = plans.back();
        if (plan.plan.error) {
            if (plan.plan.error->code == "KERNEL_CANCELLED") {
                cancelledOut = true;
                return nullptr;
            }
            c.error(*plan.plan.error);
            return finish(c, input);
        }
        for (const auto& w : plan.plan.warnings)
            if (std::none_of(c.messages.begin(), c.messages.end(), [&](const Message& m) { return m.e.code == w.code && m.e.params == w.params; }))
                c.warning(w);
    }
    std::map<std::string, std::string> libraries;
    if (tableMap.is_object())
        for (auto it = tableMap.begin(); it != tableMap.end(); ++it) libraries[it.key()] = it.value().get<std::string>();
    for (const auto& plan : plans)
        for (const auto& p : plan.plan.parts) {
            auto lib = libraries.find(p.table);
            const doc::LibraryPart* lp = lib != libraries.end() ? c.d.libraryPart(lib->second) : nullptr;
            if (!lp || libraryCopyElement(*lp).empty()) {
                c.error(Error("SOL_LIBRARY_NOT_FOUND").with("name", p.table));
                return finish(c, input);
            }
        }
    const bool partsMode = d.contains("cut") && d["cut"] == "parts";
    kernel::Shape preview;
    std::vector<Json> reports;
    auto missed = [&](const ConnectionPlan& plan, const solutions::CutPlan& cut, const std::vector<std::string>& targets,
                      const std::vector<std::string>& changedParts) {
        for (const auto& t : targets) {
            if (std::find(changedParts.begin(), changedParts.end(), t) != changedParts.end()) continue;
            const auto sp = std::find_if(st->assemblyParts.begin(), st->assemblyParts.end(), [&](const AssemblyPart& a) { return a.path == t; });
            if (sp == st->assemblyParts.end() || !sp->local) continue;
            const ConnectionFrame tf = toolFrame(plan.frame, cut);
            auto g = grownTool(k_, moved(inverse(sp->world), tf), geomOf(cut));
            if (g && readyPlace(k_, sp->local->bodies, g->shape, c.cancel)) continue;
            const ConnectionFrame lf = moved(inverse(sp->world), tf);
            if (!cut.thread && clearanceHole(k_, sp->local->bodies, lf, geomOf(cut), c.cancel)) continue;
            c.warning(cutMissed(cut.title, t, tf, geomOf(cut)));
        }
    };
    for (size_t pk = 0; pk < plans.size(); ++pk) {
        const ConnectionPlan& plan = plans[pk];
        const std::string pointTag = pk == 0 ? std::string() : "p" + std::to_string(pk + 1);
        const Json report0 = connectionReport(plan, libraries);
        std::vector<std::vector<std::string>> changed;
        for (size_t i = 0; i < plan.plan.cuts.size(); ++i) {
            const auto& cut = plan.plan.cuts[i];
            const ConnectionFrame toolF = toolFrame(plan.frame, cut);
            const std::string copyTag = cut.copy == 0 ? std::string() : "c" + std::to_string(cut.copy);
            const auto targets = report0["cuts"][i]["parts"].get<std::vector<std::string>>();
            changed.emplace_back();
            if (targets.empty()) continue;
            if (const auto kg = cut.add ? std::optional<KnurlGroup>() : knurlGroupAt(plan.plan.cuts, i)) {
                std::vector<size_t> order;
                for (int k = 0; k < kg->count; ++k) order.push_back(kg->plus + size_t(k));
                if (kg->crossed)
                    for (int k = 0; k < kg->count; ++k) order.push_back(kg->minus + size_t(k));
                struct Job {
                    std::string path;
                    Motion3 move;
                    std::string tag;
                };
                std::vector<Job> jobs;
                const std::vector<AssemblyPart> partsNow = st->assemblyParts;
                for (size_t n = 0; n < targets.size(); ++n) {
                    const std::string tag = !partsMode || n == 0 ? std::string() : "t" + std::to_string(n + 1);
                    const auto sp = std::find_if(partsNow.begin(), partsNow.end(), [&](const AssemblyPart& a) { return a.path == targets[n]; });
                    if (!partsMode) {
                        jobs.push_back({std::string(), Motion3(), tag});
                        break;
                    }
                    if (sp == partsNow.end()) continue;
                    if (doc::isLibraryRef(sp->file)) {
                        jobs.push_back({sp->path, Motion3(), tag});
                        continue;
                    }
                    for (const auto& q : partsNow)
                        if (q.element == sp->element && q.file == sp->file) jobs.push_back({q.path, q.world * inverse(sp->world), tag});
                }
                auto buildCuts = [this, &c, &plan, &pointTag](const std::vector<size_t>& which, const Motion3& m, const std::string& tag,
                                                               ToolBuild& tb, kernel::Shape* first, std::vector<std::vector<std::string>>* raw) {
                    std::vector<ToolBuild> pieces;
                    for (size_t q : which) {
                        const auto& cq = plan.plan.cuts[q];
                        auto r = buildTool(k_, moved(m, toolFrame(plan.frame, cq)), geomOf(cq));
                        if (!r) {
                            c.kernelError(r.error());
                            return false;
                        }
                        ToolBuild piece = generatedTool(c, *r);
                        if (raw) raw->push_back(piece.bases);
                        suffixSides(piece.bases, c.f.id(), "o" + std::to_string(cq.index) + "c" + std::to_string(cq.copy) + pointTag + tag);
                        if (first && first->null()) *first = r->shape;
                        pieces.push_back(std::move(piece));
                    }
                    std::vector<kernel::Shape> shapes;
                    std::vector<naming::InputNames> ins;
                    for (const auto& x : pieces) shapes.push_back(x.shape), ins.push_back(inputOf(x.bases));
                    const kernel::OpResult comb = kernel::booleans(k_).combine(shapes);
                    std::vector<Error> nw;
                    tb.bases = naming::assignBases(naming::OpKind::Combine, c.f.id(), comb, ins, &nw);
                    for (auto& w : nw) c.warning(w);
                    tb.shape = comb.shape;
                    tb.ok = true;
                    return true;
                };
                for (const auto& job : jobs) {
                    std::vector<size_t> firsts{kg->plus};
                    if (kg->crossed) firsts.push_back(kg->minus);
                    ToolBuild tb;
                    std::vector<std::vector<std::string>> raw;
                    if (!buildCuts(firsts, job.move, job.tag, tb, &preview, &raw)) return fail(c, input, cancelledOut, preview);
                    auto knurl = std::make_shared<KnurlTool>();
                    knurl->spec = knurlSpec(kg->wedge, kg->count, cut.box[4], cut.box[5], cut.twist, kg->crossed, moved(job.move, plan.frame));
                    for (size_t si = 0; si < firsts.size(); ++si)
                        for (int k = 0; k < kg->count; ++k) {
                            std::vector<std::string> b = raw[si];
                            const auto& cq = plan.plan.cuts[firsts[si] + size_t(k)];
                            suffixSides(b, c.f.id(), "o" + std::to_string(cq.index) + "c" + std::to_string(cq.copy) + pointTag + job.tag);
                            knurl->bases.push_back(std::move(b));
                        }
                    knurl->full = [buildCuts, order, job](const Motion3& m, ToolBuild& whole) {
                        return buildCuts(order, m * job.move, job.tag, whole, nullptr, nullptr);
                    };
                    tb.knurl = knurl;
                    std::vector<std::string> ch;
                    const std::set<std::string> set(targets.begin(), targets.end());
                    auto isTarget = [&](const std::string& path) { return partsMode ? path == job.path : set.count(path) > 0; };
                    if (!applyPartsOperation(c, *st, "cut", tb, isTarget, ch)) return fail(c, input, cancelledOut, preview);
                    for (const auto& x : ch)
                        if (std::find(changed.back().begin(), changed.back().end(), x) == changed.back().end()) changed.back().push_back(x);
                }
                missed(plan, cut, targets, changed.back());
                for (; i < kg->last; ++i) changed.push_back(changed.back());
                continue;
            }
            if (partsMode) {
                struct Job {
                    std::string path;
                    ConnectionFrame frame;
                    std::string tag;
                };
                std::vector<Job> jobs;
                const std::vector<AssemblyPart> partsNow = st->assemblyParts;
                for (size_t n = 0; n < targets.size(); ++n) {
                    const std::string tag = "o" + std::to_string(cut.index) + copyTag + pointTag + (n == 0 ? std::string() : "t" + std::to_string(n + 1));
                    const auto sp = std::find_if(partsNow.begin(), partsNow.end(), [&](const AssemblyPart& a) { return a.path == targets[n]; });
                    if (sp == partsNow.end()) continue;
                    if (doc::isLibraryRef(sp->file)) {
                        jobs.push_back({sp->path, toolF, tag});
                        continue;
                    }
                    const ConnectionFrame local = moved(inverse(sp->world), toolF);
                    for (const auto& q : partsNow)
                        if (q.element == sp->element && q.file == sp->file) jobs.push_back({q.path, moved(q.world, local), tag});
                }
                for (const auto& job : jobs) {
                    auto r = buildTool(k_, job.frame, geomOf(cut));
                    if (!r) {
                        c.kernelError(r.error());
                        return fail(c, input, cancelledOut);
                    }
                    ToolBuild tb = generatedTool(c, *r);
                    suffixSides(tb.bases, c.f.id(), job.tag);
                    if (preview.null()) preview = r->shape;
                    std::vector<std::string> ch;
                    if (!applyPartsOperation(c, *st, cut.add ? "add" : "cut", tb, [&](const std::string& path) { return path == job.path; }, ch)) {
                        return fail(c, input, cancelledOut, preview);
                    }
                    for (const auto& x : ch)
                        if (std::find(changed.back().begin(), changed.back().end(), x) == changed.back().end()) changed.back().push_back(x);
                }
                if (!cut.add) missed(plan, cut, targets, changed.back());
                continue;
            }
            size_t last = i;
            if (cut.copy != 0)
                while (last + 1 < plan.plan.cuts.size() && plan.plan.cuts[last + 1].index == cut.index && plan.plan.cuts[last + 1].copy != 0 &&
                       report0["cuts"][last + 1]["parts"].get<std::vector<std::string>>() == targets)
                    ++last;
            std::vector<ToolBuild> pieces;
            for (size_t j = i; j <= last; ++j) {
                const auto& cj = plan.plan.cuts[j];
                auto r = buildTool(k_, toolFrame(plan.frame, cj), geomOf(cj));
                if (!r) {
                    c.kernelError(r.error());
                    return fail(c, input, cancelledOut);
                }
                ToolBuild piece = generatedTool(c, *r);
                const std::string tag = cj.copy == 0 ? std::string() : "c" + std::to_string(cj.copy);
                suffixSides(piece.bases, c.f.id(), "o" + std::to_string(cj.index) + tag + pointTag);
                if (preview.null()) preview = r->shape;
                pieces.push_back(std::move(piece));
            }
            ToolBuild tb;
            if (pieces.size() == 1) {
                tb = std::move(pieces.front());
            } else {
                std::vector<kernel::Shape> shapes;
                std::vector<naming::InputNames> ins;
                for (const auto& x : pieces) shapes.push_back(x.shape), ins.push_back(inputOf(x.bases));
                const kernel::OpResult comb = kernel::booleans(k_).combine(shapes);
                std::vector<Error> nw;
                tb.bases = naming::assignBases(naming::OpKind::Combine, c.f.id(), comb, ins, &nw);
                for (auto& w : nw) c.warning(w);
                tb.shape = comb.shape;
                tb.ok = true;
            }
            const std::set<std::string> set(targets.begin(), targets.end());
            if (!applyPartsOperation(c, *st, cut.add ? "add" : "cut", tb, [&](const std::string& path) { return set.count(path) > 0; }, changed.back())) {
                return fail(c, input, cancelledOut, preview);
            }
            if (!cut.add) missed(plan, cut, targets, changed.back());
            for (; i < last; ++i) changed.push_back(changed.back());
        }
        reports.push_back(connectionReport(plan, libraries, changed, partsMode ? input.get() : nullptr));
        if (partsMode) mergeCoaxialOwned(k_, *input, reports.back());
    }
    st->connections[c.f.id()] = mergePointReports(reports, byAxes ? "axes" : "points");
    if (partsMode) sharedPartWarnings(c, st->connections[c.f.id()]);
    nameTableMessages(c, *input, *st);
    return finish(c, st, preview);
}

namespace {

bool partExtent(const kernel::Kernel& k, const PartState& part, const ConnectionFrame& F, double& lo, double& hi) {
    BBox3 all;
    for (const auto& b : part.bodies) all.extend(kernel::measure(k).bbox(b.shape));
    if (all.isEmpty()) return false;
    lo = std::numeric_limits<double>::infinity(), hi = -lo;
    for (int i = 0; i < 8; ++i) {
        const Point3 c((i & 1) ? all.max().x() : all.min().x(), (i & 2) ? all.max().y() : all.min().y(), (i & 4) ? all.max().z() : all.min().z());
        const double z = (c - F.O).dot(F.Z);
        lo = std::min(lo, z), hi = std::max(hi, z);
    }
    return true;
}

bool constantAlong(const ToolGeom& g, double lo, double hi) {
    const double e = solutions::SOL_SYNC_TOL;
    if (g.kind != ToolGeom::Kind::Revolve) return g.box[4] <= lo + e && g.box[5] >= hi - e && g.twist == 0;
    if (g.pts.empty()) return false;
    double zmin = g.pts[0].second, zmax = zmin;
    for (const auto& [r, z] : g.pts) {
        if (z > lo + e && z < hi - e) return false;
        zmin = std::min(zmin, z), zmax = std::max(zmax, z);
    }
    if (zmin > lo + e || zmax < hi - e) return false;
    for (size_t i = 0; i < g.pts.size(); ++i) {
        const size_t j = (i + 1) % g.pts.size();
        const auto& [ra, za] = g.pts[i];
        const auto& [rb, zb] = g.pts[j];
        if (std::min(za, zb) >= hi - e || std::max(za, zb) <= lo + e) continue;
        if (std::abs(ra - rb) > e || g.arcs.count(j)) return false;
    }
    return true;
}

bool sameDirections(const ConnectionFrame& a, const ConnectionFrame& b) {
    const double e = solutions::SOL_SYNC_TOL;
    return (a.X - b.X).norm() <= e && (a.Y - b.Y).norm() <= e && (a.Z - b.Z).norm() <= e && (b.O - a.O).cross(a.Z).norm() <= e;
}

}

void mergeCoaxialOwned(const kernel::Kernel& k, const PartState& partsOf, Json& report) {
    if (!report.contains("cuts")) return;
    for (auto& cut : report["cuts"]) {
        if (!cut.contains("owned") || cut["owned"].size() < 2 || cut.contains("thread") || !cut.contains("tool")) continue;
        const ToolGeom g = geomOf(cut["tool"]);
        auto constant = [&](const Json& e) {
            for (const auto& ap : partsOf.assemblyParts)
                if (ap.path == e["source"].get<std::string>() && ap.local) {
                    double lo = 0, hi = 0;
                    return partExtent(k, *ap.local, frameFromJson(e["frame"]), lo, hi) && constantAlong(g, lo, hi);
                }
            return false;
        };
        Json out = Json::array();
        for (const auto& e : cut["owned"]) {
            auto same = std::find_if(out.begin(), out.end(), [&](const Json& o) {
                return o["element"] == e["element"] && o["file"] == e["file"] && sameDirections(frameFromJson(o["frame"]), frameFromJson(e["frame"])) &&
                       constant(o) && constant(e);
            });
            if (same == out.end()) {
                out.push_back(e);
                continue;
            }
            if (!same->contains("sources")) (*same)["sources"] = Json::array({(*same)["source"]});
            for (const auto& x : e.contains("sources") ? e["sources"] : Json::array({e["source"]})) (*same)["sources"].push_back(x);
        }
        cut["owned"] = out;
    }
}

void sharedPartWarnings(detail::Ctx& c, Json& report) {
    std::vector<std::string> elements;
    for (const auto& cut : report.value("cuts", Json::array()))
        for (const auto& e : cut.value("owned", Json::array()))
            if (e.value("file", std::string()).empty()) {
                const std::string el = e.value("element", std::string());
                if (std::find(elements.begin(), elements.end(), el) == elements.end()) elements.push_back(el);
            }
    const std::string self = c.d.active().id();
    for (const auto& el : elements) {
        std::vector<std::string> others;
        for (const auto& a : c.d.elements())
            if (a.isAssembly() && a.id() != self &&
                std::any_of(a.instances().begin(), a.instances().end(), [&](const doc::Instance& in) { return in.refFile().empty() && in.refElement() == el; }))
                others.push_back(a.id());
        if (others.empty()) continue;
        Error w = Error("SOL_PART_SHARED").with("element", el).with("ids", others);
        c.warning(w);
        if (!report.contains("warnings")) report["warnings"] = Json::array();
        report["warnings"].push_back({{"code", w.code}, {"element", el}, {"ids", others}});
    }
}

EvalPtr RegenEngine::evalConnectionCut(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut) {
    const Json& d = c.f.pattern()->def();
    if (d.contains("sheetOps")) return evalSheetOps(c, input, st, cancelledOut);
    const ConnectionFrame F = frameFromJson(d["frame"]);
    const ToolGeom geom = geomOf(d);
    const std::vector<std::pair<double, double>>& rz = geom.pts;
    const bool patterned = d.contains("pattern");
    const int count = patterned ? d["pattern"]["count"].get<int>() : 1;
    const bool crossed = patterned && d["pattern"].value("crossed", false);
    struct Copy {
        ConnectionFrame frame;
        ToolGeom geom;
        std::string tag;
    };
    std::vector<Copy> copies;
    if (!patterned) {
        copies.push_back({F, geom, std::string()});
    } else {
        std::vector<std::pair<double, std::string>> systems{{geom.twist, "c"}};
        if (crossed) systems.push_back({-geom.twist, "x"});
        if (crossed && geom.twist < 0) std::swap(systems[0], systems[1]);
        for (const auto& [twist, letter] : systems)
            for (int k = 1; k <= count; ++k) {
                const double a = (k - 1) * 2 * std::numbers::pi / count;
                ConnectionFrame fk = F;
                fk.X = std::cos(a) * F.X + std::sin(a) * F.Y;
                fk.Y = F.Z.cross(fk.X);
                ToolGeom gk = geom;
                gk.twist = twist;
                copies.push_back({fk, gk, letter + std::to_string(k)});
            }
    }
    auto buildCopies = [this, &c, &copies](const std::vector<size_t>& which, const Motion3& m, ToolBuild& tb, std::vector<std::vector<std::string>>* raw) {
        std::vector<ToolBuild> pieces;
        for (size_t q : which) {
            const auto& cp = copies[q];
            auto r = buildTool(k_, moved(m, cp.frame), cp.geom);
            if (!r) {
                c.kernelError(r.error());
                return false;
            }
            ToolBuild piece = generatedTool(c, *r);
            if (raw) raw->push_back(piece.bases);
            if (!cp.tag.empty()) suffixSides(piece.bases, c.f.id(), cp.tag);
            pieces.push_back(std::move(piece));
        }
        if (pieces.size() == 1) {
            tb = std::move(pieces.front());
            return true;
        }
        std::vector<kernel::Shape> shapes;
        std::vector<naming::InputNames> ins;
        for (const auto& x : pieces) shapes.push_back(x.shape), ins.push_back(inputOf(x.bases));
        const kernel::OpResult comb = kernel::booleans(k_).combine(shapes);
        std::vector<Error> nw;
        tb.bases = naming::assignBases(naming::OpKind::Combine, c.f.id(), comb, ins, &nw);
        for (auto& w : nw) c.warning(w);
        tb.shape = comb.shape;
        tb.ok = true;
        return true;
    };
    std::vector<size_t> all(copies.size());
    for (size_t q = 0; q < all.size(); ++q) all[q] = q;
    ToolBuild tb;
    const auto wedge = patterned && geom.kind == ToolGeom::Kind::Prism && geom.arcs.empty() && (crossed || geom.twist >= 0) ? vWedge(geom.pts)
                                                                                                                         : std::nullopt;
    if (wedge) {
        std::vector<size_t> firsts{0};
        if (crossed) firsts.push_back(size_t(count));
        std::vector<std::vector<std::string>> raw;
        if (!buildCopies(firsts, Motion3(), tb, &raw)) return fail(c, input, cancelledOut);
        auto knurl = std::make_shared<KnurlTool>();
        knurl->spec = knurlSpec(*wedge, count, geom.box[4], geom.box[5], geom.twist, crossed, F);
        for (size_t q = 0; q < copies.size(); ++q) {
            std::vector<std::string> b = raw[q / size_t(count)];
            suffixSides(b, c.f.id(), copies[q].tag);
            knurl->bases.push_back(std::move(b));
        }
        knurl->full = [buildCopies, all](const Motion3& m, ToolBuild& whole) { return buildCopies(all, m, whole, nullptr); };
        tb.knurl = knurl;
    } else if (!buildCopies(all, Motion3(), tb, nullptr)) {
        return fail(c, input, cancelledOut);
    }
    const std::vector<Body> before = st->bodies;
    const size_t mark = c.messages.size();
    const bool add = d.value("operation", std::string()) == "add";
    if (!applyOperation(c, *st, add ? "add" : "cut", tb)) {
        return fail(c, input, cancelledOut, tb.shape);
    }
    for (size_t i = mark; i < c.messages.size() && !add; ++i) {
        if (c.messages[i].error || c.messages[i].e.code != "REGEN_NO_EFFECT") continue;
        c.messages.erase(c.messages.begin() + long(i));
        bool ready = true;
        for (const auto& cp : copies) {
            auto g = grownTool(k_, cp.frame, cp.geom);
            ready = ready && ((g && readyPlace(k_, before, g->shape, c.cancel)) ||
                              (!d.contains("thread") && clearanceHole(k_, before, cp.frame, cp.geom, c.cancel)));
        }
        if (!ready) c.warning(cutMissed(d.value("title", std::string()), c.d.active().name(), F, geom));
        break;
    }
    rename(k_, *st);
    if (d.contains("thread") && d.contains("revolve")) {
        double radius = 0;
        if (d.contains("diameter")) radius = d["diameter"].get<double>() / 2;
        else
            for (const auto& v : rz)
                if (v.first > 0 && (radius == 0 || v.first < radius)) radius = v.first;
        const double td = d["thread"]["d"].get<double>(), pitch = d["thread"]["pitch"].get<double>();
        double t0 = 1e300, t1 = -1e300;
        const std::string wall = c.f.id() + ".side(";
        for (const auto& fe : st->names.faces) {
            if (fe.full.rfind(wall, 0) != 0) continue;
            const auto& sh = st->bodies.at(fe.body).shape;
            const auto si = kernel::geometry(k_).faceSurface(sh, fe.face);
            if (si.kind != kernel::SurfaceInfo::Kind::Cylinder || std::abs(si.radius - radius) > 1e-6) continue;
            if (auto rg = kernel::axialRange(k_, sh, fe.face, F.O, F.Z)) t0 = std::min(t0, rg->first), t1 = std::max(t1, rg->second);
        }
        if (t1 > t0) {
            std::string des = "M" + canonicalNumber(td);
            const auto spec = threadSpec(des);
            if (!spec || std::abs((*spec)["pitch"].get<double>() - pitch) > 1e-9) des += "x" + canonicalNumber(pitch);
            st->threads.push_back({c.f.id(), des, true, F.O + t0 * F.Z, F.Z, radius, td, pitch,
                                   std::min(d["thread"]["length"].get<double>(), t1 - t0)});
        }
    }
    nameTableMessages(c, *input, *st);
    return finish(c, st, tb.shape);
}

}
