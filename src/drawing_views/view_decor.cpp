// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_views/view_parts.h"
#include "drawing_views/thread_runout.h"
#include "drawing_views/section_ribs.h"
#include "drawing_views/build.h"
#include "drawing_views/sheet_views.h"
#include "expr/expression.h"
#include "regen/part_queries.h"
#include "regen/assembly_model.h"
#include "kernel/kernel_build.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_topology.h"
#include "kernel/surface_axis.h"

#include "base_geom/constants.h"
#include "base_geom/geom2.h"
#include "kernel/kernel_fwd.h"
#include "doc/model.h"

#include <algorithm>
#include <functional>
#include <limits>
#include <map>
#include <mutex>
#include <optional>
#include <array>
#include <string_view>
#include <cmath>

namespace construe::drawing::detail {

namespace {

constexpr double ON_PLANE = 1e-6;

Point3 place(const kernel::Motion& m, const Point3& p) { return regen::applyMotion(m, p); }
Vec3 turn(const kernel::Motion& m, const Vec3& v) { return regen::rotationOf(m) * v; }
Point2 project(const Frame& f, const Point3& p) { return {p.dot(f.r), p.dot(f.u)}; }

struct AxisLine {
    Point2 a, b;
    double R = 0;
};
struct CenterMark {
    Point2 c;
    double R;
};

}

void appendCenterLines(const kernel::Kernel& k, const std::vector<kernel::PlacedShape>& bodies, const Frame& f, const ToSheet& toSheet,
                       double scale, const std::optional<Cut>& cut, const std::string& role, std::vector<Primitive>& out) {
    struct Surface {
        size_t body = 0;
        kernel::SurfaceInfo::Kind kind{};
        Point3 A = Point3::Zero();
        Vec3 a = Vec3::UnitZ();
        double radius = 0, halfAngle = 0;
        double minor = 0;
        double t0 = 1e300, t1 = -1e300, phi = 0, rho = 0;
        bool touchesPlane = false;
    };
    std::vector<Surface> surfaces;
    for (size_t bi = 0; bi < bodies.size(); ++bi) {
        const auto& b = bodies[bi];
        if (b.shape.null()) continue;
        const int faces = kernel::topology(k).counts(b.shape).faces;
        for (int fi = 0; fi < faces; ++fi) {
            const kernel::SurfaceInfo s = kernel::geometry(k).faceSurface(b.shape, fi);
            if (!kernel::hasRevolutionAxis(s)) continue;
            const bool canonical = s.kind == kernel::SurfaceInfo::Kind::Cylinder || s.kind == kernel::SurfaceInfo::Kind::Cone;
            Surface g;
            g.body = bi;
            g.kind = s.kind;
            g.A = place(b.motion, s.point);
            g.a = turn(b.motion, s.dir).normalized();
            g.radius = s.radius;
            g.halfAngle = s.halfAngle;
            g.minor = s.minorRadius;
            for (int e : kernel::topology(k).faceEdges(b.shape, fi)) {
                const auto [v1, v2] = kernel::topology(k).edgeVertices(b.shape, e);
                for (int v : {v1, v2}) {
                    if (v < 0) continue;
                    const Point3 V = place(b.motion, kernel::measure(k).vertexPoint(b.shape, v));
                    const double t = (V - g.A).dot(g.a);
                    g.t0 = std::min(g.t0, t);
                    g.t1 = std::max(g.t1, t);
                    if (cut && std::abs((V - cut->origin).dot(cut->normal)) <= ON_PLANE) g.touchesPlane = true;
                }
            }
            if (!canonical) {
                const Vec3 al = s.dir.normalized();
                kernel::CurveSet q;
                q.face = fi;
                q.half = al.unitOrthogonal();
                for (const double sg : {1.0, -1.0})
                    if (auto P = kernel::geometry(k).extremePoint(b.shape, q, sg * al)) {
                        const double t = (*P - s.point).dot(al);
                        g.t0 = std::min(g.t0, t);
                        g.t1 = std::max(g.t1, t);
                    }
            }
            if (!(g.t1 - g.t0 >= 1e-6)) continue;
            const double area = kernel::measure(k).faceArea(b.shape, fi);
            if (!canonical) {
                (void)area;
                const Point3 Ql = kernel::geometry(k).closestPointOnFace(b.shape, fi, kernel::measure(k).faceCentroid(b.shape, fi));
                const Vec3 al = s.dir.normalized();
                const Vec3 rl = (Ql - s.point) - (Ql - s.point).dot(al) * al;
                const double rq = rl.norm();
                if (!(rq > 1e-6)) continue;
                const Vec3 u = rl / rq, v = al.cross(u);
                const Point3 C = Ql - rl;
                int on = 0;
                for (int i = 0; i < CENTERLINE_TURN_SAMPLES; ++i) {
                    const double th = 2 * PI * i / CENTERLINE_TURN_SAMPLES;
                    if (kernel::geometry(k).distanceToFace(b.shape, fi, C + rq * (std::cos(th) * u + std::sin(th) * v)) <= CENTERLINE_TURN_TOL) ++on;
                }
                g.phi = 2 * PI * on / CENTERLINE_TURN_SAMPLES;
                g.rho = rq;
                for (int e : kernel::topology(k).faceEdges(b.shape, fi)) {
                    const auto [v1, v2] = kernel::topology(k).edgeVertices(b.shape, e);
                    for (int vv : {v1, v2}) {
                        if (vv < 0) continue;
                        const Vec3 w = kernel::measure(k).vertexPoint(b.shape, vv) - s.point;
                        g.rho = std::max(g.rho, (w - w.dot(al) * al).norm());
                    }
                }
            } else if (s.kind == kernel::SurfaceInfo::Kind::Cylinder) {
                g.rho = s.radius;
                g.phi = g.rho > 0 ? area / (g.rho * (g.t1 - g.t0)) : 0;
            } else {
                const double ta = std::tan(s.halfAngle), ca = std::cos(s.halfAngle);
                const double r0 = std::abs(g.t0) * ta, r1 = std::abs(g.t1) * ta;
                g.rho = std::max(r0, r1);
                const double lat = (g.t1 - g.t0) / ca * (r0 + r1) / 2;
                g.phi = lat > 0 ? area / lat : 0;
            }
            auto same = std::find_if(surfaces.begin(), surfaces.end(), [&](const Surface& o) {
                if (o.body != g.body || o.kind != g.kind || o.a.cross(g.a).norm() > 1e-9) return false;
                const Vec3 w = g.A - o.A;
                if ((w - w.dot(o.a) * o.a).norm() > 1e-6) return false;
                if (g.kind == kernel::SurfaceInfo::Kind::Cylinder) return std::abs(o.radius - g.radius) <= 1e-6;
                if (g.kind == kernel::SurfaceInfo::Kind::Torus)
                    return w.norm() <= 1e-6 && std::abs(o.radius - g.radius) <= 1e-6 && std::abs(o.minor - g.minor) <= 1e-6;
                if (g.kind == kernel::SurfaceInfo::Kind::Other) return true;
                return w.norm() <= 1e-6 && std::abs(o.halfAngle - g.halfAngle) <= 1e-9 && o.a.dot(g.a) > 0;
            });
            if (same == surfaces.end()) {
                surfaces.push_back(g);
                continue;
            }
            const double shift = (g.A - same->A).dot(same->a);
            const bool along = same->a.dot(g.a) > 0;
            const double s0 = along ? shift + g.t0 : shift - g.t1, s1 = along ? shift + g.t1 : shift - g.t0;
            same->t0 = std::min(same->t0, s0);
            same->t1 = std::max(same->t1, s1);
            same->phi += g.phi;
            same->rho = std::max(same->rho, g.rho);
            same->touchesPlane = same->touchesPlane || g.touchesPlane;
        }
    }
    std::vector<AxisLine> axes;
    std::vector<CenterMark> marks;
    for (const auto& g : surfaces) {
        if (g.phi < CENTERLINE_MIN_TURN) continue;
        const double an = std::abs(g.a.dot(f.n));
        if (an <= AXIS_PARALLEL_TOL) {
            if (cut && cut->sectionOnly && std::abs((g.A - cut->origin).dot(cut->normal)) > ON_PLANE) continue;
            axes.push_back({toSheet(project(f, g.A + g.t0 * g.a)), toSheet(project(f, g.A + g.t1 * g.a)), scale * g.rho});
        } else if (1 - an <= AXIS_PARALLEL_TOL) {
            if (cut && cut->sectionOnly && !g.touchesPlane) continue;
            marks.push_back({toSheet(project(f, g.A)), scale * g.rho});
        }
    }
    std::vector<AxisLine> mergedAxes;
    for (const auto& ax : axes) {
        const Point2 d = (ax.b - ax.a).normalized();
        bool merged = false;
        for (auto& m : mergedAxes) {
            const Point2 md = (m.b - m.a).normalized();
            const double cross = md.x() * d.y() - md.y() * d.x();
            const Point2 w = ax.a - m.a;
            const double dist = std::abs(md.x() * w.y() - md.y() * w.x());
            if (std::abs(cross) > 1e-9 || dist > DRAWING_MERGE_TOL) continue;
            double lo = 0, hi = (m.b - m.a).dot(md);
            for (const Point2& q : {ax.a, ax.b}) {
                const double t = (q - m.a).dot(md);
                lo = std::min(lo, t);
                hi = std::max(hi, t);
            }
            const Point2 base = m.a;
            m.a = base + lo * md;
            m.b = base + hi * md;
            m.R = std::max(m.R, ax.R);
            merged = true;
            break;
        }
        if (!merged) mergedAxes.push_back(ax);
    }
    std::vector<CenterMark> mergedMarks;
    for (const auto& c : marks) {
        auto it = std::find_if(mergedMarks.begin(), mergedMarks.end(), [&](const CenterMark& m) { return (m.c - c.c).norm() <= DRAWING_MERGE_TOL; });
        if (it == mergedMarks.end()) mergedMarks.push_back(c);
        else it->R = std::max(it->R, c.R);
    }
    for (const auto& ax : mergedAxes) {
        const Point2 d = (ax.b - ax.a).normalized();
        const double len = (ax.b - ax.a).norm() + 2 * CENTERLINE_OVERSHOOT_MM;
        const LineType lt = len < CENTERLINE_SOLID_DIAMETER_MM || 2 * ax.R < CENTERLINE_SOLID_DIAMETER_MM ? LineType::Solid : LineType::DashDot;
        out.push_back(makeLine(ax.a - CENTERLINE_OVERSHOOT_MM * d, ax.b + CENTERLINE_OVERSHOOT_MM * d, lt, Weight::Thin, role));
    }
    for (const auto& m : mergedMarks) {
        const LineType lt = 2 * m.R < CENTERLINE_SOLID_DIAMETER_MM ? LineType::Solid : LineType::DashDot;
        const double L = m.R + CENTERLINE_OVERSHOOT_MM;
        for (const Point2& e : {Point2(1, 0), Point2(-1, 0), Point2(0, 1), Point2(0, -1)}) out.push_back(makeLine(m.c, m.c + L * e, lt, Weight::Thin, role));
    }
}

namespace {

constexpr std::array<std::string_view, 15> NO_SECTION_KINDS{"bolt", "fittedBolt", "screw", "countersunkScrew", "setScrew",
                                                            "stud", "studThrough", "nut", "washer", "springWasher",
                                                            "pin", "taperPin", "taperPinThreaded", "rivet", "countersunkRivet"};
constexpr std::array<std::string_view, 11> NO_SECTION_PACKAGE_TYPES{"bolt", "screw", "stud", "nut", "locknut", "washer",
                                                                    "lock-washer", "pin", "key", "rivet", "axle"};

}

bool libraryPartNoSection(const doc::LibraryPart& lp) {
    if (std::find(NO_SECTION_KINDS.begin(), NO_SECTION_KINDS.end(), lp.kind) != NO_SECTION_KINDS.end()) return true;
    const size_t dot = lp.package.rfind('.');
    const std::string type = dot == std::string::npos ? std::string() : lp.package.substr(dot + 1);
    return std::find(NO_SECTION_PACKAGE_TYPES.begin(), NO_SECTION_PACKAGE_TYPES.end(), type) != NO_SECTION_PACKAGE_TYPES.end();
}

bool partNoSection(const doc::Document& d, const std::string& key) {
    const size_t hash = key.rfind('#');
    if (hash == std::string::npos) return false;
    const std::string file = key.substr(0, hash), element = key.substr(hash + 1);
    if (file.empty()) {
        const int ei = d.elementIndex(element);
        return ei >= 0 && d.elements()[size_t(ei)].noSection();
    }
    if (!doc::isLibraryRef(file)) return false;
    const doc::LibraryPart* lp = d.libraryPart(doc::libraryRefId(file));
    return lp && drawing::libraryCopyNoSection(*lp, element);
}

namespace {

const doc::Element* topSubassembly(const doc::Document& d, const std::string& assembly, const std::string& path) {
    const int ai = d.elementIndex(assembly);
    const std::string top = path.substr(0, path.find('/'));
    if (ai < 0 || top.empty()) return nullptr;
    for (const auto& in : d.elements()[size_t(ai)].instances())
        if (in.id() == top) {
            if (!in.refFile().empty()) return nullptr;
            const int ei = d.elementIndex(in.refElement());
            return ei >= 0 && d.elements()[size_t(ei)].isAssembly() ? &d.elements()[size_t(ei)] : nullptr;
        }
    return nullptr;
}

}

bool hasOwnAssemblyDrawing(const doc::Document& d, const std::string& assembly) {
    for (const auto& el : d.elements()) {
        if (!el.isDrawing()) continue;
        for (const auto& sh : el.sheets())
            for (const auto& v : sh.views())
                if (v.kind() == "base" && v.refFile().empty() && v.refElement() == assembly) return true;
    }
    return false;
}

std::vector<int> uncutSubassemblyBodies(const doc::Document& d, const std::string& assembly, const std::vector<std::string>& bodyInstances) {
    std::vector<int> out;
    std::map<std::string, bool> own;
    for (size_t i = 0; i < bodyInstances.size(); ++i) {
        const std::string top = bodyInstances[i].substr(0, bodyInstances[i].find('/'));
        if (top.empty()) continue;
        auto [it, fresh] = own.try_emplace(top, false);
        if (fresh)
            if (const doc::Element* sub = topSubassembly(d, assembly, top)) it->second = hasOwnAssemblyDrawing(d, sub->id());
        if (it->second) out.push_back(int(i));
    }
    return out;
}

std::vector<std::string> weldedHatchKeys(const doc::Document& d, const std::string& assembly, std::vector<std::string> keys,
                                         const std::vector<std::string>& bodyInstances) {
    if (keys.size() != bodyInstances.size()) return keys;
    for (size_t i = 0; i < keys.size(); ++i)
        if (const doc::Element* sub = topSubassembly(d, assembly, bodyInstances[i]); sub && !sub->welds().empty())
            keys[i] = "welded:#" + sub->id();
    return keys;
}

constexpr double HOLE_AXIS_IN_PLANE_TOL = 1e-7;
constexpr double HOLE_FOOTPRINT_TOL = 1e-3;

std::vector<HoleFootprint> holeFootprints(const kernel::Kernel& k, const std::vector<kernel::PlacedShape>& bodies, const Point3& O,
                                          const Vec3& n, const Frame& f) {
    std::vector<HoleFootprint> out;
    for (const auto& b : bodies) {
        const auto& R = b.motion.r;
        auto rot = [&](const Vec3& v) {
            return Vec3(R[0] * v.x() + R[1] * v.y() + R[2] * v.z(), R[3] * v.x() + R[4] * v.y() + R[5] * v.z(),
                        R[6] * v.x() + R[7] * v.y() + R[8] * v.z());
        };
        const BBox3 box = kernel::measure(k).bbox(b.shape);
        if (box.isEmpty()) continue;
        for (int fi = 0; fi < kernel::topology(k).counts(b.shape).faces; ++fi) {
            const kernel::SurfaceInfo si = kernel::geometry(k).faceSurface(b.shape, fi);
            if ((si.kind != kernel::SurfaceInfo::Kind::Cylinder && si.kind != kernel::SurfaceInfo::Kind::Cone) || si.convex) continue;
            const Vec3 a = rot(si.dir).normalized();
            const Point3 A = rot(si.point) + b.motion.t;
            if (std::abs(a.dot(n)) > HOLE_AXIS_IN_PLANE_TOL || std::abs((A - O).dot(n)) > HOLE_AXIS_IN_PLANE_TOL) continue;
            const Point2 a2(a.dot(f.r), a.dot(f.u));
            if (a2.norm() < 0.5) continue;
            HoleFootprint fp;
            fp.a = Point2(A.dot(f.r), A.dot(f.u));
            fp.dir = a2.normalized();
            fp.s0 = 1e300, fp.s1 = -1e300;
            double cone = 0;
            for (int c = 0; c < 8; ++c) {
                const Point3 P = rot(box.corner(BBox3::CornerType(c))) + b.motion.t;
                const double s = (P - A).dot(a);
                fp.s0 = std::min(fp.s0, s), fp.s1 = std::max(fp.s1, s);
                cone = std::max(cone, std::abs(s) * std::tan(si.halfAngle));
            }
            fp.half = si.kind == kernel::SurfaceInfo::Kind::Cylinder ? si.radius : cone;
            out.push_back(fp);
        }
    }
    return out;
}

bool curveInFootprints(const kernel::ViewCurve& c, const std::vector<HoleFootprint>& fps) {
    std::vector<Point2> pts;
    switch (c.kind) {
        case kernel::ViewCurve::Kind::Line: pts = {c.p1, c.p2, (c.p1 + c.p2) / 2}; break;
        case kernel::ViewCurve::Kind::Circle:
        case kernel::ViewCurve::Kind::Arc: {
            const double a0 = c.kind == kernel::ViewCurve::Kind::Circle ? 0.0 : c.start;
            const double a1 = c.kind == kernel::ViewCurve::Kind::Circle ? 2 * PI : c.end;
            for (int i = 0; i <= 8; ++i) {
                const double t = a0 + (a1 - a0) * i / 8;
                pts.push_back(c.center + c.radius * Point2(std::cos(t), std::sin(t)));
            }
            break;
        }
        case kernel::ViewCurve::Kind::Polyline: pts = c.points; break;
    }
    if (pts.empty()) return false;
    for (const auto& fp : fps) {
        const Point2 nu(-fp.dir.y(), fp.dir.x());
        bool in = true;
        for (const auto& p : pts) {
            const double s = (p - fp.a).dot(fp.dir), w = (p - fp.a).dot(nu);
            if (s < fp.s0 - HOLE_FOOTPRINT_TOL || s > fp.s1 + HOLE_FOOTPRINT_TOL || std::abs(w) > fp.half + HOLE_FOOTPRINT_TOL) {
                in = false;
                break;
            }
        }
        if (in) return true;
    }
    return false;
}

constexpr double SYMMETRY_TOL_MM = 0.05;

void appendSymmetryAxes(const std::vector<kernel::SectionRegion>& regions, const ToSheet& toSheet, const std::string& role,
                        std::vector<Primitive>& out) {
    std::vector<std::vector<Point2>> loops;
    Eigen::AlignedBox2d box;
    for (const auto& r : regions)
        for (const auto& l : r.loops) {
            std::vector<Point2> q;
            for (const auto& p : l) {
                q.push_back(toSheet(p));
                box.extend(q.back());
            }
            if (q.size() >= 2) loops.push_back(std::move(q));
        }
    if (loops.empty() || box.isEmpty()) return;
    auto onBoundary = [&](const Point2& p) {
        for (const auto& l : loops)
            for (size_t i = 0; i < l.size(); ++i)
                if (geom2::distToSegment(p, l[i], l[(i + 1) % l.size()]) <= SYMMETRY_TOL_MM) return true;
        return false;
    };
    const Point2 c = box.center();
    for (int axis = 0; axis < 2; ++axis) {
        bool symmetric = true;
        for (const auto& l : loops) {
            for (size_t i = 0; i < l.size() && symmetric; ++i)
                for (const Point2& p : {l[i], Point2((l[i] + l[(i + 1) % l.size()]) / 2)}) {
                    Point2 m = p;
                    m[axis] = 2 * c[axis] - p[axis];
                    if (!onBoundary(m)) {
                        symmetric = false;
                        break;
                    }
                }
            if (!symmetric) break;
        }
        if (!symmetric) continue;
        const int o = 1 - axis;
        Point2 a = c, b = c;
        a[o] = box.min()[o] - CENTERLINE_OVERSHOOT_MM;
        b[o] = box.max()[o] + CENTERLINE_OVERSHOOT_MM;
        const bool there = std::any_of(out.begin(), out.end(), [&](const Primitive& p) {
            return p.role == role && p.kind == PrimitiveKind::Line && std::abs(p.points[0][axis] - c[axis]) <= SYMMETRY_TOL_MM &&
                   std::abs(p.points[1][axis] - c[axis]) <= SYMMETRY_TOL_MM;
        });
        if (!there) out.push_back(makeLine(a, b, LineType::DashDot, Weight::Thin, role));
    }
}

std::optional<std::pair<Point3, double>> ballOf(const kernel::Kernel& k, const kernel::PlacedShape& b) {
    const int faces = kernel::topology(k).counts(b.shape).faces;
    if (faces < 1) return std::nullopt;
    std::optional<std::pair<Point3, double>> out;
    for (int f = 0; f < faces; ++f) {
        const kernel::SurfaceInfo si = kernel::geometry(k).faceSurface(b.shape, f);
        if (si.kind != kernel::SurfaceInfo::Kind::Sphere || !(si.radius > 0)) return std::nullopt;
        if (out && ((si.point - out->first).norm() > THREAD_MATCH_TOL || std::abs(si.radius - out->second) > THREAD_MATCH_TOL)) return std::nullopt;
        out = std::make_pair(si.point, si.radius);
    }
    const Eigen::Matrix3d R = regen::rotationOf(b.motion);
    out->first = Point3(R * out->first + b.motion.t);
    return out;
}

std::vector<int> wholeOnSection(const doc::Document& d, const kernel::Kernel& k, const std::vector<std::string>& keys,
                                const std::vector<kernel::PlacedShape>& bodies, const Point3& O, const Vec3& n) {
    std::vector<int> out;
    if (keys.size() != bodies.size()) return out;
    for (size_t i = 0; i < bodies.size(); ++i) {
        if (!partNoSection(d, keys[i])) {
            if (partBearing(d, keys[i])) continue;
            if (const auto ball = ballOf(k, bodies[i]); ball && std::abs((ball->first - O).dot(n)) <= BALL_CENTER_TOL * ball->second)
                out.push_back(int(i));
            continue;
        }
        const kernel::Shape& sh = bodies[i].shape;
        double best = 0;
        std::optional<kernel::SurfaceInfo> axis;
        for (int f = 0; f < kernel::topology(k).counts(sh).faces; ++f) {
            const kernel::SurfaceInfo si = kernel::geometry(k).faceSurface(sh, f);
            if (si.kind != kernel::SurfaceInfo::Kind::Cylinder) continue;
            const double area = kernel::measure(k).faceArea(sh, f);
            if (area > best) best = area, axis = si;
        }
        const auto& R = bodies[i].motion.r;
        auto rot = [&](const Vec3& v) {
            return Vec3(R[0] * v.x() + R[1] * v.y() + R[2] * v.z(), R[3] * v.x() + R[4] * v.y() + R[5] * v.z(),
                        R[6] * v.x() + R[7] * v.y() + R[8] * v.z());
        };
        if (axis) {
            const Vec3 a = rot(axis->dir).normalized();
            const Point3 A = rot(axis->point) + bodies[i].motion.t;
            if (std::abs(a.dot(n)) <= AXIS_PARALLEL_TOL && std::abs((A - O).dot(n)) <= axis->radius) out.push_back(int(i));
            continue;
        }
        const BBox3 box = kernel::measure(k).bbox(sh);
        if (box.isEmpty()) continue;
        const Vec3 size = box.sizes();
        int longest = 0;
        for (int c = 1; c < 3; ++c)
            if (size[c] > size[longest] + AXIS_PARALLEL_TOL) longest = c;
        const Vec3 a = rot(Vec3::Unit(longest)).normalized();
        const Point3 C = rot(box.center()) + bodies[i].motion.t;
        double reach = 0;
        for (int c = 0; c < 3; ++c) reach += std::abs(rot(Vec3::Unit(c)).dot(n)) * size[c] / 2;
        if (std::abs(a.dot(n)) <= AXIS_PARALLEL_TOL && std::abs((C - O).dot(n)) < reach) out.push_back(int(i));
    }
    return out;
}

WholeOnPrisms wholeOnPrismSection(const doc::Document& d, const kernel::Kernel& k, const std::vector<std::string>& keys,
                                  const std::vector<kernel::PlacedShape>& bodies, const Cut& c, const Point3& C) {
    WholeOnPrisms out;
    if (keys.size() != bodies.size() || c.path.size() < 2) return out;
    auto world = [&](const Point2& q) { return Point3(q.x() * c.parent.r + q.y() * c.parent.u + C.dot(c.parent.n) * c.parent.n); };
    auto inPlane = [&](const Vec3& v) { return Point2(v.dot(c.parent.r), v.dot(c.parent.u)); };
    std::vector<Point2> centre(bodies.size());
    for (size_t i = 0; i < bodies.size(); ++i) {
        BBox3 box;
        regen::extendPlaced(box, kernel::measure(k).bbox(bodies[i].shape), bodies[i].motion);
        centre[i] = box.isEmpty() ? Point2(0, 0) : inPlane(box.center());
    }
    auto bySegment = [&](const Point2& P, const Point2& nu, const std::function<bool(const Point2&)>& along, std::vector<int>& to) {
        const Vec3 N = (nu.x() * c.parent.r + nu.y() * c.parent.u).normalized();
        for (int i : wholeOnSection(d, k, keys, bodies, world(P), N))
            if (along(centre[size_t(i)]) && std::find(to.begin(), to.end(), i) == to.end()) to.push_back(i);
    };
    if (c.broken && c.path.size() == 3) {
        const Point2 P1 = c.path[1];
        bySegment(c.path[0], c.s, [&](const Point2& q) { return (q - P1).dot(c.d) <= 0; }, out.first);
        bySegment(P1, c.s1, [&](const Point2& q) { return (q - P1).dot(c.d1) >= 0; }, out.second);
        std::erase_if(out.second, [&](int i) { return std::find(out.first.begin(), out.first.end(), i) != out.first.end(); });
    } else {
        std::vector<std::pair<double, double>> spans;
        std::vector<Point2> at;
        for (size_t i = 0; i + 1 < c.path.size(); ++i) {
            const Point2 e = c.path[i + 1] - c.path[i];
            if (e.norm() <= 0 || std::abs(e.normalized().dot(c.d)) <= SECTION_STEP_TOL) continue;
            const double a = c.path[i].dot(c.d), b = c.path[i + 1].dot(c.d);
            spans.emplace_back(std::min(a, b), std::max(a, b));
            at.push_back(c.path[i]);
        }
        for (size_t j = 0; j < spans.size(); ++j) {
            const double lo = j == 0 ? -1e300 : spans[j].first, hi = j + 1 == spans.size() ? 1e300 : spans[j].second;
            bySegment(at[j], c.s, [&](const Point2& q) { return q.dot(c.d) >= lo && q.dot(c.d) <= hi; }, out.first);
        }
    }
    std::sort(out.first.begin(), out.first.end());
    std::sort(out.second.begin(), out.second.end());
    return out;
}

bool partBearing(const doc::Document& d, const std::string& key) {
    const size_t hash = key.rfind('#');
    if (hash == std::string::npos) return false;
    const std::string file = key.substr(0, hash);
    if (!doc::isLibraryRef(file)) return false;
    const doc::LibraryPart* lp = d.libraryPart(doc::libraryRefId(file));
    if (!lp) return false;
    const size_t dot = lp->package.rfind('.');
    return dot != std::string::npos && lp->package.substr(dot + 1) == "bearing";
}

namespace {

struct BearingCache {
    std::mutex mu;
    std::map<const void*, std::pair<kernel::Shape, kernel::Shape>> entries;
};
BearingCache& bearingCache() {
    static BearingCache c;
    return c;
}
constexpr size_t BEARING_RING_CACHE = 64;

std::optional<kernel::Shape> bearingRing(const kernel::Kernel& k, const kernel::Shape& sh, const kernel::SurfaceInfo& axis) {
    const Vec3 a = axis.dir.normalized();
    double r0 = axis.radius, r1 = axis.radius;
    for (int f = 0; f < kernel::topology(k).counts(sh).faces; ++f) {
        const kernel::SurfaceInfo si = kernel::geometry(k).faceSurface(sh, f);
        if (si.kind != kernel::SurfaceInfo::Kind::Cylinder || 1 - std::abs(si.dir.normalized().dot(a)) > AXIS_PARALLEL_TOL) continue;
        if ((si.point - axis.point).cross(a).norm() > AXIS_PARALLEL_TOL) continue;
        r0 = std::min(r0, si.radius);
        r1 = std::max(r1, si.radius);
    }
    double t0 = 1e300, t1 = -1e300;
    for (int v = 0; v < kernel::topology(k).counts(sh).vertices; ++v) {
        const double t = (kernel::measure(k).vertexPoint(sh, v) - axis.point).dot(a);
        t0 = std::min(t0, t), t1 = std::max(t1, t);
    }
    if (!(r1 - r0 > AXIS_PARALLEL_TOL) || !(t1 - t0 > AXIS_PARALLEL_TOL)) return std::nullopt;
    kernel::Profile p;
    p.plane.origin = axis.point + t0 * a;
    p.plane.normal = a;
    p.plane.x = (std::abs(a.x()) < 0.9 ? Vec3::UnitX() : Vec3::UnitY()).cross(a).normalized();
    p.plane.y = a.cross(p.plane.x);
    auto circle = [&](double r) {
        kernel::Segment3 c;
        c.id = r == r1 ? "c1" : "c2";
        c.kind = kernel::Segment3::Kind::Circle;
        c.center = p.plane.origin;
        c.radius = r;
        kernel::Loop3 l;
        l.segments.push_back(c);
        return l;
    };
    p.outer = circle(r1);
    if (r0 > AXIS_PARALLEL_TOL) p.holes.push_back(circle(r0));
    kernel::Extent e;
    e.depth = t1 - t0;
    auto r = kernel::build(k).extrude(p, e, false);
    if (!r) return std::nullopt;
    return r->shape;
}

}

std::vector<SimplifiedBearing> simplifiedBearings(const doc::Document& d, const kernel::Kernel& k, const std::vector<std::string>& keys,
                                                  const std::vector<kernel::PlacedShape>& bodies, const Point3& O, const Vec3& n) {
    std::vector<SimplifiedBearing> out;
    if (keys.size() != bodies.size()) return out;
    for (size_t i = 0; i < bodies.size(); ++i) {
        if (!partBearing(d, keys[i])) continue;
        const kernel::Shape& sh = bodies[i].shape;
        double best = 0;
        std::optional<kernel::SurfaceInfo> axis;
        for (int f = 0; f < kernel::topology(k).counts(sh).faces; ++f) {
            const kernel::SurfaceInfo si = kernel::geometry(k).faceSurface(sh, f);
            if (si.kind != kernel::SurfaceInfo::Kind::Cylinder) continue;
            const double area = kernel::measure(k).faceArea(sh, f);
            if (area > best) best = area, axis = si;
        }
        if (!axis) continue;
        const Vec3 a = (regen::rotationOf(bodies[i].motion) * axis->dir).normalized();
        const Point3 A = regen::applyMotion(bodies[i].motion, axis->point);
        if (std::abs(a.dot(n)) > AXIS_PARALLEL_TOL || std::abs((A - O).dot(n)) > axis->radius) continue;
        BearingCache& c = bearingCache();
        {
            std::lock_guard<std::mutex> lock(c.mu);
            if (auto it = c.entries.find(sh.data()); it != c.entries.end()) {
                out.push_back({int(i), it->second.second});
                continue;
            }
        }
        auto ring = bearingRing(k, sh, *axis);
        if (!ring) continue;
        std::lock_guard<std::mutex> lock(c.mu);
        if (c.entries.size() >= BEARING_RING_CACHE) c.entries.clear();
        c.entries[sh.data()] = {sh, *ring};
        out.push_back({int(i), *ring});
    }
    return out;
}

void appendBearingCrosses(const std::vector<kernel::SectionRegion>& regions, const std::vector<int>& items, const ToSheet& toSheet,
                          const std::string& role, std::vector<Primitive>& out) {
    for (const auto& r : regions) {
        if (std::find(items.begin(), items.end(), r.item) == items.end()) continue;
        for (const auto& l : r.loops) {
            Eigen::AlignedBox2d box;
            for (const auto& p : l) box.extend(p);
            if (box.isEmpty()) continue;
            const Point2 lo = box.min(), hi = box.max();
            out.push_back(makeLine(toSheet(lo), toSheet(hi), LineType::Solid, Weight::Thin, role));
            out.push_back(makeLine(toSheet(Point2(lo.x(), hi.y())), toSheet(Point2(hi.x(), lo.y())), LineType::Solid, Weight::Thin, role));
        }
    }
}

void dropThreadChamferCircles(const std::vector<regen::ThreadEntry>& threads, const Frame& f, std::vector<kernel::ViewCurve>& curves) {
    for (const auto& th : threads) {
        if (!(th.length > 0) || !(th.d > 0) || th.taper != 0) continue;
        const Vec3 a = th.dir.normalized();
        if (1 - std::abs(a.dot(f.n)) > AXIS_PARALLEL_TOL) continue;
        const Point2 c = project(f, th.origin);
        const double h = THREAD_MINOR_FACTOR * th.pitch / 2;
        const double band = THREAD_CHAMFER_BAND * h;
        std::erase_if(curves, [&](const kernel::ViewCurve& vc) {
            if (vc.kind != kernel::ViewCurve::Kind::Circle || (vc.center - c).norm() > THREAD_MATCH_TOL) return false;
            const double dr = th.internal ? vc.radius - th.radius : th.radius - vc.radius;
            return dr > THREAD_MATCH_TOL && dr <= band + THREAD_MATCH_TOL;
        });
    }
}

std::vector<regen::ThreadEntry> viewThreads(const regen::PartState& st) {
    if (!st.threads.empty() || st.assemblyParts.empty()) return st.threads;
    std::vector<regen::ThreadEntry> out;
    for (const auto& p : st.assemblyParts) {
        if (!p.local) continue;
        for (const auto& t : p.local->threads) {
            regen::ThreadEntry w = t;
            w.feature = p.path + "/" + t.feature;
            w.origin = p.world.apply(t.origin);
            w.dir = p.world.applyDir(t.dir);
            out.push_back(std::move(w));
        }
    }
    return out;
}

std::vector<std::pair<double, double>> uncoveredThreadSpans(const regen::ThreadEntry& th, const std::vector<regen::ThreadEntry>& threads,
                                                            double t0, double t1) {
    std::vector<std::pair<double, double>> spans{{t0, t1}};
    if (!th.internal) return spans;
    const Vec3 a = th.dir.normalized();
    for (const auto& o : threads) {
        if (o.internal || !(o.length > 0) || o.taper != 0 || th.taper != 0) continue;
        const Vec3 b = o.dir.normalized();
        if (1 - std::abs(a.dot(b)) > AXIS_PARALLEL_TOL || (o.origin - th.origin).cross(a).norm() > THREAD_MATCH_TOL) continue;
        if (std::abs(o.d - th.d) > THREAD_MATCH_TOL) continue;
        double s0 = (o.origin - th.origin).dot(a), s1 = (o.origin + o.length * b - th.origin).dot(a);
        if (s0 > s1) std::swap(s0, s1);
        std::vector<std::pair<double, double>> next;
        for (const auto& [u0, u1] : spans) {
            if (s1 <= u0 || s0 >= u1) {
                next.emplace_back(u0, u1);
                continue;
            }
            if (s0 > u0 + THREAD_MATCH_TOL) next.emplace_back(u0, s0);
            if (s1 < u1 - THREAD_MATCH_TOL) next.emplace_back(s1, u1);
        }
        spans = std::move(next);
    }
    return spans;
}

bool nominalInternalThread(const regen::ThreadEntry& th) {
    return th.internal && th.taper == 0 && th.d > 0 && 2 * th.radius >= th.d - 0.25 * th.pitch - 1e-9;
}

double threadMinorRadius(const regen::ThreadEntry& th) { return (th.d - THREAD_MINOR_FACTOR * th.pitch) / 2; }

namespace {
struct AxisOnView {
    Point2 p0, ad, perp;
};
AxisOnView axisOnView(const regen::ThreadEntry& th, const Frame& f) {
    const Vec3 a = th.dir.normalized();
    const Point2 p0 = project(f, th.origin), p1 = project(f, th.origin + th.length * a);
    const Point2 ad = (p1 - p0).normalized();
    return {p0, ad, Point2(-ad.y(), ad.x())};
}
}

void dropNominalThreadOutline(const std::vector<regen::ThreadEntry>& threads, const Frame& f, std::vector<kernel::ViewCurve>& curves) {
    for (const auto& th : threads) {
        if (!(th.length > 0) || !nominalInternalThread(th)) continue;
        const Vec3 a = th.dir.normalized();
        const double an = std::abs(a.dot(f.n));
        if (an <= AXIS_PARALLEL_TOL) {
            const AxisOnView ax = axisOnView(th, f);
            const double L = th.length;
            auto onBand = [&](const Point2& q) {
                const Point2 v = q - ax.p0;
                const double t = v.dot(ax.ad), off = std::abs(v.dot(ax.perp));
                return std::abs(off - th.radius) <= THREAD_MATCH_TOL && t >= -THREAD_MATCH_TOL && t <= L + THREAD_MATCH_TOL;
            };
            std::erase_if(curves, [&](const kernel::ViewCurve& vc) { return vc.kind == kernel::ViewCurve::Kind::Line && onBand(vc.p1) && onBand(vc.p2); });
        } else if (1 - an <= AXIS_PARALLEL_TOL) {
            const Point2 c = project(f, th.origin);
            std::erase_if(curves, [&](const kernel::ViewCurve& vc) {
                return (vc.kind == kernel::ViewCurve::Kind::Circle || vc.kind == kernel::ViewCurve::Kind::Arc) && (vc.center - c).norm() <= THREAD_MATCH_TOL &&
                       std::abs(vc.radius - th.radius) <= THREAD_MATCH_TOL;
            });
        }
    }
}

void addNominalThreadBands(const std::vector<regen::ThreadEntry>& threads, const Frame& f, const std::optional<Cut>& cut,
                           std::vector<kernel::SectionRegion>& regions) {
    if (!cut || regions.empty()) return;
    auto regionAt = [&](const Point2& q) -> int {
        for (size_t i = 0; i < regions.size(); ++i) {
            bool in = false;
            for (const auto& l : regions[i].loops)
                for (size_t j = 0, k = l.size() - 1; j < l.size(); k = j++)
                    if ((l[j].y() > q.y()) != (l[k].y() > q.y()) &&
                        q.x() < (l[k].x() - l[j].x()) * (q.y() - l[j].y()) / (l[k].y() - l[j].y()) + l[j].x())
                        in = !in;
            if (in) return regions[i].item;
        }
        return -1;
    };
    for (const auto& th : threads) {
        if (!(th.length > 0) || !nominalInternalThread(th)) continue;
        const Vec3 a = th.dir.normalized();
        const double r1 = threadMinorRadius(th), rho = th.radius, eps = 0.25 * (rho - r1) + 1e-3;
        if (!(rho > r1)) continue;
        const double g0 = (th.origin - cut->origin).dot(cut->normal), ga = a.dot(cut->normal);
        if (std::abs(ga) <= AXIS_PARALLEL_TOL) {
            if (!(std::abs(g0) < rho) || std::abs(a.dot(f.n)) > AXIS_PARALLEL_TOL) continue;
            const AxisOnView ax = axisOnView(th, f);
            const double L = th.length;
            for (double sg : {1.0, -1.0}) {
                const int item = regionAt(ax.p0 + (L / 2) * ax.ad + sg * (rho + eps) * ax.perp);
                if (item < 0) continue;
                kernel::SectionRegion r;
                r.item = item;
                const Point2 q0 = ax.p0 + sg * r1 * ax.perp, q1 = ax.p0 + sg * rho * ax.perp;
                std::vector<Point2> loop = {q0, q0 + L * ax.ad, q1 + L * ax.ad, q1};
                if (sg < 0) std::reverse(loop.begin(), loop.end());
                double area = 0;
                for (size_t j = 0; j < loop.size(); ++j) area += loop[j].x() * loop[(j + 1) % 4].y() - loop[(j + 1) % 4].x() * loop[j].y();
                if (area < 0) std::reverse(loop.begin(), loop.end());
                r.loops.push_back(std::move(loop));
                regions.push_back(std::move(r));
            }
        } else if (1 - std::abs(a.dot(f.n)) <= AXIS_PARALLEL_TOL) {
            const double tz = -g0 / ga;
            if (!(tz > 0 && tz < th.length)) continue;
            const Point2 c = project(f, th.origin);
            const int item = regionAt(c + Point2(rho + eps, 0));
            if (item < 0) continue;
            kernel::SectionRegion r;
            r.item = item;
            constexpr int N = 72;
            std::vector<Point2> outer, inner;
            for (int i = 0; i < N; ++i) {
                const double t = 2 * PI * i / N;
                outer.push_back(c + rho * Point2(std::cos(t), std::sin(t)));
                inner.push_back(c + r1 * Point2(std::cos(-t), std::sin(-t)));
            }
            r.loops = {std::move(outer), std::move(inner)};
            regions.push_back(std::move(r));
        }
    }
}

double threadThinRadius(const regen::ThreadEntry& th, double scale, double t) {
    if (nominalInternalThread(th)) return th.radius;
    const double d1 = th.d - THREAD_MINOR_FACTOR * th.pitch;
    const double gapSheet = std::max(THREAD_THIN_MIN_GAP_MM, std::min(scale * (th.d - d1) / 2, scale * th.pitch));
    const double gap = scale > 0 ? gapSheet / scale : (th.d - d1) / 2;
    if (th.taper == 0) return th.internal ? d1 / 2 + gap : std::max(0.0, th.d / 2 - gap);
    const double r = th.radius + th.taper * t / 2;
    return th.internal ? r + gap : std::max(0.0, r - gap);
}

void appendOmittedAxes(const std::vector<regen::OmittedAxis>& axes, const Frame& f, const ToSheet& toSheet, double scale, const std::string& role,
                       std::vector<Primitive>& out) {
    for (const auto& a : axes) {
        const double an = std::abs(a.dir.dot(f.n));
        if (an <= AXIS_PARALLEL_TOL) {
            const Point2 p0 = project(f, a.origin + a.t0 * a.dir), p1 = project(f, a.origin + a.t1 * a.dir);
            if ((p1 - p0).norm() <= THREAD_MATCH_TOL) continue;
            const Point2 u = (p1 - p0).normalized();
            const double over = CENTERLINE_OVERSHOOT_MM / scale;
            out.push_back(makeLine(toSheet(p0 - over * u), toSheet(p1 + over * u), LineType::DashDot, Weight::Thin, role));
        } else if (1 - an <= AXIS_PARALLEL_TOL) {
            const Point2 c = project(f, a.origin);
            const double L = a.radius + CENTERLINE_OVERSHOOT_MM / scale;
            for (const Point2& e : {Point2(1, 0), Point2(0, 1)})
                out.push_back(makeLine(toSheet(c - L * e), toSheet(c + L * e), LineType::DashDot, Weight::Thin, role));
        }
    }
}

void appendThreads(const std::vector<regen::ThreadEntry>& threads, const Frame& f, const ToSheet& toSheet, double scale,
                   const std::optional<Cut>& cut, bool hiddenLines, const std::vector<kernel::ViewCurve>* visible, const std::string& role,
                   std::vector<Primitive>& out) {
    for (const auto& th : threads) {
        if (!(th.length > 0) || !(th.d > 0)) continue;
        const Vec3 a = th.dir.normalized();
        const Point3& A = th.origin;
        auto thinAt = [&](double t) { return threadThinRadius(th, scale, t); };
        const double thin = thinAt(0);
        double t0 = 0, t1 = th.length;
        bool cutAlong = false;
        if (cut) {
            const double g0 = (A - cut->origin).dot(cut->normal), ga = a.dot(cut->normal);
            if (std::abs(ga) <= AXIS_PARALLEL_TOL) {
                if (g0 > th.d / 2) continue;
                cutAlong = std::abs(g0) < th.radius;
            } else {
                const double tz = -g0 / ga;
                if (ga > 0) t1 = std::min(t1, tz);
                else t0 = std::max(t0, tz);
                if (!(t1 > t0)) continue;
            }
        }
        const double an = std::abs(a.dot(f.n));
        if (an <= AXIS_PARALLEL_TOL) {
            const bool vis = !th.internal || cutAlong;
            if (!vis && !hiddenLines) continue;
            const LineType lt = vis ? LineType::Solid : LineType::Dashed;
            const Point2 ad = (project(f, A + th.length * a) - project(f, A)).normalized();
            const Point2 perp(-ad.y(), ad.x());
            const auto spans = uncoveredThreadSpans(th, threads, t0, t1);
            for (const auto& [s0, s1] : spans) {
                const Point2 p0 = project(f, A + s0 * a), p1 = project(f, A + s1 * a);
                for (double sgn : {1.0, -1.0})
                    out.push_back(makeLine(toSheet(p0 + sgn * thinAt(s0) * perp), toSheet(p1 + sgn * thinAt(s1) * perp), lt, Weight::Thin, role));
                if (nominalInternalThread(th)) {
                    const double r1 = threadMinorRadius(th);
                    for (double sgn : {1.0, -1.0})
                        out.push_back(makeLine(toSheet(p0 + sgn * r1 * perp), toSheet(p1 + sgn * r1 * perp), lt, vis ? Weight::Thick : Weight::Thin, role));
                }
            }
            if (th.taper != 0) {
                for (double db : {th.d, th.d - THREAD_MINOR_FACTOR * th.pitch}) {
                    const double tb = (db - 2 * th.radius) / th.taper;
                    if (!(tb >= t0 - THREAD_MATCH_TOL && tb <= t1 + THREAD_MATCH_TOL)) continue;
                    const Point2 e = project(f, A + tb * a);
                    const double half = db / 2 + THREAD_BASIC_PLANE_OVERRUN_MM / scale;
                    out.push_back(makeLine(toSheet(e + half * perp), toSheet(e - half * perp), lt, Weight::Thin, role));
                    break;
                }
            }
            if (t1 == th.length && !spans.empty() && spans.back().second >= th.length - THREAD_MATCH_TOL) {
                const Point2 e = project(f, A + th.length * a);
                const double half = th.taper == 0 ? th.d / 2 : th.internal ? thinAt(th.length) : th.radius + th.taper * th.length / 2;
                out.push_back(makeLine(toSheet(e + half * perp), toSheet(e - half * perp), lt, vis ? Weight::Thick : Weight::Thin, role));
            }
        } else if (1 - an <= AXIS_PARALLEL_TOL) {
            const Point2 c = project(f, A);
            bool vis = false;
            double endT = 0;
            if (cut && cut->sectionOnly) {
                vis = true;
                const double g0 = (A - cut->origin).dot(cut->normal), gL = (A + th.length * a - cut->origin).dot(cut->normal);
                if ((g0 > 0) == (gL > 0) && std::abs(g0) > ON_PLANE && std::abs(gL) > ON_PLANE) continue;
            } else if (visible) {
                for (const auto& vc : *visible)
                    if ((vc.kind == kernel::ViewCurve::Kind::Circle || vc.kind == kernel::ViewCurve::Kind::Arc) &&
                        (vc.center - c).norm() <= THREAD_MATCH_TOL) {
                        if (std::abs(vc.radius - th.radius) <= THREAD_MATCH_TOL) vis = true;
                        else if (th.taper != 0 && std::abs(vc.radius - (th.radius + th.taper * th.length / 2)) <= THREAD_MATCH_TOL)
                            vis = true, endT = th.length;
                    }
            }
            if (!vis && !hiddenLines) continue;
            Primitive p;
            p.kind = PrimitiveKind::Arc;
            p.center = toSheet(c);
            p.radius = scale * thinAt(endT);
            p.start = THREAD_ARC_START;
            p.end = THREAD_ARC_START + 1.5 * PI;
            p.lineType = vis ? LineType::Solid : LineType::Dashed;
            p.weight = Weight::Thin;
            p.role = role;
            out.push_back(std::move(p));
            if (nominalInternalThread(th)) {
                Primitive m;
                m.kind = PrimitiveKind::Circle;
                m.center = toSheet(c);
                m.radius = scale * threadMinorRadius(th);
                m.lineType = vis ? LineType::Solid : LineType::Dashed;
                m.weight = vis ? Weight::Thick : Weight::Thin;
                m.role = role;
                out.push_back(std::move(m));
            }
        }
    }
}

double threadRunoutOf(const doc::Document& d, const std::string& element, const std::string& feature, double length) {
    const int ei = d.elementIndex(element);
    if (ei < 0) return 0;
    const auto f = d.elements()[size_t(ei)].find(feature);
    const doc::PatternData* pd = f ? f->pattern() : nullptr;
    if (!pd || !pd->def().is_object() || !pd->def().contains("runout") || !pd->def()["runout"].is_string()) return 0;
    auto q = expr::evaluateField(pd->def()["runout"].get<std::string>(), expr::Expected(expr::LENGTH), regen::documentVariables(d).env(),
                                 regen::documentUnits(d));
    if (!q || !(q->value > 0) || q->value > length + THREAD_MATCH_TOL) return 0;
    return std::min(q->value, length);
}

std::vector<double> viewThreadRunouts(const doc::Document& d, const doc::DrawingView& base, const regen::PartState& st,
                                      const ModelProvider& models, const std::vector<regen::ThreadEntry>& threads) {
    std::vector<double> out(threads.size(), 0.0);
    const doc::Document* D = viewModelDocument(d, base, &models);
    if (!D) return out;
    if (!st.threads.empty() || st.assemblyParts.empty()) {
        for (size_t i = 0; i < threads.size(); ++i) out[i] = threadRunoutOf(*D, base.refElement(), threads[i].feature, threads[i].length);
        return out;
    }
    size_t i = 0;
    for (const auto& p : st.assemblyParts) {
        if (!p.local) continue;
        const doc::Document* P = p.file.empty() ? D : models.linkedDocument(p.file);
        for (const auto& t : p.local->threads) {
            if (i >= threads.size()) return out;
            if (P) out[i] = threadRunoutOf(*P, p.element, t.feature, t.length);
            ++i;
        }
    }
    return out;
}

namespace {
bool fromSide(const regen::ThreadEntry& th, const Frame& f) { return std::abs(th.dir.normalized().dot(f.n)) <= AXIS_PARALLEL_TOL; }
}

std::vector<double> drawnRunouts(const doc::Element& drawing, const std::vector<double>& runouts) {
    return drawing.threadToStop() ? std::vector<double>(runouts.size(), 0.0) : runouts;
}

std::vector<regen::ThreadEntry> fullProfileThreads(const std::vector<regen::ThreadEntry>& threads, const std::vector<double>& runouts,
                                                   const Frame& f) {
    std::vector<regen::ThreadEntry> out = threads;
    for (size_t i = 0; i < out.size() && i < runouts.size(); ++i)
        if (runouts[i] > 0 && fromSide(out[i], f)) out[i].length = std::max(0.0, out[i].length - runouts[i]);
    return out;
}

void appendThreadRunouts(const std::vector<regen::ThreadEntry>& threads, const std::vector<double>& runouts, const Frame& f,
                         const ToSheet& toSheet, double scale, const std::optional<Cut>& cut, bool hiddenLines, const std::string& role,
                         std::vector<Primitive>& out) {
    for (size_t i = 0; i < threads.size() && i < runouts.size(); ++i) {
        const auto& th = threads[i];
        const double r = runouts[i], L = th.length;
        if (!(r > 0) || !(L > 0) || !(th.d > 0) || !fromSide(th, f)) continue;
        const Vec3 a = th.dir.normalized();
        const Point3& A = th.origin;
        double t0 = 0, t1 = L;
        bool cutAlong = false;
        if (cut) {
            const double g0 = (A - cut->origin).dot(cut->normal), ga = a.dot(cut->normal);
            if (std::abs(ga) <= AXIS_PARALLEL_TOL) {
                if (g0 > th.d / 2) continue;
                cutAlong = std::abs(g0) < th.radius;
            } else {
                const double tz = -g0 / ga;
                if (ga > 0) t1 = std::min(t1, tz);
                else t0 = std::max(t0, tz);
                if (!(t1 > t0)) continue;
            }
        }
        const bool vis = !th.internal || cutAlong;
        if (!vis && !hiddenLines) continue;
        const LineType lt = vis ? LineType::Solid : LineType::Dashed;
        const double s0 = L - r;
        auto mainAt = [&](double t) { return nominalInternalThread(th) ? threadMinorRadius(th) : th.radius + th.taper * t / 2; };
        const double rho0 = threadThinRadius(th, scale, s0), rho1 = mainAt(L);
        auto radiusAt = [&](double t) { return rho0 + (rho1 - rho0) * (t - s0) / r; };
        const Point2 ad = (project(f, A + L * a) - project(f, A)).normalized();
        const Point2 perp(-ad.y(), ad.x());
        for (const auto& [u0, u1] : uncoveredThreadSpans(th, threads, std::max(t0, s0), std::min(t1, L))) {
            if (!(u1 > u0)) continue;
            const Point2 p0 = project(f, A + u0 * a), p1 = project(f, A + u1 * a);
            for (double sgn : {1.0, -1.0})
                out.push_back(makeLine(toSheet(p0 + sgn * radiusAt(u0) * perp), toSheet(p1 + sgn * radiusAt(u1) * perp), lt, Weight::Thin, role));
            if (nominalInternalThread(th)) {
                const double r1 = threadMinorRadius(th);
                for (double sgn : {1.0, -1.0})
                    out.push_back(makeLine(toSheet(p0 + sgn * r1 * perp), toSheet(p1 + sgn * r1 * perp), lt, vis ? Weight::Thick : Weight::Thin, role));
            }
        }
    }
}

std::vector<Point2> flatMarkCorners(const std::vector<Point2>& points) {
    std::vector<Point2> p = points;
    std::sort(p.begin(), p.end(), [](const Point2& a, const Point2& b) { return a.x() < b.x() || (a.x() == b.x() && a.y() < b.y()); });
    p.erase(std::unique(p.begin(), p.end(), [](const Point2& a, const Point2& b) { return (a - b).norm() < 1e-9; }), p.end());
    if (p.size() < 3) return {};
    auto cross = [](const Point2& o, const Point2& a, const Point2& b) { return (a - o).x() * (b - o).y() - (a - o).y() * (b - o).x(); };
    std::vector<Point2> h(2 * p.size());
    size_t k = 0;
    for (size_t i = 0; i < p.size(); ++i) {
        while (k >= 2 && cross(h[k - 2], h[k - 1], p[i]) <= 1e-12) --k;
        h[k++] = p[i];
    }
    for (size_t i = p.size() - 1, t = k + 1; i-- > 0;) {
        while (k >= t && cross(h[k - 2], h[k - 1], p[i]) <= 1e-12) --k;
        h[k++] = p[i];
    }
    h.resize(k - 1);
    if (h.size() < 3) return {};
    if (h.size() == 4) return h;
    double bestArea = std::numeric_limits<double>::infinity();
    std::array<Point2, 4> rect{};
    for (size_t i = 0; i < h.size(); ++i) {
        const Point2 e = h[(i + 1) % h.size()] - h[i];
        if (e.norm() < 1e-12) continue;
        const Point2 d = e.normalized(), n(-d.y(), d.x());
        double a0 = std::numeric_limits<double>::infinity(), a1 = -a0, b0 = a0, b1 = -a0;
        for (const auto& q : h) {
            a0 = std::min(a0, q.dot(d)), a1 = std::max(a1, q.dot(d));
            b0 = std::min(b0, q.dot(n)), b1 = std::max(b1, q.dot(n));
        }
        if ((a1 - a0) * (b1 - b0) < bestArea - 1e-12) {
            bestArea = (a1 - a0) * (b1 - b0);
            rect = {Point2(a0 * d + b0 * n), Point2(a1 * d + b0 * n), Point2(a1 * d + b1 * n), Point2(a0 * d + b1 * n)};
        }
    }
    std::vector<Point2> out;
    std::vector<size_t> used;
    for (const auto& c : rect) {
        size_t best = 0;
        for (size_t i = 1; i < h.size(); ++i)
            if ((h[i] - c).norm() < (h[best] - c).norm()) best = i;
        if (std::find(used.begin(), used.end(), best) != used.end()) return {};
        used.push_back(best);
        out.push_back(h[best]);
    }
    return out;
}

}

namespace construe::drawing {

bool contract::libraryCopyNoSection(const doc::LibraryPart& lp, const std::string& element) {
    if (lp.noSection) return *lp.noSection;
    if (lp.document)
        if (const int ei = lp.document->elementIndex(element); ei >= 0 && lp.document->elements()[size_t(ei)].noSection()) return true;
    return detail::libraryPartNoSection(lp);
}

}
