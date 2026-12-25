// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "mold/mold.h"

#include "kernel/algorithms.h"
#include "kernel/kernel_forming.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_tessellation.h"
#include "kernel/kernel_topology.h"
#include "kernel/queries.h"
#include "kernel/tessellation.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <string>

namespace construe::mold {

namespace {

Error badDirection() { return Error("MOLD_BAD_DIRECTION"); }
Error badValue(const std::string& name, double actual) { return Error("MOLD_BAD_VALUE").with("name", name).with("actual", actual); }

bool usable(const Vec3& d) { return d.allFinite() && d.norm() > 1e-12; }

std::vector<Point3> samples(const kernel::FaceMesh& m) {
    std::vector<Point3> out;
    for (size_t t = 0; t + 2 < m.triangles.size(); t += 3) {
        Point3 c = Point3::Zero();
        for (int i = 0; i < 3; ++i) {
            const size_t v = m.triangles[t + size_t(i)];
            c += Point3(m.positions[3 * v], m.positions[3 * v + 1], m.positions[3 * v + 2]);
        }
        out.push_back(c / 3);
    }
    return out;
}

double segmentDistance(const Point3& p, const Point3& a, const Point3& b) {
    const Vec3 ab = b - a;
    const double l2 = ab.squaredNorm();
    const double t = l2 > 0 ? std::clamp((p - a).dot(ab) / l2, 0.0, 1.0) : 0.0;
    return (p - (a + t * ab)).norm();
}

bool insidePolygon(const std::vector<Point2>& poly, const Point2& q) {
    bool in = false;
    for (size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++) {
        const Point2& a = poly[i];
        const Point2& b = poly[j];
        if ((a.y() > q.y()) != (b.y() > q.y()) && q.x() < (b.x() - a.x()) * (q.y() - a.y()) / (b.y() - a.y()) + a.x()) in = !in;
    }
    return in;
}

}

Result<DraftAnalysis> analyzeDraft(const kernel::Kernel& k, const kernel::Shape& body, const DraftOptions& options) {
    if (!usable(options.dir)) return badDirection();
    const Vec3 dir = options.dir.normalized();
    auto tess = kernel::tessellation(k).tessellate(body, kernel::TessParams(MOLD_SAMPLE_DEFLECTION, 0.5));
    if (!tess) return tess.error();
    const int nf = kernel::topology(k).counts(body).faces;
    std::vector<std::vector<Point3>> pts(size_t(std::max(nf, 0)));
    for (const auto& m : tess->faces)
        if (m.face >= 0 && m.face < nf) pts[size_t(m.face)] = samples(m);
    DraftAnalysis a;
    for (const DraftClass c : {DraftClass::Positive, DraftClass::Negative, DraftClass::NeedsDraft, DraftClass::Vertical, DraftClass::Crossing})
        a.counts[c] = 0;
    const auto& geo = kernel::geometry(k);
    for (int f = 0; f < nf; ++f) {
        FaceDraft fd;
        fd.face = f;
        std::vector<Point3> ps = pts[size_t(f)];
        if (ps.empty()) ps.push_back(kernel::measure(k).faceCentroid(body, f));
        double lo = std::numeric_limits<double>::infinity(), hi = -lo;
        for (const Point3& p : ps) {
            const Point3 q = geo.closestPointOnFace(body, f, p);
            const Vec3 n = geo.faceNormalAt(body, f, q).normalized();
            const double ang = std::asin(std::clamp(n.dot(dir), -1.0, 1.0));
            lo = std::min(lo, ang), hi = std::max(hi, ang);
            if (!fd.undercut) {
                const Point3 o = q + MOLD_RAY_OFFSET * n;
                fd.undercut = geo.rayHitsShape(body, o, dir, 0) && geo.rayHitsShape(body, o, -dir, 0);
            }
        }
        fd.minAngle = lo, fd.maxAngle = hi;
        const double tol = MOLD_VERTICAL_TOL;
        if (std::abs(lo) <= tol && std::abs(hi) <= tol) fd.cls = DraftClass::Vertical;
        else if (lo < -tol && hi > tol) fd.cls = DraftClass::Crossing;
        else if (lo >= options.minAngle) fd.cls = DraftClass::Positive;
        else if (hi <= -options.minAngle) fd.cls = DraftClass::Negative;
        else fd.cls = DraftClass::NeedsDraft;
        ++a.counts[fd.cls];
        if (fd.undercut) a.undercuts.push_back(f);
        a.faces.push_back(fd);
    }
    return a;
}

Result<std::vector<Polyline>> partingPolylines(const kernel::Kernel& k, const kernel::Shape& body, const DraftAnalysis& analysis, const Vec3& dirIn) {
    if (!usable(dirIn)) return badDirection();
    const Vec3 dir = dirIn.normalized();
    const auto topo = kernel::canonicalTopology(k, body);
    auto tess = kernel::tessellation(k).tessellate(body, kernel::TessParams(MOLD_SAMPLE_DEFLECTION, 0.5));
    if (!tess) return tess.error();
    const auto& geo = kernel::geometry(k);
    std::vector<Polyline> out;
    auto undercut = [&](int f) { return std::binary_search(analysis.undercuts.begin(), analysis.undercuts.end(), f); };
    auto side = [&](int face, const Point3& p) {
        const Vec3 n = geo.faceNormalAt(body, face, geo.closestPointOnFace(body, face, p)).normalized();
        return std::asin(std::clamp(n.dot(dir), -1.0, 1.0)) >= -MOLD_VERTICAL_TOL;
    };
    for (const auto& em : tess->edges) {
        if (em.edge < 0 || em.edge >= int(topo.logicalEdges.size())) continue;
        const auto& le = topo.logicalEdges[size_t(em.edge)];
        if (le.edges.empty() || le.faces.first == le.faces.second) continue;
        if (undercut(le.faces.first) || undercut(le.faces.second)) continue;
        const Point3 mid = kernel::measure(k).edgeMidpoint(body, le.edges.front());
        if (side(le.faces.first, mid) == side(le.faces.second, mid)) continue;
        Polyline pl;
        pl.edge = em.edge;
        for (const auto& line : em.polylines)
            for (size_t i = 0; i + 2 < line.size(); i += 3) {
                const Point3 p(line[i], line[i + 1], line[i + 2]);
                if (pl.points.empty() || (pl.points.back() - p).norm() > 1e-9) pl.points.push_back(p);
            }
        if (pl.points.size() >= 2) out.push_back(std::move(pl));
    }
    const kernel::KernelForming* fm = kernel::forming(k);
    bool crossing = false;
    for (const auto& fd : analysis.faces) crossing = crossing || fd.cls == DraftClass::Crossing;
    if (crossing) {
        if (!fm) return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("silhouette"));
        auto sil = fm->silhouette(body, dir);
        if (!sil) return sil.error();
        for (const auto& c : *sil) {
            if (c.face < 0 || c.face >= int(analysis.faces.size()) || analysis.faces[size_t(c.face)].cls != DraftClass::Crossing || undercut(c.face)) continue;
            Polyline pl;
            pl.face = c.face;
            pl.points = c.points;
            if (c.closed && !c.points.empty()) pl.points.push_back(c.points.front());
            out.push_back(std::move(pl));
        }
    }
    return out;
}

std::vector<Chain> chainPolylines(const std::vector<Polyline>& polylines, double tol) {
    std::vector<Chain> out;
    std::vector<bool> used(polylines.size(), false);
    auto near = [&](const Point3& a, const Point3& b) { return (a - b).norm() <= tol; };
    for (size_t s = 0; s < polylines.size(); ++s) {
        if (used[s] || polylines[s].points.size() < 2) continue;
        used[s] = true;
        Chain c;
        c.points = polylines[s].points;
        c.pieces = {int(s)};
        for (int pass = 0; pass < 2; ++pass) {
            for (bool grown = true; grown;) {
                grown = false;
                if (near(c.points.front(), c.points.back()) && c.points.size() > 2) break;
                for (size_t i = 0; i < polylines.size() && !grown; ++i) {
                    if (used[i] || polylines[i].points.size() < 2) continue;
                    const auto& p = polylines[i].points;
                    const Point3& end = pass == 0 ? c.points.back() : c.points.front();
                    std::vector<Point3> add;
                    if (near(p.front(), end)) add.assign(p.begin() + 1, p.end());
                    else if (near(p.back(), end)) add.assign(p.rbegin() + 1, p.rend());
                    else continue;
                    if (pass == 0) c.points.insert(c.points.end(), add.begin(), add.end());
                    else c.points.insert(c.points.begin(), add.rbegin(), add.rend());
                    used[i] = true;
                    c.pieces.push_back(int(i));
                    grown = true;
                }
            }
        }
        c.closed = c.points.size() > 2 && near(c.points.front(), c.points.back());
        if (c.closed) c.points.pop_back();
        std::sort(c.pieces.begin(), c.pieces.end());
        out.push_back(std::move(c));
    }
    return out;
}

std::vector<int> windowChains(const std::vector<Chain>& chains, const Vec3& dirIn) {
    std::vector<int> out;
    if (!usable(dirIn)) return out;
    const Vec3 z = dirIn.normalized();
    const Vec3 x = z.unitOrthogonal(), y = z.cross(x);
    auto flat = [&](const Chain& c) {
        std::vector<Point2> p;
        for (const auto& q : c.points) p.emplace_back(q.dot(x), q.dot(y));
        return p;
    };
    for (size_t i = 0; i < chains.size(); ++i) {
        if (!chains[i].closed || chains[i].points.empty()) continue;
        const auto pi = flat(chains[i]);
        for (size_t j = 0; j < chains.size(); ++j) {
            if (i == j || !chains[j].closed || chains[j].points.size() < 3) continue;
            const auto pj = flat(chains[j]);
            if (std::all_of(pi.begin(), pi.end(), [&](const Point2& q) { return insidePolygon(pj, q); })) {
                out.push_back(int(i));
                break;
            }
        }
    }
    return out;
}

Result<SideCore> sideCore(const kernel::Kernel& k, const kernel::Shape& body, const std::vector<int>& faces, const Vec3& dirIn,
                          const std::optional<Vec3>& retract) {
    if (faces.empty()) return Error("MOLD_NO_FACES").with("name", std::string("faces"));
    if (!usable(dirIn)) return badDirection();
    const Vec3 z = dirIn.normalized();
    auto tess = kernel::tessellation(k).tessellate(body, kernel::TessParams(MOLD_SAMPLE_DEFLECTION, 0.5));
    if (!tess) return tess.error();
    auto listed = [&](int f) { return std::find(faces.begin(), faces.end(), f) != faces.end(); };
    Vec3 r = Vec3::Zero();
    if (retract) {
        r = *retract;
    } else {
        for (const auto& m : tess->faces) {
            if (!listed(m.face)) continue;
            for (size_t t = 0; t + 2 < m.triangles.size(); t += 3) {
                Point3 v[3];
                Vec3 n = Vec3::Zero();
                for (int i = 0; i < 3; ++i) {
                    const size_t q = m.triangles[t + size_t(i)];
                    v[i] = Point3(m.positions[3 * q], m.positions[3 * q + 1], m.positions[3 * q + 2]);
                    if (m.normals.size() >= 3 * q + 3) n += Vec3(m.normals[3 * q], m.normals[3 * q + 1], m.normals[3 * q + 2]);
                }
                const double area = 0.5 * (v[1] - v[0]).cross(v[2] - v[0]).norm();
                if (n.norm() > 0) r += n.normalized() * area;
            }
        }
    }
    r -= z * r.dot(z);
    if (!usable(r) || r.norm() < 1e-9) return badDirection();
    SideCore sc;
    sc.faces = faces;
    sc.retract = r.normalized();
    const Vec3 x = sc.retract, y = z.cross(x);
    Point3 lo = Point3::Constant(std::numeric_limits<double>::infinity()), hi = -lo;
    for (const auto& m : tess->faces) {
        if (!listed(m.face)) continue;
        for (size_t v = 0; v + 2 < m.positions.size(); v += 3) {
            const Point3 p(m.positions[v], m.positions[v + 1], m.positions[v + 2]);
            const Point3 q(p.dot(x), p.dot(y), p.dot(z));
            lo = lo.cwiseMin(q), hi = hi.cwiseMax(q);
        }
    }
    if (!lo.allFinite()) return Error("MOLD_NO_FACES").with("name", std::string("faces"));
    sc.depth = hi.x() - lo.x();
    sc.width = hi.y() - lo.y() + 2 * MOLD_SIDE_MARGIN;
    sc.stroke = sc.depth + MOLD_SIDE_STROKE_EXTRA;
    sc.boxMin = Point3(lo.x(), lo.y() - MOLD_SIDE_MARGIN, lo.z());
    sc.boxMax = Point3(hi.x(), hi.y() + MOLD_SIDE_MARGIN, hi.z());
    return sc;
}

Result<double> inclinedAngle(double depth, double ejectStroke) {
    if (!(std::isfinite(depth) && depth >= 0)) return badValue("depth", depth);
    if (!(std::isfinite(ejectStroke) && ejectStroke > 0)) return badValue("ejectStroke", ejectStroke);
    return std::atan(depth / ejectStroke);
}

Result<double> sliderPinLength(double stroke, double alpha) {
    if (!(std::isfinite(stroke) && stroke >= 0)) return badValue("stroke", stroke);
    if (!(std::isfinite(alpha) && alpha > 0 && alpha <= std::numbers::pi / 4 + 1e-12)) return badValue("alpha", alpha);
    return stroke / std::sin(alpha);
}

double channelArea(const Channel& c) {
    switch (c.kind) {
        case ChannelKind::Round: return std::numbers::pi * c.D * c.D / 4;
        case ChannelKind::HalfRound: return std::numbers::pi * c.D * c.D / 8;
        case ChannelKind::Trapezoid: return c.depth * (c.width - c.depth * std::tan(c.wallAngle));
    }
    return 0;
}

double gateVolume(const Gate& g) {
    if (g.kind == GateKind::Side) return g.b * g.h * g.l;
    const double r1 = g.d / 2, r2 = r1 + g.l * std::tan(g.cone / 2);
    return std::numbers::pi * g.l / 3 * (r1 * r1 + r1 * r2 + r2 * r2);
}

FeedDefaults feedDefaults(double s) {
    FeedDefaults f;
    f.h = 0.7 * s;
    f.b = 2 * f.h;
    f.l = 1;
    f.d = std::max(0.8 * s, 0.8);
    f.D = std::max(s + 1.5, 3.0);
    return f;
}

Result<double> nearestLength(const std::vector<double>& row, double need) {
    if (!std::isfinite(need)) return badValue("need", need);
    if (row.empty()) return badValue("row", 0);
    for (double l : row)
        if (l >= need) return l;
    return Error("MOLD_LENGTH_OVER_ROW").with("need", need).with("max", row.back());
}

std::vector<CoolingCheck> coolingViolations(const kernel::Kernel& k, const std::vector<CoolingChannel>& channels, double d, const kernel::Shape& cavity,
                                            const std::vector<Obstacle>& obstacles) {
    std::vector<CoolingCheck> out;
    const double needObstacle = std::max(0.5 * d, 3.0);
    for (size_t c = 0; c < channels.size(); ++c) {
        const Point3 a = channels[c].a, b = channels[c].b;
        const double len = (b - a).norm();
        const int steps = std::max(1, int(std::ceil(len / MOLD_COOLING_STEP)));
        auto sample = [&](int i) { return a + (b - a) * (double(i) / steps); };
        if (!cavity.null()) {
            double best = std::numeric_limits<double>::infinity();
            Point3 at = a;
            for (int i = 0; i <= steps; ++i) {
                const Point3 p = sample(i);
                const double dist = kernel::measure(k).distanceToShape(cavity, p) - d / 2;
                if (dist < best) best = dist, at = p;
            }
            if (best < d) out.push_back({CoolingCheck::Kind::Cavity, int(c), -1, best, d, at});
        }
        for (size_t o = 0; o < obstacles.size(); ++o) {
            double best = std::numeric_limits<double>::infinity();
            Point3 at = a;
            for (int i = 0; i <= steps; ++i) {
                const Point3 p = sample(i);
                const double dist = segmentDistance(p, obstacles[o].a, obstacles[o].b) - obstacles[o].radius - d / 2;
                if (dist < best) best = dist, at = p;
            }
            if (best < needObstacle) out.push_back({CoolingCheck::Kind::Obstacle, int(c), int(o), best, needObstacle, at});
        }
    }
    return out;
}

}
