// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/regen.h"
#include "regen/sketch_free_curve.h"
#include "regen/section_cut.h"
#include "regen/eval_common.h"
#include "regen/resolve_axis.h"
#include "regen/flat_pattern.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_projection.h"
#include "kernel/kernel_topology.h"
#include "kernel/surface_axis.h"
#include "kernel/tolerances.h"
#include "regen/hole_tables.h"

#include "base_geom/tolerance.h"

#include "base_util/files.h"
#include "base_ids/hash.h"
#include "base_ids/ids.h"
#include "base_util/number_format.h"
#include "base_geom/spline.h"
#include "base_geom/geom2.h"
#include "base_util/thread.h"
#include "kernel/kernel_fwd.h"
#include "sketch/sketch3d.h"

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

using namespace detail;

void referenceWarnings(const naming::ResolveResult& rr, const std::string& name, std::vector<Message>& out) {
    if (rr.merged) out.push_back({false, Error("NAMING_REF_MERGED").with("name", name)});
    if (rr.ordinal) out.push_back({false, Error("NAMING_REF_ORDINAL").with("name", name)});
    if (rr.geometric) out.push_back({false, Error("NAMING_REF_GEOMETRIC").with("name", name)});
}

Result<Plane> sketchPlaneOnFace(const std::string& face, const PartState& state, const kernel::Kernel& k,
                                std::vector<Message>& warnings) {
    if (naming::hasPath(face) && (state.context || state.contextError)) {
        if (state.contextError) return Error(*state.contextError).with("ids", std::vector<std::string>{face});
        return sketchPlaneOnFace(face, *state.context, k, warnings);
    }
    auto r = resolveRef(k, state, face, naming::EntityKind::Face, SplitPolicy::Coplanar);
    if (r.fate != naming::RefFate::Resolved) return r.error(face);
    const auto& fe = state.names.faces.at(r.entities.front().index);
    const auto si = kernel::geometry(k).faceSurface(state.bodies.at(fe.body).shape, fe.face);
    if (si.kind != kernel::SurfaceInfo::Kind::Plane) return Error("REGEN_FACE_NOT_PLANAR").with("name", face);
    for (auto& w : r.warnings) warnings.push_back(std::move(w));
    return sketch::faceFrame(si.point, si.dir);
}

namespace {

std::vector<Point3> crossPlane(const WorldCurve& cv, const Point3& o, const Vec3& n) {
    std::vector<Point3> out;
    if (cv.kind == WorldCurve::Kind::Line) {
        constexpr double PIERCE_END_TOL = 1e-9;
        const auto snap = [](double d) { return std::abs(d) <= PIERCE_END_TOL ? 0.0 : d; };
        const double da = snap(n.dot(cv.a - o)), db = snap(n.dot(cv.b - o));
        if (std::abs(da - db) <= 1e-12 || da * db > 0) return out;
        out.push_back(cv.a + (da / (da - db)) * (cv.b - cv.a));
        return out;
    }
    const Vec3 m = cv.axis.normalized();
    if (m.cross(n).norm() <= 1e-12) return out;
    Vec3 u = cv.kind == WorldCurve::Kind::Arc ? Vec3((cv.a - cv.center).normalized()) : m.unitOrthogonal();
    const Vec3 v = m.cross(u);
    const double A = cv.radius * n.dot(u), B = cv.radius * n.dot(v), C = n.dot(cv.center - o), rho = std::hypot(A, B);
    if (rho <= 1e-12 || std::abs(C) > rho * (1 + 1e-12)) return out;
    double sweep = TWO_PI;
    if (cv.kind == WorldCurve::Kind::Arc) {
        const Vec3 ra = cv.a - cv.center, rb = cv.b - cv.center;
        sweep = geom2::sweepFromSinCos(m.dot(ra.cross(rb)), ra.dot(rb));
    }
    const double phi = std::atan2(B, A), dth = std::acos(std::clamp(-C / rho, -1.0, 1.0));
    for (double th : {phi + dth, phi - dth}) {
        th = geom2::normalizeAngle0To2Pi(th);
        if (cv.kind == WorldCurve::Kind::Arc && th > sweep + 1e-12) continue;
        const Point3 p = cv.center + cv.radius * (std::cos(th) * u + std::sin(th) * v);
        bool dup = false;
        for (const auto& q : out) dup = dup || (q - p).norm() <= 1e-9;
        if (!dup) out.push_back(p);
    }
    return out;
}

}

std::optional<sketch::Projection> bodyTargetGeometry(const std::string& kind, const kernel::Shape& shape, int face, const Plane& frame,
                                                     const kernel::Kernel& k) {
    using SK = kernel::SurfaceInfo::Kind;
    const kernel::SurfaceInfo si = kernel::geometry(k).faceSurface(shape, face);
    const bool line = si.kind == SK::Cylinder || si.kind == SK::Cone;
    const bool curve = si.kind == SK::Torus || (si.kind == SK::Other && si.otherKind == "revolution");
    if (!line && !curve) return std::nullopt;
    const bool silhouette = kind == "silhouette+" || kind == "silhouette-";
    if (silhouette != line) return std::nullopt;
    const Vec3 a = si.dir.normalized();
    if (std::abs(a.dot(frame.normal)) > SILHOUETTE_PARALLEL_TOL) return std::nullopt;
    Point2 u(a.dot(frame.x), a.dot(frame.y));
    if (u.norm() <= 0) return std::nullopt;
    u.normalize();
    if (u.x() < -1e-12 || (std::abs(u.x()) <= 1e-12 && u.y() < 0)) u = -u;
    const Vec3 a3 = u.x() * frame.x + u.y() * frame.y;
    const double side = kind[kind.find_first_of("+-")] == '+' ? 1.0 : -1.0;
    const Vec3 h = side * (-u.y() * frame.x + u.x() * frame.y);
    kernel::CurveSet q;
    q.face = face;
    q.half = h;
    {
        const auto probe = kernel::geometry(k).extremePoint(shape, q, a3);
        if (!probe) return std::nullopt;
        if ((*probe - si.point).dot(h) < 0) q.half = -h;
        const auto again = kernel::geometry(k).extremePoint(shape, q, a3);
        if (!again || (*again - si.point).dot(h) <= 0) return std::nullopt;
    }
    auto uv = [&](const Point3& p) { return Point2((p - frame.origin).dot(frame.x), (p - frame.origin).dot(frame.y)); };
    sketch::Projection g;
    if (silhouette) {
        const auto lo = kernel::geometry(k).extremePoint(shape, q, -a3), hi = kernel::geometry(k).extremePoint(shape, q, a3);
        if (!lo || !hi || (*hi - *lo).norm() <= kernel::KERNEL_EXTREME_TOL) return std::nullopt;
        const Point2 p1 = uv(*lo), p2 = uv(*hi);
        g.kind = sketch::Projection::Kind::Line;
        g.x1 = p1.x(), g.y1 = p1.y(), g.x2 = p2.x(), g.y2 = p2.y();
        return g;
    }
    const bool far = kind.find("far") != std::string::npos;
    const auto p = kernel::geometry(k).extremePoint(shape, q, far ? h : Vec3(-h));
    if (!p) return std::nullopt;
    const Point2 pp = uv(*p);
    g.kind = sketch::Projection::Kind::Point;
    g.px = pp.x(), g.py = pp.y();
    return g;
}

namespace {

std::optional<sketch::Projection> projectionOfCurve(const kernel::Curve2& c) {
    sketch::Projection g;
    switch (c.kind) {
        case kernel::Curve2::Kind::Point: g.kind = sketch::Projection::Kind::Point, g.px = c.p.x(), g.py = c.p.y(); break;
        case kernel::Curve2::Kind::Line:
            g.kind = sketch::Projection::Kind::Line;
            g.x1 = c.p1.x(), g.y1 = c.p1.y(), g.x2 = c.p2.x(), g.y2 = c.p2.y();
            break;
        case kernel::Curve2::Kind::Circle: g.kind = sketch::Projection::Kind::Circle, g.cx = c.center.x(), g.cy = c.center.y(), g.r = c.radius; break;
        case kernel::Curve2::Kind::Arc:
            g.kind = sketch::Projection::Kind::Arc, g.cx = c.center.x(), g.cy = c.center.y(), g.r = c.radius;
            g.sx = c.start.x(), g.sy = c.start.y(), g.ex = c.end.x(), g.ey = c.end.y();
            break;
        case kernel::Curve2::Kind::Ellipse:
        case kernel::Curve2::Kind::EllipseArc:
            g.kind = c.kind == kernel::Curve2::Kind::Ellipse ? sketch::Projection::Kind::Ellipse : sketch::Projection::Kind::EllipseArc;
            g.cx = c.center.x(), g.cy = c.center.y(), g.rx = c.radius, g.ry = c.minor, g.angle = c.angle;
            g.sx = c.start.x(), g.sy = c.start.y(), g.ex = c.end.x(), g.ey = c.end.y();
            break;
        case kernel::Curve2::Kind::Spline:
            g.kind = sketch::Projection::Kind::Spline;
            g.spline = c.spline;
            break;
    }
    return g;
}

std::optional<WorldCurve> edgeWorldCurve(const kernel::Shape& sh, const naming::EdgeEntry& ee, const std::string& id, const kernel::Kernel& k) {
    const auto cv = kernel::geometry(k).edgeCurve(sh, ee.logical);
    if (cv.kind == kernel::CurveInfo::Kind::Line) return WorldCurve{id, WorldCurve::Kind::Line, cv.p1, cv.p2, {}, {}, 0};
    if (cv.kind != kernel::CurveInfo::Kind::Circle) return std::nullopt;
    WorldCurve w{id, cv.closed ? WorldCurve::Kind::Circle : WorldCurve::Kind::Arc, cv.p1, cv.p2, cv.center, cv.axis.normalized(), cv.radius};
    if (!cv.closed) {
        if (ee.kernelEdges.empty()) return std::nullopt;
        w.a = kernel::measure(k).vertexPoint(sh, kernel::topology(k).edgeVertices(sh, ee.kernelEdges.front()).first);
        w.b = kernel::measure(k).vertexPoint(sh, kernel::topology(k).edgeVertices(sh, ee.kernelEdges.back()).second);
        const Point3 g = kernel::measure(k).edgeCentroid(sh, ee.logical);
        const Vec3 ra = w.a - w.center, rb = w.b - w.center;
        const double phi = geom2::sweepFromSinCos(w.axis.dot(ra.cross(rb)), ra.dot(rb));
        if ((g - w.center).dot(Eigen::AngleAxisd(phi / 2, w.axis) * ra) < 0) w.axis = -w.axis;
    }
    return w;
}

}

std::optional<sketch::Projection> projectWorldCurve(const WorldCurve& c, const Plane& frame) {
    auto uv = [&](const Point3& p) { return Point2((p - frame.origin).dot(frame.x), (p - frame.origin).dot(frame.y)); };
    sketch::Projection g;
    if (c.kind == WorldCurve::Kind::Line) {
        const Point2 p = uv(c.a), q = uv(c.b);
        if ((q - p).norm() <= 1e-9) {
            g.kind = sketch::Projection::Kind::Point, g.px = p.x(), g.py = p.y();
        } else {
            g.kind = sketch::Projection::Kind::Line, g.x1 = p.x(), g.y1 = p.y(), g.x2 = q.x(), g.y2 = q.y();
        }
        return g;
    }
    const double cosn = c.axis.normalized().dot(frame.normal);
    if (std::abs(cosn) <= SILHOUETTE_PARALLEL_TOL) return std::nullopt;
    const Point2 m = uv(c.center);
    if (std::abs(cosn) < 1 - SILHOUETTE_PARALLEL_TOL) {
        const Vec3 U = frame.normal.cross(c.axis.normalized()).normalized();
        g.cx = m.x(), g.cy = m.y(), g.rx = c.radius, g.ry = c.radius * std::abs(cosn), g.angle = std::atan2(U.dot(frame.y), U.dot(frame.x));
        if (c.kind == WorldCurve::Kind::Circle) {
            g.kind = sketch::Projection::Kind::Ellipse;
            return g;
        }
        const Point2 a = uv(c.a), b = uv(c.b), s0 = cosn > 0 ? a : b, e0 = cosn > 0 ? b : a;
        g.kind = sketch::Projection::Kind::EllipseArc;
        g.sx = s0.x(), g.sy = s0.y(), g.ex = e0.x(), g.ey = e0.y();
        return g;
    }
    g.cx = m.x(), g.cy = m.y(), g.r = c.radius;
    if (c.kind == WorldCurve::Kind::Circle) {
        g.kind = sketch::Projection::Kind::Circle;
        return g;
    }
    const Point2 a = uv(c.a), b = uv(c.b);
    g.kind = sketch::Projection::Kind::Arc;
    const Point2 s0 = cosn > 0 ? a : b, e0 = cosn > 0 ? b : a;
    g.sx = s0.x(), g.sy = s0.y(), g.ex = e0.x(), g.ey = e0.y();
    return g;
}

std::optional<Point3> piercePoint(const std::vector<WorldCurve>& curves, const Plane& frame) {
    std::optional<Point3> best;
    for (const auto& cv : curves)
        for (const auto& p : crossPlane(cv, frame.origin, frame.normal))
            if (!best || (p - frame.origin).norm() < (*best - frame.origin).norm()) best = p;
    return best;
}

namespace {

std::vector<BodyTarget> offPlaneTargets(const Plane& frame, const PartState& state, const kernel::Kernel& k) {
    struct Item {
        double depth;
        int order;
        BodyTarget target;
    };
    std::vector<Item> items;
    auto depthOf = [&](const Point3& p) { return std::abs((p - frame.origin).dot(frame.normal)); };
    auto validBody = [&](int b) { return b >= 0 && b < int(state.bodies.size()); };
    int order = 0;
    for (const auto& ve : state.names.vertices) {
        ++order;
        if (ve.full.empty() || !validBody(ve.body)) continue;
        const Point3 p = kernel::measure(k).vertexPoint(state.bodies[ve.body].shape, ve.vertex);
        const double depth = depthOf(p);
        if (depth <= BODY_TARGET_PLANE_TOL) continue;
        sketch::Projection g;
        g.kind = sketch::Projection::Kind::Point;
        g.px = (p - frame.origin).dot(frame.x), g.py = (p - frame.origin).dot(frame.y);
        items.push_back({depth, order, {ve.full, g}});
    }
    for (const auto& ee : state.names.edges) {
        ++order;
        if (ee.full.empty() || !validBody(ee.body)) continue;
        const kernel::Shape& sh = state.bodies[ee.body].shape;
        double depth = std::numeric_limits<double>::infinity(), far = 0;
        for (int ke : ee.kernelEdges) {
            const auto [v1, v2] = kernel::topology(k).edgeVertices(sh, ke);
            for (const Point3& p : {kernel::measure(k).vertexPoint(sh, v1), kernel::measure(k).vertexPoint(sh, v2), kernel::measure(k).edgeMidpoint(sh, ke)}) {
                const double d = depthOf(p);
                depth = std::min(depth, d), far = std::max(far, d);
            }
        }
        if (ee.kernelEdges.empty()) continue;
        const kernel::CurveInfo ci = kernel::geometry(k).edgeCurve(sh, ee.logical);
        bool inPlane = far <= BODY_TARGET_PLANE_TOL;
        if (ci.kind == kernel::CurveInfo::Kind::Line) inPlane = depthOf(ci.p1) <= BODY_TARGET_PLANE_TOL && depthOf(ci.p2) <= BODY_TARGET_PLANE_TOL;
        else if (ci.kind == kernel::CurveInfo::Kind::Circle)
            inPlane = depthOf(ci.center) <= BODY_TARGET_PLANE_TOL &&
                      std::abs(ci.axis.normalized().dot(frame.normal)) >= 1 - SILHOUETTE_PARALLEL_TOL;
        if (inPlane) continue;
        if (const auto wc = edgeWorldCurve(sh, ee, ee.full, k))
            if (const auto pp = piercePoint({*wc}, frame);
                pp && (wc->kind == WorldCurve::Kind::Circle || ((*pp - wc->a).norm() > BODY_TARGET_PLANE_TOL && (*pp - wc->b).norm() > BODY_TARGET_PLANE_TOL))) {
                sketch::Projection g;
                g.kind = sketch::Projection::Kind::Point;
                g.px = (*pp - frame.origin).dot(frame.x), g.py = (*pp - frame.origin).dot(frame.y);
                items.push_back({0.0, order, {"pierce:" + ee.full, g}});
            }
        const auto c = kernel::projection(k).projectEdge(sh, ee.logical, frame, true);
        if (!c) continue;
        if (auto g = projectionOfCurve(*c)) items.push_back({depth, order, {ee.full, *g}});
    }
    std::vector<size_t> idx(items.size());
    for (size_t i = 0; i < idx.size(); ++i) idx[i] = i;
    std::sort(idx.begin(), idx.end(), [&](size_t a, size_t b) {
        return items[a].depth != items[b].depth ? items[a].depth < items[b].depth : items[a].order < items[b].order;
    });
    std::vector<BodyTarget> out;
    out.reserve(idx.size());
    for (size_t i : idx) out.push_back(items[i].target);
    return out;
}

}

std::vector<BodyTarget> bodyTargets(const Plane& frame, const PartState& state, const kernel::Kernel& k) {
    std::vector<BodyTarget> out;
    for (const auto& [id, se] : state.sketches)
        if (const auto pp = piercePoint(se.curves, frame)) {
            sketch::Projection g;
            g.kind = sketch::Projection::Kind::Point;
            g.px = (*pp - frame.origin).dot(frame.x), g.py = (*pp - frame.origin).dot(frame.y);
            out.push_back({"pierce:" + id, g});
        }
    for (auto& t : offPlaneTargets(frame, state, k)) out.push_back(std::move(t));
    for (const auto& fe : state.names.faces) {
        if (fe.full.empty() || fe.body < 0 || fe.body >= int(state.bodies.size())) continue;
        const kernel::Shape& sh = state.bodies[fe.body].shape;
        for (const char* p : sketch::PROJECTION_SOURCE_PREFIXES) {
            std::string kind(p);
            kind.pop_back();
            if (kind == "pierce") continue;
            if (auto g = bodyTargetGeometry(kind, sh, fe.face, frame, k)) out.push_back({kind + ":" + fe.full, *g, true});
        }
    }
    return out;
}

std::vector<BodyTarget> inPlaneEdgeTargets(const Plane& frame, const PartState& state, const kernel::Kernel& k) {
    std::vector<BodyTarget> out;
    auto depthOf = [&](const Point3& p) { return std::abs((p - frame.origin).dot(frame.normal)); };
    for (const auto& ee : state.names.edges) {
        if (ee.full.empty() || ee.body < 0 || ee.body >= int(state.bodies.size()) || ee.kernelEdges.empty()) continue;
        const kernel::Shape& sh = state.bodies[ee.body].shape;
        double far = 0;
        for (int ke : ee.kernelEdges) {
            const auto [v1, v2] = kernel::topology(k).edgeVertices(sh, ke);
            for (const Point3& p : {kernel::measure(k).vertexPoint(sh, v1), kernel::measure(k).vertexPoint(sh, v2), kernel::measure(k).edgeMidpoint(sh, ke)}) far = std::max(far, depthOf(p));
        }
        const kernel::CurveInfo ci = kernel::geometry(k).edgeCurve(sh, ee.logical);
        bool inPlane = far <= BODY_TARGET_PLANE_TOL;
        if (ci.kind == kernel::CurveInfo::Kind::Line) inPlane = depthOf(ci.p1) <= BODY_TARGET_PLANE_TOL && depthOf(ci.p2) <= BODY_TARGET_PLANE_TOL;
        else if (ci.kind == kernel::CurveInfo::Kind::Circle)
            inPlane = depthOf(ci.center) <= BODY_TARGET_PLANE_TOL &&
                      std::abs(ci.axis.normalized().dot(frame.normal)) >= 1 - SILHOUETTE_PARALLEL_TOL;
        if (!inPlane) continue;
        const auto c = kernel::projection(k).projectEdge(sh, ee.logical, frame);
        if (!c) continue;
        if (auto g = projectionOfCurve(*c); g && g->kind != sketch::Projection::Kind::Point && g->kind != sketch::Projection::Kind::Spline)
            out.push_back({ee.full, *g});
    }
    return out;
}

std::vector<BodyTarget> inPlaneVertexTargets(const Plane& frame, const PartState& state, const kernel::Kernel& k) {
    std::vector<BodyTarget> out;
    for (const auto& ve : state.names.vertices) {
        if (ve.full.empty() || ve.body < 0 || ve.body >= int(state.bodies.size())) continue;
        const Point3 p = kernel::measure(k).vertexPoint(state.bodies[ve.body].shape, ve.vertex);
        if (std::abs((p - frame.origin).dot(frame.normal)) > BODY_TARGET_PLANE_TOL) continue;
        sketch::Projection g;
        g.kind = sketch::Projection::Kind::Point;
        g.px = (p - frame.origin).dot(frame.x), g.py = (p - frame.origin).dot(frame.y);
        out.push_back({ve.full, g});
    }
    return out;
}

namespace detail {
std::string formulaPath(const sketch::SketchData& s, const Error& e) {
    const std::string* id = e.stringParam("id");
    for (size_t k = 0; id && k < s.entities.size(); ++k) {
        if (s.entities[k].id != *id) continue;
        const std::string* field = e.stringParam("field");
        return "/entities/" + std::to_string(k) + (field ? "/formula/" + *field : std::string());
    }
    return {};
}
}

sketch::FormulaContext formulaContext(const PartState& state, const Plane& frame, const expr::VariableTable& vars,
                                      const expr::DocumentUnits& units) {
    sketch::FormulaContext ctx;
    ctx.vars = &vars;
    ctx.units = units;
    ctx.frame = frame;
    ctx.partCurve = [&state](const std::string& id) -> Result<approx::Curve3> {
        auto it = state.curves.find(id);
        if (it == state.curves.end()) return Error("REGEN_INPUT_ERROR").with("curve", id);
        return it->second;
    };
    return ctx;
}

ProjectionResult resolveProjections(const sketch::SketchData& s, const Plane& frame, const PartState& state,
                                    const kernel::Kernel& k) {
    ProjectionResult out;
    std::vector<std::string> lost, ambiguous, cycle;
    auto uv = [&](const Point3& p) { return Point2((p - frame.origin).dot(frame.x), (p - frame.origin).dot(frame.y)); };
    auto sourceState = [&](const std::string& name, const std::string& src) -> const PartState* {
        if (!naming::hasPath(name) || (!state.context && !state.contextError)) return &state;
        if (state.contextError) cycle.push_back(src);
        return state.context.get();
    };
    for (const auto& e : s.entities) {
        if (e.type != sketch::EntityType::Projected) continue;
        if (e.source == "sketch:x" || e.source == "sketch:y") {
            sketch::Projection g;
            g.kind = sketch::Projection::Kind::Line;
            const bool x = e.source == "sketch:x";
            g.x1 = x ? -sketch::SKETCH_AXIS_HALF : 0, g.y1 = x ? 0 : -sketch::SKETCH_AXIS_HALF;
            g.x2 = x ? sketch::SKETCH_AXIS_HALF : 0, g.y2 = x ? 0 : sketch::SKETCH_AXIS_HALF;
            out.projections[e.id] = g;
            continue;
        }
        std::optional<RefAxis> worldAxis;
        if (sketch::isAxisOfSource(e.source)) {
            const std::string ref = sketch::projectionSourceRef(e.source);
            const PartState* S = sourceState(ref, e.source);
            if (!S) {
                if (!state.contextError) lost.push_back(e.source);
                continue;
            }
            const auto pn = naming::parse(naming::splitPath(ref).leaf);
            const bool face = pn && pn->kind == naming::EntityKind::Face;
            auto rr = resolveRef(k, *S, ref, face ? naming::EntityKind::Face : naming::EntityKind::Edge, face ? SplitPolicy::SameSurface : SplitPolicy::None);
            if (rr.fate != naming::RefFate::Resolved) {
                (rr.fate == naming::RefFate::Lost ? lost : ambiguous).push_back(e.source);
                continue;
            }
            referenceWarnings(rr.rr, e.source, out.messages);
            std::optional<kernel::AxisLine> al;
            std::string detail = "edge has no axis";
            if (face) {
                const auto& fe = S->names.faces.at(size_t(rr.entities.front().index));
                const auto si = kernel::geometry(k).faceSurface(S->bodies.at(size_t(fe.body)).shape, fe.face);
                al = kernel::revolutionAxis(si);
                detail = kernel::noAxisDetail(si);
            } else {
                const auto& ee = S->names.edges.at(size_t(rr.entities.front().index));
                al = kernel::circleAxis(kernel::geometry(k).edgeCurve(S->bodies.at(size_t(ee.body)).shape, ee.logical));
            }
            if (!al) {
                out.messages.push_back({true, Error("REGEN_REF_GEOMETRY").with("name", std::string("source")).with("detail", detail).withObject(e.id)});
                continue;
            }
            worldAxis = RefAxis{al->point, al->dir};
        }
        if (sketch::isRefPointSource(e.source)) {
            const auto pt = state.points.find(sketch::refPointFeature(e.source));
            if (pt == state.points.end()) {
                lost.push_back(e.source);
                continue;
            }
            sketch::Projection g;
            const Point2 q = uv(pt->second);
            g.kind = sketch::Projection::Kind::Point;
            g.px = q.x(), g.py = q.y();
            out.projections[e.id] = g;
            continue;
        }
        if (sketch::isRefAxisSource(e.source)) {
            const auto ax = state.axes.find(sketch::refAxisFeature(e.source));
            if (ax == state.axes.end()) {
                lost.push_back(e.source);
                continue;
            }
            worldAxis = ax->second;
        }
        if (worldAxis) {
            sketch::Projection g;
            const Point2 q = uv(worldAxis->point);
            const Point2 w(worldAxis->dir.dot(frame.x), worldAxis->dir.dot(frame.y));
            if (w.norm() <= 1e-6) {
                g.kind = sketch::Projection::Kind::Point;
                g.px = q.x(), g.py = q.y();
            } else {
                const Point2 wn = w.normalized();
                const Point2 m = q - q.dot(wn) * wn;
                g.kind = sketch::Projection::Kind::Line;
                g.x1 = m.x() - sketch::SKETCH_AXIS_HALF * wn.x(), g.y1 = m.y() - sketch::SKETCH_AXIS_HALF * wn.y();
                g.x2 = m.x() + sketch::SKETCH_AXIS_HALF * wn.x(), g.y2 = m.y() + sketch::SKETCH_AXIS_HALF * wn.y();
            }
            out.projections[e.id] = g;
            continue;
        }
        if (e.source.rfind("pierce:", 0) == 0) {
            const std::string ref = e.source.substr(7);
            std::vector<WorldCurve> curves;
            const std::string refLeaf = naming::splitPath(ref).leaf;
            if (!refLeaf.empty() && refLeaf[0] == 'E') {
                const PartState* S = sourceState(ref, e.source);
                if (!S) {
                    if (!state.contextError) lost.push_back(e.source);
                    continue;
                }
                auto rr = resolveRef(k, *S, ref, naming::EntityKind::Edge, SplitPolicy::None);
                if (rr.fate != naming::RefFate::Resolved) {
                    (rr.fate == naming::RefFate::Lost ? lost : ambiguous).push_back(e.source);
                    continue;
                }
                referenceWarnings(rr.rr, e.source, out.messages);
                const auto& ee = S->names.edges.at(rr.entities.front().index);
                const kernel::Shape& sh = S->bodies.at(ee.body).shape;
                if (const auto w = edgeWorldCurve(sh, ee, e.id, k)) {
                    curves.push_back(*w);
                } else {
                    out.messages.push_back({true, Error("REGEN_REF_GEOMETRY").with("name", std::string("source"))
                                                      .with("detail", std::string("unsupported curve")).withObject(e.id)});
                    continue;
                }
            } else {
                auto it = state.sketches.find(ref);
                if (it == state.sketches.end()) {
                    lost.push_back(e.source);
                    continue;
                }
                curves = it->second.curves;
            }
            const std::optional<Point3> best = piercePoint(curves, frame);
            if (!best) {
                out.messages.push_back({true, Error("REGEN_REF_GEOMETRY").with("name", std::string("source"))
                                                  .with("detail", std::string("curve does not cross sketch plane")).withObject(e.id)});
                continue;
            }
            sketch::Projection g;
            g.kind = sketch::Projection::Kind::Point;
            const Point2 q = uv(*best);
            g.px = q.x(), g.py = q.y();
            out.projections[e.id] = g;
            continue;
        }
        if (sketch::isSketchCurveSource(e.source)) {
            const auto [sid, eid] = sketch::sketchCurveRef(e.source);
            const auto it = state.sketches.find(sid);
            const WorldCurve* wc = nullptr;
            if (it != state.sketches.end()) {
                for (const auto* list : {&it->second.curves, &it->second.constructionCurves})
                    for (const auto& c : *list)
                        if (c.id == eid) wc = &c;
                if (const auto pt = it->second.points.find(eid); !wc && pt != it->second.points.end()) {
                    sketch::Projection g;
                    g.kind = sketch::Projection::Kind::Point;
                    const Point2 q = uv(pt->second);
                    g.px = q.x(), g.py = q.y();
                    out.projections[e.id] = g;
                    continue;
                }
            }
            if (!wc) {
                lost.push_back(e.source);
                continue;
            }
            if (const auto g = projectWorldCurve(*wc, frame)) {
                out.projections[e.id] = *g;
            } else {
                out.messages.push_back({true, Error("REGEN_REF_GEOMETRY").with("name", std::string("source"))
                                                  .with("detail", std::string("unsupported curve")).withObject(e.id)});
            }
            continue;
        }
        if (sketch::isSilhouetteSource(e.source) || sketch::isExtremeSource(e.source)) {
            const std::string ref = sketch::projectionSourceRef(e.source);
            const std::string kind = e.source.substr(0, e.source.size() - ref.size() - 1);
            const PartState* S = sourceState(ref, e.source);
            if (!S) {
                if (!state.contextError) lost.push_back(e.source);
                continue;
            }
            auto rr = resolveRef(k, *S, ref, naming::EntityKind::Face, SplitPolicy::All);
            if (rr.fate != naming::RefFate::Resolved) {
                (rr.fate == naming::RefFate::Lost ? lost : ambiguous).push_back(e.source);
                continue;
            }
            if (rr.rr.status == naming::ResolveStatus::Split)
                out.messages.push_back({false, Error("NAMING_REF_SPLIT").with("name", e.source).with("actual", double(rr.entities.size()))});
            referenceWarnings(rr.rr, e.source, out.messages);
            std::optional<sketch::Projection> g;
            for (const auto& ref1 : rr.entities) {
                const auto& fe = S->names.faces.at(ref1.index);
                if ((g = bodyTargetGeometry(kind, S->bodies.at(fe.body).shape, fe.face, frame, k))) break;
            }
            if (!g) {
                out.messages.push_back({true, Error("REGEN_REF_GEOMETRY").with("name", std::string("source"))
                                                  .with("detail", std::string("no silhouette or extreme in the sketch plane")).withObject(e.id)});
                continue;
            }
            out.projections[e.id] = *g;
            continue;
        }
        const std::string leaf = naming::splitPath(e.source).leaf;
        const naming::EntityKind kind = !leaf.empty() && leaf[0] == 'V' ? naming::EntityKind::Vertex : naming::EntityKind::Edge;
        const PartState* S = sourceState(e.source, e.source);
        if (!S) {
            if (!state.contextError) lost.push_back(e.source);
            continue;
        }
        auto rr = resolveRef(k, *S, e.source, kind, SplitPolicy::None);
        if (rr.fate != naming::RefFate::Resolved) {
            (rr.fate == naming::RefFate::Lost ? lost : ambiguous).push_back(e.source);
            continue;
        }
        referenceWarnings(rr.rr, e.source, out.messages);
        sketch::Projection g;
        if (kind == naming::EntityKind::Vertex) {
            const auto& ve = S->names.vertices.at(rr.entities.front().index);
            const Point2 q = uv(kernel::measure(k).vertexPoint(S->bodies.at(ve.body).shape, ve.vertex));
            g.kind = sketch::Projection::Kind::Point, g.px = q.x(), g.py = q.y();
        } else {
            const auto& ee = S->names.edges.at(rr.entities.front().index);
            auto c = kernel::projection(k).projectEdge(S->bodies.at(ee.body).shape, ee.logical, frame, true);
            if (!c) {
                Error err = c.error();
                err.withObject(e.id);
                out.messages.push_back({true, err});
                continue;
            }
            g = *projectionOfCurve(*c);
        }
        out.projections[e.id] = g;
    }
    if (!lost.empty()) out.messages.push_back({true, Error("REGEN_REF_LOST").with("ids", lost)});
    if (!ambiguous.empty()) out.messages.push_back({true, Error("REGEN_REF_AMBIGUOUS").with("ids", ambiguous)});
    if (!cycle.empty()) out.messages.push_back({true, Error("REGEN_CONTEXT_CYCLE").with("ids", cycle)});
    return out;
}

}
