// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_views/view_refs.h"
#include "drawing_views/view_parts.h"

#include "base_geom/geom2.h"
#include "kernel/algorithms.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_topology.h"
#include "kernel/surface_axis.h"
#include "regen/names.h"
#include "regen/part_queries.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <optional>
#include <utility>

namespace construe::drawing {

namespace detail {

std::optional<AnnotationFace> resolveAnnotationFace(const kernel::Kernel& k, const regen::PartState& s, const std::string& faceName) {
    const auto rr = naming::resolve(faceName, naming::EntityKind::Face, s.names);
    if (naming::refFate(rr, true) != naming::RefFate::Resolved) return std::nullopt;
    AnnotationFace af;
    af.entry = rr.entities.front().index;
    const auto& fe = s.names.faces.at(size_t(af.entry));
    const kernel::Shape& shape = s.bodies.at(size_t(fe.body)).shape;
    af.anchor = kernel::geometry(k).closestPointOnFace(shape, fe.face, kernel::measure(k).faceCentroid(shape, fe.face));
    af.normal = kernel::geometry(k).faceNormalAt(shape, fe.face, af.anchor);
    af.surface = kernel::geometry(k).faceSurface(shape, fe.face);
    return af;
}

}

namespace dimdetail {

Error badRefs(const char* detail) { return Error("DRAWING_DIM_BAD_REFS").with("detail", std::string(detail)); }

}

namespace dimdetail {

RefGeom curveEdge(RefGeom g, const naming::EdgeEntry& e) {
    g.kind = RefGeom::Kind::Curve;
    g.set.edge = e.logical;
    g.body = e.body;
    g.depth = g.depthMin = -1e300;
    return g;
}

Result<RefGeom> edgeGeom(const Ctx& c, int index) {
    const auto& e = c.st.names.edges.at(size_t(index));
    const kernel::Shape& shape = c.st.bodies.at(size_t(e.body)).shape;
    const kernel::CurveInfo ci = kernel::geometry(c.k).edgeCurve(shape, e.logical);
    RefGeom g;
    g.edgeEntry = index;
    if (ci.kind == kernel::CurveInfo::Kind::Line) {
        g.kind = RefGeom::Kind::Segment;
        g.a = c.vp.toView(ci.p1);
        g.b = c.vp.toView(ci.p2);
        if ((g.b - g.a).norm() <= DIM_EPS) return badRefs("edgeOnView");
        g.p1 = ci.p1;
        g.p2 = ci.p2;
        g.dir3 = (ci.p2 - ci.p1).normalized();
        g.depth = std::max(ci.p1.dot(c.vp.n), ci.p2.dot(c.vp.n));
        g.depthMin = std::min(ci.p1.dot(c.vp.n), ci.p2.dot(c.vp.n));
        return g;
    }
    if (ci.kind == kernel::CurveInfo::Kind::Circle && ci.closed && std::abs(ci.axis.normalized().dot(c.vp.n)) <= DIM_PARALLEL_TOL) {
        const Vec3 w = c.vp.n.cross(ci.axis.normalized()).normalized();
        const Point3 p1 = ci.center - ci.radius * w, p2 = ci.center + ci.radius * w;
        g.kind = RefGeom::Kind::Segment;
        g.a = c.vp.toView(p1);
        g.b = c.vp.toView(p2);
        if ((g.b - g.a).norm() <= DIM_EPS) return badRefs("edgeOnView");
        g.p1 = p1;
        g.p2 = p2;
        g.dir3 = w;
        g.depth = g.depthMin = ci.center.dot(c.vp.n);
        g.edgeOn = true;
        g.edgeOnRadius = ci.radius;
        return g;
    }
    if (ci.kind == kernel::CurveInfo::Kind::Circle && 1 - std::abs(ci.axis.dot(c.vp.n)) <= DIM_PARALLEL_TOL) {
        g.center = c.vp.toView(ci.center);
        g.radius = ci.radius;
        g.depth = g.depthMin = ci.center.dot(c.vp.n);
        if (ci.closed) {
            g.kind = RefGeom::Kind::Circle;
            return g;
        }
        const auto ct = kernel::canonicalTopology(c.k, shape);
        const auto& ends = ct.logicalEdges.at(size_t(e.logical)).ends;
        if (ends.size() != 2) return curveEdge(g, e);
        const double a0 = angleOf(c.vp.toView(kernel::measure(c.k).vertexPoint(shape, ends[0])) - g.center);
        const double a1 = angleOf(c.vp.toView(kernel::measure(c.k).vertexPoint(shape, ends[1])) - g.center);
        const double am = angleOf(c.vp.toView(e.key) - g.center);
        g.kind = RefGeom::Kind::Arc;
        if (arcContains(a0, a1, am)) g.start = a0, g.end = a1;
        else g.start = a1, g.end = a0;
        return g;
    }
    return curveEdge(g, e);
}

Result<RefGeom> faceLineGeom(const Ctx& c, int fi, bool cut, int side) {
    const auto& fe = c.st.names.faces.at(size_t(fi));
    const kernel::Shape& shape = c.st.bodies.at(size_t(fe.body)).shape;
    const kernel::SurfaceInfo si = kernel::geometry(c.k).faceSurface(shape, fe.face);
    const char* err = cut ? "cut" : "silhouette";
    if (cut && !c.vp.cutOrigin) return badRefs("cut");
    const Vec3 n = c.vp.n;
    const Point3 O = cut ? *c.vp.cutOrigin : Point3::Zero();
    const double cutDepth = O.dot(n);
    auto onFace = [&](const Point3& X) { return kernel::geometry(c.k).distanceToFace(shape, fe.face, X) <= DIM_FACE_TOL; };
    auto extent = [&](const Point3& A, const Vec3& a) -> std::optional<std::pair<double, double>> {
        double t0 = 1e300, t1 = -1e300;
        for (int e : kernel::topology(c.k).faceEdges(shape, fe.face)) {
            const auto [v0, v1] = kernel::topology(c.k).edgeVertices(shape, e);
            for (int v : {v0, v1}) {
                if (v < 0) continue;
                const double t = (kernel::measure(c.k).vertexPoint(shape, v) - A).dot(a);
                t0 = std::min(t0, t);
                t1 = std::max(t1, t);
            }
        }
        if (t1 - t0 < DIM_EPS) return std::nullopt;
        return std::pair{t0, t1};
    };
    RefGeom g;
    g.faceEntry = fi;
    g.side = side;
    auto segment = [&](const Point3& P1, const Point3& P2, double depth) -> Result<RefGeom> {
        g.kind = RefGeom::Kind::Segment;
        g.a = c.vp.toView(P1);
        g.b = c.vp.toView(P2);
        if ((g.b - g.a).norm() <= DIM_EPS) return badRefs("edgeOnView");
        g.p1 = P1;
        g.p2 = P2;
        g.dir3 = (P2 - P1).normalized();
        g.depth = g.depthMin = depth;
        return g;
    };
    auto outline = [&](const Point3& C, double r, double depth) -> Result<RefGeom> {
        if (side != 0) return badRefs(err);
        for (const Vec3& v : {c.vp.r, Vec3(-c.vp.r), c.vp.u, Vec3(-c.vp.u)})
            if (!onFace(C + r * v)) return badRefs(err);
        g.kind = RefGeom::Kind::Circle;
        g.center = c.vp.toView(C);
        g.radius = r;
        g.depth = g.depthMin = depth;
        if (c.clip) {
            const Point2 cs = c.vp.toSheet(g.center), kc = c.clip->first;
            const double rs = c.vp.scale * r, R = c.clip->second, d = (kc - cs).norm();
            if (d > DIM_EPS && d + rs > R + DIM_EPS && d < R + rs - DIM_EPS && rs < d + R - DIM_EPS) {
                const double phi = std::atan2(kc.y() - cs.y(), kc.x() - cs.x());
                const double alpha = std::acos(std::clamp((rs * rs + d * d - R * R) / (2 * rs * d), -1.0, 1.0));
                g.kind = RefGeom::Kind::Arc;
                g.start = angleOf(dirOf(phi - alpha));
                g.end = angleOf(dirOf(phi + alpha));
            }
        }
        return g;
    };
    using SK = kernel::SurfaceInfo::Kind;
    const Vec3 a = si.dir.normalized();
    const bool axisSide = std::abs(a.dot(n)) <= DIM_PARALLEL_TOL, axisAlong = 1 - std::abs(a.dot(n)) <= DIM_PARALLEL_TOL;
    const bool throughAxis = cut && axisSide && std::abs((si.point - O).dot(n)) <= DIM_EPS;
    if (si.kind == SK::Cylinder && axisSide) {
        if (side != 1 && side != -1) return badRefs(err);
        const Vec3 w = n.cross(a).normalized();
        double h = si.radius;
        Point3 base = si.point;
        if (cut) {
            const double gg = (si.point - O).dot(n);
            if (std::abs(gg) >= si.radius - DIM_EPS) return badRefs(err);
            h = std::sqrt(si.radius * si.radius - gg * gg);
            base = si.point - gg * n;
        }
        const auto ext = extent(si.point, a);
        if (!ext) return badRefs(err);
        const Point3 P1 = base + ext->first * a + side * h * w, P2 = base + ext->second * a + side * h * w;
        if (!onFace((P1 + P2) / 2)) return badRefs(err);
        g.cylRadius = si.radius;
        g.halfWidth = h;
        return segment(P1, P2, cut ? cutDepth : si.point.dot(n));
    }
    if (si.kind == SK::Cylinder && axisAlong) {
        if (!cut) {
            const auto ext = extent(si.point, a);
            if (!ext) return badRefs(err);
            return outline(si.point + (ext->first + ext->second) / 2 * a, si.radius, si.point.dot(n));
        }
        return outline(si.point + (O - si.point).dot(a) * a, si.radius, cutDepth);
    }
    if (si.kind == SK::Cone && axisSide && (!cut || throughAxis)) {
        if (side != 1 && side != -1) return badRefs(err);
        const Vec3 w = n.cross(a).normalized();
        const auto ext = extent(si.point, a);
        if (!ext) return badRefs(err);
        const double sa = ext->first + ext->second >= 0 ? 1.0 : -1.0;
        const double t0 = std::max(0.0, sa > 0 ? ext->first : -ext->second), t1 = sa > 0 ? ext->second : -ext->first;
        if (t1 - t0 < DIM_EPS) return badRefs(err);
        const double tn = std::tan(si.halfAngle);
        const Point3 P1 = si.point + t0 * sa * a + side * t0 * tn * w, P2 = si.point + t1 * sa * a + side * t1 * tn * w;
        if (!onFace((P1 + P2) / 2)) return badRefs(err);
        return segment(P1, P2, cut ? cutDepth : si.point.dot(n));
    }
    if ((!cut || throughAxis) && axisSide && si.kind == SK::Torus && si.minorRadius > DIM_EPS) {
        if (side != 1 && side != -1) return badRefs(err);
        const Vec3 w = double(side) * n.cross(a).normalized();
        const Point3 C = si.point + si.radius * w;
        const double rho = si.minorRadius;
        std::vector<Point3> ends;
        bool other = false;
        const auto ct = kernel::canonicalTopology(c.k, shape);
        for (size_t e = 0; e < ct.logicalEdges.size(); ++e) {
            const auto& le = ct.logicalEdges[e];
            if (le.faces.first != fe.face && le.faces.second != fe.face) continue;
            const kernel::CurveInfo ci = kernel::geometry(c.k).edgeCurve(shape, int(e));
            if (ci.kind != kernel::CurveInfo::Kind::Circle || 1 - std::abs(ci.axis.normalized().dot(a)) > DIM_PARALLEL_TOL ||
                (ci.center - si.point).cross(a).norm() > 1e-6) {
                other = true;
                continue;
            }
            const Point3 Q = ci.center + ci.radius * w;
            if (std::abs((Q - C).norm() - rho) > 1e-6) continue;
            if (std::none_of(ends.begin(), ends.end(), [&](const Point3& x) { return (x - Q).norm() <= 1e-6; })) ends.push_back(Q);
        }
        if (!other && ends.size() <= 2) {
            const Point2 cv = c.vp.toView(C);
            g.kind = RefGeom::Kind::Circle;
            g.center = cv;
            g.radius = rho;
            g.depth = g.depthMin = cut ? cutDepth : C.dot(n);
            g.cylRadius = rho;
            g.meridian = true;
            g.set.face = fe.face;
            g.set.half = w;
            g.body = fe.body;
            g.axis3 = a;
            if (ends.size() == 2) {
                const double a0 = angleOf(c.vp.toView(ends[0]) - cv), a1 = angleOf(c.vp.toView(ends[1]) - cv);
                const double mid = a0 + geom2::ccwSweepPositive(a0, a1) / 2;
                const Point2 m2 = cv + rho * dirOf(mid);
                const Point3 M = C + (m2 - cv).x() * c.vp.r + (m2 - cv).y() * c.vp.u;
                g.kind = RefGeom::Kind::Arc;
                if (onFace(M)) g.start = a0, g.end = a1;
                else g.start = a1, g.end = a0;
                return g;
            }
            if (ends.empty()) return g;
        }
    }
    if (!cut && axisAlong && ((si.kind == SK::Torus && si.minorRadius > DIM_EPS) || (si.kind == SK::Other && si.otherKind == "revolution"))) {
        if (side != 0) return badRefs(err);
        kernel::CurveSet set;
        set.face = fe.face;
        set.half = c.vp.r;
        auto x = kernel::geometry(c.k).extremePoint(shape, set, c.vp.r);
        if (!x) return badRefs(err);
        const Point3 P = *x;
        const double r = (P - si.point).dot(c.vp.r);
        if (!(r > DIM_EPS)) return badRefs(err);
        const Point3 C = si.point + (P - si.point).dot(a) * a;
        return outline(C, r, C.dot(n));
    }
    if ((!cut || throughAxis) && axisSide && (si.kind == SK::Torus || (si.kind == SK::Other && si.otherKind == "revolution"))) {
        if (side != 1 && side != -1) return badRefs(err);
        g.kind = RefGeom::Kind::Curve;
        g.set.face = fe.face;
        g.set.half = double(side) * n.cross(a).normalized();
        g.body = fe.body;
        g.axis3 = a;
        g.depth = g.depthMin = cut ? cutDepth : si.point.dot(n);
        return g;
    }
    if (si.kind == SK::Sphere) {
        if (!cut) return outline(si.point, si.radius, si.point.dot(n));
        const double gg = (si.point - O).dot(n);
        if (std::abs(gg) >= si.radius - DIM_EPS) return badRefs(err);
        return outline(si.point - gg * n, std::sqrt(si.radius * si.radius - gg * gg), cutDepth);
    }
    if (si.kind == SK::Plane && cut) {
        if (side != 0) return badRefs(err);
        const Vec3 N = a;
        if (1 - std::abs(N.dot(n)) <= DIM_PARALLEL_TOL) return badRefs(err);
        const Vec3 D = N.cross(n).normalized(), q = n.cross(D);
        const Point3 X0 = O - N.dot(O - si.point) / N.dot(q) * q;
        std::vector<double> ts;
        for (const auto& e : c.st.names.edges) {
            if ((e.f1 != fi && e.f2 != fi) || e.body != fe.body) continue;
            const kernel::CurveInfo ci = kernel::geometry(c.k).edgeCurve(shape, e.logical);
            std::vector<Point3> cand;
            if (ci.kind == kernel::CurveInfo::Kind::Line) {
                const double g1 = (ci.p1 - O).dot(n), g2 = (ci.p2 - O).dot(n);
                if (g1 * g2 <= 0 && g1 != g2) cand.push_back(ci.p1 + g1 / (g1 - g2) * (ci.p2 - ci.p1));
            } else if (ci.kind == kernel::CurveInfo::Kind::Circle && 1 - std::abs(ci.axis.normalized().dot(N)) <= DIM_PARALLEL_TOL) {
                const double ac = (ci.center - X0).dot(D);
                const Vec3 perp = (ci.center - X0) - ac * D;
                const double d2 = ci.radius * ci.radius - perp.squaredNorm();
                if (d2 >= 0) {
                    cand.push_back(X0 + (ac - std::sqrt(d2)) * D);
                    cand.push_back(X0 + (ac + std::sqrt(d2)) * D);
                }
            }
            for (const auto& p : cand) {
                double dist = 1e300;
                for (int ke : e.kernelEdges) dist = std::min(dist, kernel::geometry(c.k).distanceToEdge(shape, ke, p));
                if (dist <= DIM_FACE_TOL) ts.push_back((p - X0).dot(D));
            }
        }
        if (ts.size() < 2) return badRefs(err);
        const auto [lo, hi] = std::minmax_element(ts.begin(), ts.end());
        if (*hi - *lo <= DIM_EPS) return badRefs(err);
        return segment(X0 + *lo * D, X0 + *hi * D, cutDepth);
    }
    const bool revolution = si.kind == SK::Cylinder || si.kind == SK::Cone || si.kind == SK::Sphere || si.kind == SK::Torus ||
                            (si.kind == SK::Other && si.otherKind == "revolution");
    if (si.kind != SK::Plane && (cut ? si.kind != SK::Cylinder && si.kind != SK::Sphere : !revolution)) {
        if (side != 0) return badRefs(err);
        const auto lines = cut ? kernel::facePlaneSection(c.k, shape, fe.face, O, n) : kernel::faceSilhouette(c.k, shape, fe.face, n);
        double hi = -1e300, lo = 1e300;
        for (const auto& l : lines)
            for (const auto& q : l) hi = std::max(hi, q.dot(n)), lo = std::min(lo, q.dot(n));
        if (!(hi >= lo)) return badRefs(err);
        g.kind = RefGeom::Kind::Curve;
        g.set.face = fe.face;
        g.set.half = cut ? n : Vec3::Zero();
        g.body = fe.body;
        g.axis3 = Vec3::Zero();
        g.depth = hi;
        g.depthMin = lo;
        return g;
    }
    return badRefs("curveType");
}

namespace {

struct Revolved {
    double t0 = 1e300, t1 = -1e300, phi = 0;
};
Revolved revolvedExtent(const Ctx& c, int faceEntry, const Point3& A, const Vec3& a) {
    const auto& fe = c.st.names.faces.at(size_t(faceEntry));
    const kernel::Shape& shape = c.st.bodies.at(size_t(fe.body)).shape;
    const Vec3 u = (std::abs(a.x()) < 0.9 ? Vec3::UnitX() : Vec3::UnitY()).cross(a).normalized(), v = a.cross(u);
    Revolved out;
    std::vector<double> angles;
    bool full = false;
    auto add = [&](const Point3& p) {
        const Vec3 w = p - A;
        out.t0 = std::min(out.t0, w.dot(a));
        out.t1 = std::max(out.t1, w.dot(a));
        const double x = w.dot(u), y = w.dot(v);
        if (std::hypot(x, y) > DIM_EPS) angles.push_back(std::atan2(y, x));
    };
    for (size_t i = 0; i < c.st.names.edges.size(); ++i) {
        const auto& e = c.st.names.edges[i];
        if (e.body != fe.body || (e.f1 != faceEntry && e.f2 != faceEntry)) continue;
        const kernel::CurveInfo ci = kernel::geometry(c.k).edgeCurve(shape, e.logical);
        if (const auto ax = kernel::circleAxis(ci)) {
            const double along = std::sqrt(std::max(0.0, 1 - std::pow(ax->dir.dot(a), 2)));
            const double tc = (ci.center - A).dot(a);
            out.t0 = std::min(out.t0, tc - ci.radius * along);
            out.t1 = std::max(out.t1, tc + ci.radius * along);
            const Vec3 off = ci.center - A;
            if (ci.closed && ax->dir.cross(a).norm() <= 1e-9 && (off - off.dot(a) * a).norm() <= 1e-6) full = true;
        }
        for (int ke : e.kernelEdges) {
            const auto [v0, v1] = kernel::topology(c.k).edgeVertices(shape, ke);
            for (int vx : {v0, v1})
                if (vx >= 0) add(kernel::measure(c.k).vertexPoint(shape, vx));
            add(kernel::measure(c.k).edgeMidpoint(shape, ke));
        }
    }
    if (full) {
        out.phi = 2 * std::numbers::pi;
    } else if (angles.size() >= 2) {
        std::sort(angles.begin(), angles.end());
        double gap = angles.front() + 2 * std::numbers::pi - angles.back();
        for (size_t i = 1; i < angles.size(); ++i) gap = std::max(gap, angles[i] - angles[i - 1]);
        out.phi = 2 * std::numbers::pi - gap;
    }
    return out;
}

}

std::optional<AxisSurface> axisSurface(const Ctx& c, int fi) {
    const auto& fe = c.st.names.faces.at(size_t(fi));
    using SK = kernel::SurfaceInfo::Kind;
    struct Info {
        AxisSurface g;
        kernel::SurfaceInfo si;
    };
    auto info = [&](int fx) -> std::optional<Info> {
        const auto& f = c.st.names.faces.at(size_t(fx));
        const kernel::Shape& shape = c.st.bodies.at(size_t(f.body)).shape;
        const kernel::SurfaceInfo si = kernel::geometry(c.k).faceSurface(shape, f.face);
        const auto line = kernel::revolutionAxis(si);
        if (!line) return std::nullopt;
        AxisSurface g;
        g.cone = si.kind == SK::Cone;
        g.A = line->point;
        g.a = line->dir;
        g.radius = si.kind == SK::Cylinder || si.kind == SK::Torus ? si.radius : 0;
        g.halfAngle = si.halfAngle;
        const bool coneOrCylinder = si.kind == SK::Cylinder || si.kind == SK::Cone;
        double t0 = 1e300, t1 = -1e300;
        Revolved rv;
        if (coneOrCylinder) {
            for (int e : kernel::topology(c.k).faceEdges(shape, f.face)) {
                const auto [v0, v1] = kernel::topology(c.k).edgeVertices(shape, e);
                for (int v : {v0, v1}) {
                    if (v < 0) continue;
                    const double t = (kernel::measure(c.k).vertexPoint(shape, v) - g.A).dot(g.a);
                    t0 = std::min(t0, t);
                    t1 = std::max(t1, t);
                }
            }
        } else {
            rv = revolvedExtent(c, fx, g.A, g.a);
            t0 = rv.t0;
            t1 = rv.t1;
        }
        if (!(t1 - t0 >= DIM_EPS)) return std::nullopt;
        g.t0 = t0;
        g.t1 = t1;
        if (si.kind == SK::Cylinder) {
            const double area = kernel::measure(c.k).faceArea(shape, f.face);
            g.phi = g.radius > 0 ? area / (g.radius * (t1 - t0)) : 0;
        } else if (si.kind == SK::Cone) {
            const double area = kernel::measure(c.k).faceArea(shape, f.face);
            const double ta = std::tan(g.halfAngle), r0 = std::abs(t0) * ta, r1 = std::abs(t1) * ta;
            const double lat = (t1 - t0) / std::cos(g.halfAngle) * (r0 + r1) / 2;
            g.phi = lat > 0 ? area / lat : 0;
        } else {
            g.phi = rv.phi;
        }
        return Info{g, si};
    };
    auto first = info(fi);
    if (!first) return std::nullopt;
    AxisSurface g = first->g;
    const kernel::SurfaceInfo& si = first->si;
    g.first = fi;
    for (size_t i = 0; i < c.st.names.faces.size(); ++i) {
        const auto& o = c.st.names.faces[i];
        if (int(i) == fi || o.body != fe.body) continue;
        const auto other = info(int(i));
        if (!other || other->si.kind != si.kind || (si.kind == SK::Other && other->si.otherKind != si.otherKind)) continue;
        const AxisSurface& h = other->g;
        if (h.a.cross(g.a).norm() > 1e-9) continue;
        const Vec3 w = h.A - g.A;
        if ((w - w.dot(g.a) * g.a).norm() > 1e-6) continue;
        bool same = true;
        if (si.kind == SK::Cylinder) same = std::abs(h.radius - g.radius) <= 1e-6;
        else if (si.kind == SK::Cone) same = w.norm() <= 1e-6 && std::abs(h.halfAngle - g.halfAngle) <= 1e-9 && h.a.dot(g.a) > 0;
        else if (si.kind == SK::Torus)
            same = w.norm() <= 1e-6 && std::abs(h.radius - g.radius) <= 1e-6 && std::abs(other->si.minorRadius - si.minorRadius) <= 1e-6;
        if (!same) continue;
        const double shift = w.dot(g.a);
        const bool along = h.a.dot(g.a) > 0;
        g.t0 = std::min(g.t0, along ? shift + h.t0 : shift - h.t1);
        g.t1 = std::max(g.t1, along ? shift + h.t1 : shift - h.t0);
        g.phi += h.phi;
        if (si.kind != SK::Cylinder && si.kind != SK::Cone) g.phi = std::min(g.phi, 2 * std::numbers::pi);
        g.first = std::min(g.first, int(i));
    }
    return g;
}

std::optional<AxisSurface> edgeAxis(const Ctx& c, int edgeEntry) {
    const auto& e = c.st.names.edges.at(size_t(edgeEntry));
    const kernel::Shape& shape = c.st.bodies.at(size_t(e.body)).shape;
    const auto ci = kernel::geometry(c.k).edgeCurve(shape, e.logical);
    const auto line = kernel::circleAxis(ci);
    if (!line || !(ci.radius >= DIM_EPS)) return std::nullopt;
    AxisSurface g;
    g.A = line->point;
    g.a = line->dir;
    g.radius = ci.radius;
    g.t0 = -ci.radius;
    g.t1 = ci.radius;
    g.phi = 2 * std::numbers::pi;
    return g;
}

namespace {

Result<RefGeom> axisLineGeom(const Ctx& c, const AxisSurface& s, int faceEntry, bool center);

}

Result<RefGeom> axisGeom(const Ctx& c, int fi, bool center) {
    const auto s = axisSurface(c, fi);
    if (!s) {
        const auto& fe = c.st.names.faces.at(size_t(fi));
        const kernel::SurfaceInfo si = kernel::geometry(c.k).faceSurface(c.st.bodies.at(size_t(fe.body)).shape, fe.face);
        return badRefs(kernel::hasRevolutionAxis(si) ? "curveType" : kernel::noAxisDetail(si));
    }
    return axisLineGeom(c, *s, fi, center);
}

Result<RefGeom> edgeAxisGeom(const Ctx& c, int edgeEntry, bool center) {
    const auto s = edgeAxis(c, edgeEntry);
    if (!s) return badRefs("curveType");
    return axisLineGeom(c, *s, -1, center);
}

namespace {

Result<RefGeom> axisLineGeom(const Ctx& c, const AxisSurface& sa, int fi, bool center) {
    const char* err = center ? "center" : "axis";
    const AxisSurface* s = &sa;
    const double an = std::abs(s->a.dot(c.vp.n));
    RefGeom g;
    g.faceEntry = fi;
    if (center) {
        if (1 - an > AXIS_PARALLEL_TOL) return badRefs(err);
        g.kind = RefGeom::Kind::Point;
        g.p1 = g.p2 = s->A;
        g.a = c.vp.toView(s->A);
        g.depth = g.depthMin = s->A.dot(c.vp.n);
        return g;
    }
    if (an > AXIS_PARALLEL_TOL) return badRefs(err);
    g.kind = RefGeom::Kind::Segment;
    g.p1 = s->A + s->t0 * s->a;
    g.p2 = s->A + s->t1 * s->a;
    g.a = c.vp.toView(g.p1);
    g.b = c.vp.toView(g.p2);
    g.dir3 = s->a;
    g.depth = g.depthMin = s->A.dot(c.vp.n);
    return g;
}

}

static Result<RefGeom> gearRefGeom(const Ctx& c, const doc::DimensionRef& r) {
    const std::vector<regen::GearEntry> rims = detail::dimensionRims(c.st);
    const auto it = std::find_if(rims.begin(), rims.end(), [&](const regen::GearEntry& g) { return g.feature == r.name; });
    if (it == rims.end()) return Error("DRAWING_DIM_REF_LOST").with("name", r.name);
    const regen::GearEntry& ge = *it;
    if ((r.side != 1 && r.side != -1) || !ge.form.empty()) return badRefs("gear");
    const Vec3 n = c.vp.n, a = ge.dir.normalized();
    RefGeom g;
    g.kind = RefGeom::Kind::Segment;
    g.side = r.side;
    g.gear = ge.feature;
    g.cylRadius = g.halfWidth = ge.da / 2;
    Point3 P1, P2;
    if (std::abs(a.dot(n)) <= DIM_PARALLEL_TOL) {
        const Vec3 w = n.cross(a).normalized();
        P1 = ge.origin + double(r.side) * ge.da / 2 * w;
        P2 = P1 + ge.width * a;
    } else if (1 - std::abs(a.dot(n)) <= DIM_PARALLEL_TOL && ge.sector) {
        const double t = r.side < 0 ? ge.start : ge.start + ge.angle;
        const Vec3 ref = ge.ref.normalized();
        P1 = ge.origin;
        P2 = ge.origin + ge.da / 2 * (std::cos(t) * ref + std::sin(t) * a.cross(ref));
    } else {
        return badRefs("gear");
    }
    g.a = c.vp.toView(P1);
    g.b = c.vp.toView(P2);
    if ((g.b - g.a).norm() <= DIM_EPS) return badRefs("edgeOnView");
    g.p1 = P1;
    g.p2 = P2;
    g.dir3 = (P2 - P1).normalized();
    g.depth = std::max(P1.dot(n), P2.dot(n));
    g.depthMin = std::min(P1.dot(n), P2.dot(n));
    return g;
}

Result<RefGeom> refGeom(const Ctx& c, const doc::DimensionRef& r) {
    if (r.kind == "gear") return gearRefGeom(c, r);
    if (r.kind == "bend") return bendRefGeom(c, r.name);
    if (r.kind == "intersect") {
        auto g1 = refGeom(c, doc::DimensionRef{"edge", r.name});
        if (!g1) return g1.error();
        auto g2 = refGeom(c, doc::DimensionRef{"edge", r.name2});
        if (!g2) return g2.error();
        if (g1->kind != RefGeom::Kind::Segment || g2->kind != RefGeom::Kind::Segment) return badRefs("refs");
        const auto x = geom2::lineLine(g1->a, g1->b - g1->a, g2->a, g2->b - g2->a, DIM_PARALLEL_TOL);
        if (!x) return badRefs("parallel");
        RefGeom pg;
        pg.kind = RefGeom::Kind::Point;
        pg.a = *x;
        const Point2 d1 = g1->b - g1->a;
        const double t = d1.squaredNorm() > 0 ? (*x - g1->a).dot(d1) / d1.squaredNorm() : 0;
        pg.p1 = pg.p2 = g1->p1 + t * (g1->p2 - g1->p1);
        pg.depth = pg.depthMin = pg.p1.dot(c.vp.n);
        return pg;
    }
    if (r.kind == "construction") {
        if (!c.constructionRef) return Error("DRAWING_DIM_REF_LOST").with("name", r.name);
        auto g = c.constructionRef(c, r.name);
        if (g) g->arc = r.arc;
        return g;
    }
    const bool vertex = r.kind == "vertex", axis = r.kind == "axis" || r.kind == "center";
    const bool face = r.kind == "silhouette" || r.kind == "cut" || axis;
    const auto kind = vertex ? naming::EntityKind::Vertex : face ? naming::EntityKind::Face : naming::EntityKind::Edge;
    auto rr = naming::resolve(r.name, kind, c.st.names);
    if (axis && naming::refFate(rr, false) == naming::RefFate::Lost) {
        const auto re = naming::resolve(r.name, naming::EntityKind::Edge, c.st.names);
        if (naming::refFate(re, false) == naming::RefFate::Resolved) {
            if (r.side != 0) return badRefs(r.kind.c_str());
            auto g = edgeAxisGeom(c, re.entities.front().index, r.kind == "center");
            if (g) g->arc = r.arc;
            return g;
        }
    }
    switch (naming::refFate(rr, false)) {
        case naming::RefFate::Resolved: break;
        case naming::RefFate::Ambiguous: return Error("DRAWING_DIM_REF_AMBIGUOUS").with("name", r.name);
        case naming::RefFate::Lost: return Error("DRAWING_DIM_REF_LOST").with("name", r.name);
    }
    const int idx = rr.entities.front().index;
    Result<RefGeom> g = Error("DRAWING_DIM_REF_LOST");
    if (axis) g = r.side != 0 ? Result<RefGeom>(badRefs(r.kind.c_str())) : axisGeom(c, idx, r.kind == "center");
    else if (face) g = faceLineGeom(c, idx, r.kind == "cut", r.side);
    else if (!vertex) g = edgeGeom(c, idx);
    if (!vertex) {
        if (g) g->arc = r.arc;
        return g;
    }
    const auto& v = c.st.names.vertices.at(size_t(idx));
    const Point3 P = kernel::measure(c.k).vertexPoint(c.st.bodies.at(size_t(v.body)).shape, v.vertex);
    RefGeom pg;
    pg.kind = RefGeom::Kind::Point;
    pg.a = c.vp.toView(P);
    pg.p1 = pg.p2 = P;
    pg.depth = pg.depthMin = P.dot(c.vp.n);
    pg.arc = r.arc;
    pg.vertexEntry = idx;
    return pg;
}

std::optional<std::vector<std::vector<Point3>>> faceLines(const Ctx& c, const RefGeom& g) {
    if (g.set.face < 0 || !g.axis3.isZero()) return std::nullopt;
    const kernel::Shape& shape = c.st.bodies.at(size_t(g.body)).shape;
    if (g.set.half.isZero()) return kernel::faceSilhouette(c.k, shape, g.set.face, c.vp.n);
    if (!c.vp.cutOrigin) return std::vector<std::vector<Point3>>{};
    return kernel::facePlaneSection(c.k, shape, g.set.face, *c.vp.cutOrigin, c.vp.n);
}

Result<Point3> curveExtreme(const Ctx& c, const RefGeom& g, const Vec3& D) {
    if (const auto lines = faceLines(c, g)) {
        std::optional<Point3> best;
        for (const auto& l : *lines)
            for (const auto& q : l)
                if (!best || q.dot(D) > best->dot(D)) best = q;
        if (!best) return badRefs(g.set.half.isZero() ? "silhouette" : "cut");
        return *best;
    }
    auto p = kernel::geometry(c.k).extremePoint(c.st.bodies.at(size_t(g.body)).shape, g.set, D);
    if (!p) return badRefs(g.set.face >= 0 ? "silhouette" : "curveType");
    return *p;
}

Result<std::vector<std::vector<Point3>>> curvePolylines(const Ctx& c, const RefGeom& g) {
    if (auto lines = faceLines(c, g)) {
        if (lines->empty()) return badRefs(g.set.half.isZero() ? "silhouette" : "cut");
        return *lines;
    }
    auto p = kernel::geometry(c.k).curvePoints(c.st.bodies.at(size_t(g.body)).shape, g.set, DIM_CURVE_DEFLECTION);
    if (!p) return badRefs(g.set.face >= 0 ? "silhouette" : "curveType");
    return p;
}

Result<RefGeom> bendRefGeom(const Ctx& c, const std::string& name) {
    if (!c.bends) return Error("DRAWING_DIM_REF_LOST").with("name", name);
    const auto it = std::find_if(c.bends->begin(), c.bends->end(), [&](const FlatBend& b) { return b.name == name; });
    if (it == c.bends->end()) return Error("DRAWING_DIM_REF_LOST").with("name", name);
    if (!facesFlat(*c.bends, c.vp.n)) return badRefs("bend");
    RefGeom g;
    g.kind = RefGeom::Kind::Segment;
    g.p1 = it->a;
    g.p2 = it->b;
    g.a = c.vp.toView(g.p1);
    g.b = c.vp.toView(g.p2);
    g.dir3 = (g.p2 - g.p1).normalized();
    g.depth = std::max(g.p1.dot(c.vp.n), g.p2.dot(c.vp.n));
    g.depthMin = std::min(g.p1.dot(c.vp.n), g.p2.dot(c.vp.n));
    return g;
}

}

}
