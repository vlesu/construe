// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/regen.h"
#include "regen/sketch_free_curve.h"
#include "regen/section_cut.h"
#include "regen/eval_common.h"
#include "regen/resolve_axis.h"
#include "regen/flat_pattern.h"
#include "kernel/algorithms.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_measure.h"
#include "kernel/surface_axis.h"
#include "kernel/tolerances.h"
#include "regen/hole_tables.h"
#include "regen/constants.h"
#include "kernel/kernel_face_copy.h"
#include "sketch/formula_curve.h"

#include "base_geom/tolerance.h"

#include "base_util/files.h"
#include "base_ids/hash.h"
#include "base_ids/ids.h"
#include "base_util/number_format.h"
#include "base_geom/spline.h"
#include "base_geom/geom2.h"
#include "base_util/thread.h"
#include "kernel/kernel_fwd.h"

#include <algorithm>
#include <atomic>
#include <exception>
#include <cstdint>
#include <cstdio>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <functional>
#include <limits>
#include <set>
#include <thread>

namespace construe::regen {

namespace detail {

std::optional<kernel::Shape> surfaceCopyFace(Ctx& c, const std::string& id) {
    const doc::Element& el = c.d.active();
    const int at = el.indexOf(id), self = el.indexOf(c.f.id());
    if (at < 0 || (self >= 0 && at >= self)) return std::nullopt;
    const doc::Feature& f = *el.features()[size_t(at)];
    if (f.type() != doc::FeatureType::SurfaceCopy || f.suppressed() || !f.pattern()) return std::nullopt;
    const auto* fc = kernel::faceCopies(c.k);
    if (!fc) return std::nullopt;
    auto face = fc->faceFromBrep(f.pattern()->def().value("brep", std::string()));
    if (!face) return std::nullopt;
    return *face;
}

std::optional<TargetGeom> resolveTarget(Ctx& c, const PartState& in, const Json& r, const std::string& sub) {
    TargetGeom t;
    if (!r.is_object()) {
        c.error(refGeometry("to", "refs do not define a plane"), sub);
        return std::nullopt;
    }
    if (r.contains("face") && r["face"].is_string()) {
        const std::string fname = r["face"].get<std::string>();
        const PartState& src = naming::hasPath(fname) && in.context ? *in.context : in;
        auto f = resolveOne(c, src, fname, naming::EntityKind::Face, sub + "/face", SplitPolicy::Coplanar);
        if (!f) return std::nullopt;
        const auto& fe = src.names.faces.at(f->index);
        const auto& body = src.bodies.at(fe.body);
        const auto si = kernel::geometry(c.k).faceSurface(body.shape, fe.face);
        if (si.kind == kernel::SurfaceInfo::Kind::Plane) {
            t.kind = TargetGeom::Kind::Plane, t.point = si.point, t.dir = si.dir.normalized();
            return t;
        }
        t.kind = TargetGeom::Kind::Face;
        t.surface = si, t.body = &body.shape, t.bodyBases = &body.bases, t.face = fe.face, t.faceBase = fe.base;
        t.point = kernel::geometry(c.k).closestPointOnFace(body.shape, fe.face, kernel::measure(c.k).faceCentroid(body.shape, fe.face));
        return t;
    }
    if (r.contains("edge") && r["edge"].is_string()) {
        const std::string ename = r["edge"].get<std::string>();
        const PartState& src = naming::hasPath(ename) && in.context ? *in.context : in;
        auto e = resolveOne(c, src, ename, naming::EntityKind::Edge, sub + "/edge");
        if (!e) return std::nullopt;
        const auto& ee = src.names.edges.at(e->index);
        const kernel::Shape& sh = src.bodies.at(ee.body).shape;
        const auto cv = kernel::geometry(c.k).edgeCurve(sh, ee.logical);
        if (cv.kind == kernel::CurveInfo::Kind::Line && (cv.p2 - cv.p1).norm() > 0) {
            t.kind = TargetGeom::Kind::Line, t.point = cv.p1, t.dir = (cv.p2 - cv.p1).normalized();
            return t;
        }
        if (cv.kind == kernel::CurveInfo::Kind::Circle) {
            t.kind = TargetGeom::Kind::Circle, t.point = cv.center, t.dir = cv.axis.normalized(), t.radius = cv.radius;
            return t;
        }
        kernel::CurveSet q;
        q.edge = ee.logical;
        auto lines = kernel::geometry(c.k).curvePoints(sh, q, UP_TO_CURVE_DEFLECTION);
        std::vector<Point3> pts;
        if (lines)
            for (const auto& l : *lines) pts.insert(pts.end(), l.begin(), l.end());
        auto notPlanar = [&]() -> std::optional<TargetGeom> {
            c.error(refGeometry("to", "curve not planar"), sub + "/edge");
            return std::nullopt;
        };
        if (pts.size() < 3) return notPlanar();
        const Point3 p0 = pts.front();
        Point3 p1 = p0, p2 = p0;
        for (const auto& p : pts)
            if ((p - p0).norm() > (p1 - p0).norm()) p1 = p;
        if ((p1 - p0).norm() <= UP_TO_PLANAR_TOL) return notPlanar();
        const Vec3 u = (p1 - p0).normalized();
        auto offLine = [&](const Point3& p) { return ((p - p0) - (p - p0).dot(u) * u).norm(); };
        for (const auto& p : pts)
            if (offLine(p) > offLine(p2)) p2 = p;
        const Vec3 m = (p1 - p0).cross(p2 - p0);
        if (offLine(p2) <= UP_TO_PLANAR_TOL || m.norm() <= 0) return notPlanar();
        const Vec3 mn = m.normalized();
        for (const auto& p : pts)
            if (std::abs((p - p0).dot(mn)) > UP_TO_PLANAR_TOL) return notPlanar();
        t.kind = TargetGeom::Kind::PlanarCurve, t.point = p0, t.dir = mn;
        return t;
    }
    if (r.contains("feature") && r["feature"].is_string() && !r.contains("datum")) {
        const std::string id = r["feature"].get<std::string>();
        if (in.points.count(id)) {
            t.point = in.points.at(id);
            return t;
        }
        if (const auto ps = in.surfaces.find(id); ps != in.surfaces.end()) {
            t.kind = TargetGeom::Kind::Surface, t.param = &ps->second;
            return t;
        }
        if (const auto copy = surfaceCopyFace(c, id)) {
            const kernel::Shape& sh = *copy;
            const auto si = kernel::geometry(c.k).faceSurface(sh, 0);
            if (si.kind == kernel::SurfaceInfo::Kind::Plane) {
                t.kind = TargetGeom::Kind::Plane, t.point = si.point, t.dir = si.dir.normalized();
                return t;
            }
            t.kind = TargetGeom::Kind::Face;
            t.owned = std::make_shared<const kernel::Shape>(sh);
            t.ownedBases = std::make_shared<const std::vector<std::string>>(std::vector<std::string>{id + ".face(1)"});
            t.surface = si, t.body = t.owned.get(), t.bodyBases = t.ownedBases.get(), t.face = 0, t.faceBase = id + ".face(1)";
            t.point = kernel::geometry(c.k).closestPointOnFace(sh, 0, kernel::measure(c.k).faceCentroid(sh, 0));
            return t;
        }
    }
    if (r.contains("feature") || (r.contains("datum") && r["datum"] != "origin")) {
        auto pl = refPlane(c, in, r, sub);
        if (!pl) return std::nullopt;
        t.kind = TargetGeom::Kind::Plane, t.point = pl->origin, t.dir = pl->normal.normalized();
        return t;
    }
    if (r.contains("vertex") || r.contains("datum") || r.contains("csys") || r.contains("curvePoint") || r.contains("sketchPoint")) {
        auto p = refPoint(c, in, r, sub);
        if (!p) return std::nullopt;
        t.point = *p;
        return t;
    }
    c.error(refGeometry("to", "refs do not define a plane"), sub);
    return std::nullopt;
}

std::optional<double> offsetToTarget(Ctx& c, const PartState& in, const Plane& ref, const Json& r, bool far_) {
    const Vec3 n = ref.normal.normalized();
    auto s = [&](const Point3& p) { return (p - ref.origin).dot(n); };
    auto pickOf = [&](double a, double b) {
        const double nearS = std::abs(a) < std::abs(b) ? a : std::abs(b) < std::abs(a) ? b : std::max(a, b);
        const double farS = nearS == a ? b : a;
        return far_ ? farS : nearS;
    };
    const auto t = resolveTarget(c, in, r, "/to");
    if (!t) return std::nullopt;
    auto fail = [&](const char* detail, const char* sub) -> std::optional<double> {
        c.error(refGeometry("to", detail), sub);
        return std::nullopt;
    };
    using TK = TargetGeom::Kind;
    switch (t->kind) {
        case TK::Point: return s(t->point);
        case TK::Line:
            if (std::abs(t->dir.dot(n)) > REF_PARALLEL_TOL) return fail("edge not parallel to plane", "/to/edge");
            return s(t->point);
        case TK::Circle:
        case TK::PlanarCurve:
            if (t->dir.cross(n).norm() > REF_PARALLEL_TOL) return fail("edge not parallel to plane", "/to/edge");
            return s(t->point);
        case TK::Plane:
            if (t->dir.cross(n).norm() > REF_PARALLEL_TOL) return fail("face not parallel to plane", r.contains("face") ? "/to/face" : "/to");
            return s(t->point);
        case TK::Surface: return fail("unsupported face", "/to");
        case TK::Face: break;
    }
    const auto& si = t->surface;
    using K = kernel::SurfaceInfo::Kind;
    switch (si.kind) {
        case K::Cylinder:
            if (std::abs(si.dir.normalized().dot(n)) > REF_PARALLEL_TOL) return fail("axis not parallel to plane", "/to/face");
            return pickOf(s(si.point) - si.radius, s(si.point) + si.radius);
        case K::Sphere: return pickOf(s(si.point) - si.radius, s(si.point) + si.radius);
        case K::Cone: {
            if (std::abs(si.dir.normalized().dot(n)) <= REF_PARALLEL_TOL) {
                const auto& sh = *t->body;
                const auto ct = kernel::canonicalTopology(c.k, sh);
                double rMax = 0;
                for (size_t le = 0; le < ct.logicalEdges.size(); ++le) {
                    const auto& L = ct.logicalEdges[le];
                    if (L.faces.first != t->face && L.faces.second != t->face) continue;
                    const auto cv = kernel::geometry(c.k).edgeCurve(sh, static_cast<int>(le));
                    if (cv.kind == kernel::CurveInfo::Kind::Circle) rMax = std::max(rMax, cv.radius);
                }
                if (rMax > 0) return pickOf(s(si.point) - rMax, s(si.point) + rMax);
            }
            if (std::abs(std::abs(si.dir.normalized().dot(n)) - std::sin(si.halfAngle)) > REF_PARALLEL_TOL)
                return fail("no tangent plane parallel to plane", "/to/face");
            return s(si.point);
        }
        default: return fail("unsupported face", "/to/face");
    }
}

bool evalRefGeometry(Ctx& c, const PartState& in, PartState& st, const doc::Feature& f) {
    const Json& d = f.refGeom()->def();
    const std::string mode = d["mode"];
    if (f.type() == doc::FeatureType::Csys) return evalCsys(c, in, st, f);
    if (f.type() == doc::FeatureType::Point) return evalPoint(c, in, st, f);
    if (f.type() == doc::FeatureType::ParamCurve || f.type() == doc::FeatureType::ParamSurface) return evalParamGeometry(c, in, st, f);
    if (f.type() == doc::FeatureType::Plane && mode == "normalToCurve") return evalNormalToCurve(c, in, st, f);
    if (f.type() == doc::FeatureType::Plane && mode == "planarCurve") {
        const Json& r = d["curve"];
        std::optional<Plane> pl;
        if (r.is_object() && r.contains("feature") && r["feature"].is_string()) {
            const auto it = in.curves.find(r["feature"].get<std::string>());
            if (it == in.curves.end()) {
                c.error(Error("REGEN_INPUT_ERROR").with("id", r["feature"].get<std::string>()), "/curve/feature");
                return false;
            }
            pl = sketch::curvePlane(it->second);
        } else {
            const auto cf = curveFn(c, in, r, "/curve");
            if (!cf) return false;
            std::vector<Point3> pts;
            for (int i = 0; i <= REF_CURVE_SAMPLES; ++i) {
                Point3 p;
                Vec3 d1, d2;
                if (cf->eval(cf->s0 + (cf->s1 - cf->s0) * i / REF_CURVE_SAMPLES, p, d1, d2)) pts.push_back(p);
            }
            pl = sketch::pointsPlane(pts, UP_TO_PLANAR_TOL);
        }
        if (!pl) {
            c.error(refGeometry("curve", "curve not planar"), "/curve");
            return false;
        }
        st.planes[f.id()] = *pl;
        return true;
    }
    if (f.type() == doc::FeatureType::Plane) {
        if (mode == "offset") {
            auto ref = refPlane(c, refStateOf(in, d["ref"]), d["ref"], "/ref");
            const auto dist = c.field(d["distance"].get<std::string>(), expr::LENGTH, "/distance");
            std::optional<double> to;
            if (ref && d.contains("to")) to = offsetToTarget(c, refStateOf(in, d["to"]), *ref, d["to"], d.value("far", false));
            if (!ref || !dist || (d.contains("to") && !to)) return false;
            if (*dist < 0) {
                c.badValue("distance", *dist, "/distance");
                return false;
            }
            Plane p = *ref;
            const bool flip = d.value("flip", false);
            if (to) {
                p.origin = ref->origin + (*to + (flip ? -*dist : *dist)) * ref->normal;
                st.planes[f.id()] = p;
                return true;
            }
            p.origin = ref->origin + (flip ? -*dist : *dist) * ref->normal;
            if (flip) p.normal = -ref->normal, p.y = -ref->y;
            st.planes[f.id()] = p;
            return true;
        }
        if (mode == "angle") {
            auto ref = refPlane(c, refStateOf(in, d["ref"]), d["ref"], "/ref");
            auto ax = resolveAxis(c, refStateOf(in, d["axis"]), d["axis"], "/axis", AxisField{});
            const auto a = c.field(d["angle"].get<std::string>(), expr::ANGLE, "/angle");
            if (!ref || !ax || !a) return false;
            if (std::abs(ax->dir.dot(ref->normal)) > REF_PARALLEL_TOL) {
                c.error(refGeometry("axis", "axis not parallel to plane"), "/axis");
                return false;
            }
            const Vec3 n0 = ref->normal;
            const Vec3 n = n0 * std::cos(*a) + ax->dir.cross(n0) * std::sin(*a);
            st.planes[f.id()] = sketch::faceFrame(ax->point, n);
            return true;
        }
        if (mode == "threePoints") {
            std::vector<Point3> pts;
            for (int i = 0; i < 3; ++i)
                if (auto p = refPoint(c, refStateOf(in, d["points"][size_t(i)]), d["points"][size_t(i)], "/points/" + std::to_string(i)))
                    pts.push_back(*p);
            if (pts.size() < 3) return false;
            const Vec3 n = (pts[1] - pts[0]).cross(pts[2] - pts[0]);
            if (n.norm() < REF_DEGENERATE_TOL) {
                c.error(refGeometry("points", "points collinear"), "/points");
                return false;
            }
            st.planes[f.id()] = sketch::faceFrame(pts[0], n);
            return true;
        }
        auto p1 = refPlane(c, refStateOf(in, d["refs"][0]), d["refs"][0], "/refs/0");
        auto p2 = refPlane(c, refStateOf(in, d["refs"][1]), d["refs"][1], "/refs/1");
        if (!p1 || !p2) return false;
        const Vec3 n1 = p1->normal.normalized(), n2 = p2->normal.normalized();
        if (n1.cross(n2).norm() > REF_PARALLEL_TOL) {
            const double cs = n1.dot(n2), d1 = n1.dot(p1->origin), d2 = n2.dot(p2->origin);
            const Point3 x = ((d1 - d2 * cs) * n1 + (d2 - d1 * cs) * n2) / (1 - cs * cs);
            const Vec3 n = d.value("branch", 0) == 1 ? Vec3(n1 - n2) : Vec3(n1 + n2);
            st.planes[f.id()] = sketch::faceFrame(x, n.normalized());
            return true;
        }
        const Point3 o = p1->origin + 0.5 * (p2->origin - p1->origin).dot(p1->normal) * p1->normal;
        st.planes[f.id()] = sketch::faceFrame(o, p1->normal);
        return true;
    }
    if (mode == "twoPoints") {
        auto a = refPoint(c, refStateOf(in, d["points"][0]), d["points"][0], "/points/0");
        auto b = refPoint(c, refStateOf(in, d["points"][1]), d["points"][1], "/points/1");
        if (!a || !b) return false;
        if ((*b - *a).norm() < kernel::KERNEL_MIN_DIMENSION) {
            c.error(refGeometry("points", "points coincide"), "/points");
            return false;
        }
        st.axes[f.id()] = RefAxis{*a, (*b - *a).normalized()};
        return true;
    }
    if (mode == "edge" || mode == "face") {
        const unsigned kinds = mode == "edge" ? unsigned(AXIS_EDGE | AXIS_CIRCLE_EDGE) : unsigned(AXIS_FACE);
        const PartState& src = d[mode].is_string() && naming::hasPath(d[mode].get<std::string>()) && in.context ? *in.context : in;
        auto l = resolveAxis(c, src, Json{{mode, d[mode]}}, "", AxisField{kinds, mode, {}});
        if (!l) return false;
        st.axes[f.id()] = *l;
        return true;
    }
    auto p1 = refPlane(c, refStateOf(in, d["refs"][0]), d["refs"][0], "/refs/0");
    auto p2 = refPlane(c, refStateOf(in, d["refs"][1]), d["refs"][1], "/refs/1");
    if (!p1 || !p2) return false;
    const Vec3 dir = p1->normal.cross(p2->normal);
    if (dir.norm() <= REF_PARALLEL_TOL) {
        c.error(refGeometry("refs", "planes parallel"), "/refs");
        return false;
    }
    Eigen::Matrix3d m;
    m.row(0) = p1->normal.transpose();
    m.row(1) = p2->normal.transpose();
    m.row(2) = dir.normalized().transpose();
    const Eigen::Vector3d rhs(p1->normal.dot(p1->origin), p2->normal.dot(p2->origin), 0.0);
    st.axes[f.id()] = RefAxis{Point3(m.colPivHouseholderQr().solve(rhs)), dir.normalized()};
    return true;
}

const SketchEntry* sketchOf(Ctx& c, const PartState& input, const std::string& id) {
        auto it = input.sketches.find(id);
        if (it == input.sketches.end()) {
            c.error(Error("REGEN_INPUT_ERROR").with("id", id), "/sketch");
            return nullptr;
        }
        return &it->second;
}

std::vector<const sketch::Region*> selectRegions(Ctx& c, const SketchEntry& se, const doc::Profiles& p, const std::string& sketchId) {
        std::vector<const sketch::Region*> out;
        if (p.all()) {
            for (const auto& r : se.result.profiles.regions)
                if (r.depth % 2 == 0) out.push_back(&r);
        } else {
            std::vector<std::string> missing;
            std::set<std::string> seen;
            for (const auto& id : p.regions()) {
                if (!seen.insert(id).second) continue;
                bool geometric = false;
                const sketch::Region* r = findRegion(se.result.profiles, sketchId, id, &geometric);
                if (!r) missing.push_back(id);
                else out.push_back(r);
                if (geometric) c.warning(Error("NAMING_REF_GEOMETRIC").with("name", id));
            }
            if (!missing.empty()) {
                c.error(Error("REGEN_PROFILE_MISSING").with("id", sketchId).with("ids", missing), "/profiles");
                return std::vector<const sketch::Region*>{};
            }
            std::sort(out.begin(), out.end(), [](auto* a, auto* b) { return a->regionId < b->regionId; });
        }
        if (out.empty() && !c.hasError()) c.error(Error("SKETCH_NO_REGIONS").with("id", sketchId), "/profiles");
        return out;
}

}

}
