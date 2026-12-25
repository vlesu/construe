// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_geometry/commands.h"

#include "api/theme_host.h"
#include "doc/model.h"

#include "api/errors.h"
#include "base_json/json.h"
#include "doc/types.h"
#include "regen/refs.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "regen/assembly_model.h"
#include "base_geom/approx.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "kernel/operation_params.h"
#include "kernel/projection.h"
#include "kernel/shape.h"
#include "regen/names.h"
#include "kernel/history.h"
#include "sheet/sheet_fwd.h"
#include "sketch/projection.h"
#include "sketch/result.h"
#include "regen/part_model.h"
#include "sketch/curves.h"
#include "sketch/sketch.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_mass.h"
#include "kernel/kernel_measure.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <optional>

namespace construe::api_geometry {

namespace {

struct Picked {
    int body = -1;
    naming::EntityKind kind = naming::EntityKind::Face;
    double length = 0, area = 0;
    std::optional<kernel::SurfaceInfo> surface;
    std::optional<kernel::CurveInfo> curve;
    std::optional<Point3> vertex;
    std::optional<Point3> point;
    std::optional<std::pair<Point3, Vec3>> line;
    std::optional<std::pair<Point3, Vec3>> plane;
    std::optional<Point3> anchor;
    kernel::SubShapeRef sub;
};

Point3 footOnLine(const Point3& p, const std::pair<Point3, Vec3>& l) { return l.first + l.second * (p - l.first).dot(l.second); }
Point3 footOnPlane(const Point3& p, const std::pair<Point3, Vec3>& pl) { return p - pl.second * (p - pl.first).dot(pl.second); }

double distPointLine(const Point3& p, const std::pair<Point3, Vec3>& l) { return (p - l.first).cross(l.second).norm(); }
double distPointPlane(const Point3& p, const std::pair<Point3, Vec3>& pl) { return std::abs((p - pl.first).dot(pl.second)); }
double acuteAngle(const Vec3& a, const Vec3& b) { return std::atan2(a.cross(b).norm(), std::abs(a.dot(b))); }

void finishRoles(Picked& p) {
    if (p.vertex) p.point = p.vertex;
    if (p.curve) {
        if (p.curve->kind == kernel::CurveInfo::Kind::Line) p.line = {{p.curve->p1, (p.curve->p2 - p.curve->p1).normalized()}};
        if (p.curve->kind == kernel::CurveInfo::Kind::Circle) p.point = p.curve->center;
    }
    if (p.surface) {
        if (p.surface->kind == kernel::SurfaceInfo::Kind::Plane) p.plane = {{p.surface->point, p.surface->dir.normalized()}};
        if (p.surface->kind == kernel::SurfaceInfo::Kind::Cylinder) p.line = {{p.surface->point, p.surface->dir.normalized()}};
    }
}

std::optional<Picked> sketchPicked(const doc::Document& d, const std::string& name, const regen::PartState& s) {
    const size_t colon = name.find(':');
    if (colon == std::string::npos) return std::nullopt;
    const std::string sk = name.substr(0, colon), ent = name.substr(colon + 1);
    const doc::FeaturePtr f = d.active().find(sk);
    const auto it = s.sketches.find(sk);
    if (!f || !f->sketchData() || it == s.sketches.end()) return std::nullopt;
    const auto g = sketch::geometryOf(*f->sketchData(), ent, &it->second.result.state);
    if (!g) return std::nullopt;
    const Plane& fr = it->second.frame;
    Picked p;
    using K = sketch::ElementGeometry::Kind;
    if (g->kind == K::Point) {
        p.vertex = fr.toWorld(g->p);
        p.anchor = p.vertex;
        return p;
    }
    kernel::CurveInfo c;
    if (g->kind == K::Line) {
        c.kind = kernel::CurveInfo::Kind::Line;
        c.p1 = fr.toWorld(g->a), c.p2 = fr.toWorld(g->b);
        if ((c.p2 - c.p1).norm() <= MEASURE_COPLANAR_TOL) return std::nullopt;
        p.length = (c.p2 - c.p1).norm();
        p.anchor = (c.p1 + c.p2) / 2;
    } else {
        c.kind = kernel::CurveInfo::Kind::Circle;
        c.center = fr.toWorld(g->c);
        c.axis = fr.normal.normalized();
        c.radius = g->r;
        c.closed = g->kind == K::Circle;
        double sweep = 2 * std::numbers::pi;
        if (!c.closed) {
            const Vec2 u = g->a - g->c, v = g->b - g->c;
            sweep = std::atan2(u.x() * v.y() - u.y() * v.x(), u.dot(v));
            if (sweep <= 0) sweep += 2 * std::numbers::pi;
            c.p1 = fr.toWorld(g->a), c.p2 = fr.toWorld(g->b);
        }
        p.length = c.radius * sweep;
        p.anchor = c.center;
    }
    p.kind = naming::EntityKind::Edge;
    p.curve = c;
    return p;
}

}

Result<std::vector<MeasureItem>> measure(const ThemeHost& host, const std::vector<std::string>& refs, const StateRef& ref) {
    if (refs.empty() || refs.size() > 2) return badArg("refs").with("actual", double(refs.size()));
    auto st = host.state(ref);
    if (!st) return st.error();
    const kernel::Kernel& k = host.kernel();
    const auto document = host.document();
    const regen::PartState& s = **st;
    std::vector<Picked> picks;
    for (const auto& name : refs) {
        Picked p;
        if (const auto dp = sketch::datumPlane(name)) {
            p.plane = {{dp->origin, dp->normal.normalized()}};
            p.anchor = dp->origin;
        } else if (auto rp = s.planes.find(name); rp != s.planes.end()) {
            p.plane = {{rp->second.origin, rp->second.normal.normalized()}};
        } else if (name == "origin") {
            p.vertex = Point3::Zero();
            p.anchor = p.vertex;
        } else if (const auto da = name.rfind("axis:", 0) == 0 ? sketch::datumAxis(name) : std::nullopt) {
            p.line = {{Point3::Zero(), da->normalized()}};
            p.anchor = Point3::Zero();
        } else if (auto ra = s.axes.find(name); ra != s.axes.end()) {
            p.line = {{ra->second.point, ra->second.dir.normalized()}};
            p.anchor = ra->second.point;
        } else if (auto rq = s.points.find(name); rq != s.points.end()) {
            p.vertex = rq->second;
            p.anchor = p.vertex;
        } else if (const auto se = sketchPicked(*document, name, s)) {
            p = *se;
        } else {
            const auto one = regen::resolveOneEntity(k, s, name);
            if (!one) return one.error();
            p.kind = one->kind;
            switch (p.kind) {
                case naming::EntityKind::Face: {
                    const auto& fe = s.names.faces.at(one->index);
                    p.body = fe.body;
                    p.area = fe.measure;
                    p.surface = kernel::geometry(k).faceSurface(s.bodies.at(size_t(fe.body)).shape, fe.face);
                    p.sub = {kernel::SubShapeRef::Kind::Face, fe.face};
                    p.anchor = kernel::measure(k).faceCentroid(s.bodies.at(size_t(fe.body)).shape, fe.face);
                    break;
                }
                case naming::EntityKind::Edge: {
                    const auto& ee = s.names.edges.at(one->index);
                    p.body = ee.body;
                    p.length = ee.measure;
                    p.curve = kernel::geometry(k).edgeCurve(s.bodies.at(size_t(ee.body)).shape, ee.logical);
                    p.sub = {kernel::SubShapeRef::Kind::Edge, ee.logical};
                    p.anchor = kernel::measure(k).edgeCentroid(s.bodies.at(size_t(ee.body)).shape, ee.logical);
                    break;
                }
                case naming::EntityKind::Vertex: {
                    const auto& ve = s.names.vertices.at(one->index);
                    p.body = ve.body;
                    p.vertex = kernel::measure(k).vertexPoint(s.bodies.at(size_t(ve.body)).shape, ve.vertex);
                    p.sub = {kernel::SubShapeRef::Kind::Vertex, ve.vertex};
                    p.anchor = p.vertex;
                    break;
                }
            }
        }
        finishRoles(p);
        picks.push_back(std::move(p));
    }
    std::vector<MeasureItem> out;
    std::string of;
    auto add = [&](const char* kind, double v, std::optional<Point3> pt = std::nullopt) {
        MeasureItem m;
        m.kind = kind, m.value = v, m.point = pt, m.of = of;
        out.push_back(std::move(m));
    };
    auto bodyName = [&](int body) { return "body:" + s.bodies.at(size_t(body)).id; };
    if (picks.size() == 1) {
        const Picked& p = picks[0];
        of = refs[0];
        if (p.vertex) add("point", 0, *p.vertex);
        if (p.curve) {
            add("length", p.length);
            if (p.curve->kind == kernel::CurveInfo::Kind::Circle) {
                if (p.curve->closed) add("diameter", 2 * p.curve->radius);
                else add("radius", p.curve->radius);
            }
        }
        if (p.surface) {
            add("area", p.area);
            if (p.surface->kind == kernel::SurfaceInfo::Kind::Cylinder) add("diameter", 2 * p.surface->radius);
        }
        if (p.body >= 0) {
            of = bodyName(p.body);
            const auto mp = kernel::mass(k).massProperties(s.bodies.at(size_t(p.body)).shape);
            add("volume", mp.volume);
            if (const auto& el = document->active(); el.material()) add("mass", (*el.material())["density"].get<double>() * mp.volume * 1e-9);
            add("centroid", 0, mp.centroid);
        }
        return out;
    }
    const Picked &a = picks[0], &b = picks[1];
    of = refs[0] + ", " + refs[1];
    const auto parallel = [](const Vec3& u, const Vec3& v) { return u.cross(v).norm() <= MEASURE_PARALLEL_TOL; };
    auto addSpan = [&](double v, const Point3& from, const Point3& to, bool swap) {
        add("distance", v);
        out.back().span = swap ? std::array<Point3, 2>{to, from} : std::array<Point3, 2>{from, to};
    };
    auto onLine = [](const Picked& p) { return footOnLine(p.anchor.value_or(p.line->first), *p.line); };
    auto onPlane = [](const Picked& p) { return footOnPlane(p.anchor.value_or(p.plane->first), *p.plane); };
    const bool curvedFaces = a.body >= 0 && b.body >= 0 && a.kind == naming::EntityKind::Face && b.kind == naming::EntityKind::Face &&
                             a.surface && b.surface &&
                             (a.surface->kind != kernel::SurfaceInfo::Kind::Plane || b.surface->kind != kernel::SurfaceInfo::Kind::Plane);
    if (curvedFaces) {
        const auto d = kernel::measure(k).shapeDistance(s.bodies.at(size_t(a.body)).shape, a.sub, s.bodies.at(size_t(b.body)).shape, b.sub);
        if (std::isfinite(d.distance) && d.distance > MEASURE_COPLANAR_TOL) addSpan(d.distance, d.pa, d.pb, false);
        if (a.line && b.line && !parallel(a.line->second, b.line->second)) add("angle", acuteAngle(a.line->second, b.line->second));
        else if (a.plane && b.plane && !parallel(a.plane->second, b.plane->second)) add("angle", acuteAngle(a.plane->second, b.plane->second));
        else if (((a.line && b.plane) || (a.plane && b.line)) &&
                 std::abs((a.line ? a.line->second : b.line->second).dot(a.plane ? a.plane->second : b.plane->second)) > MEASURE_PARALLEL_TOL)
            add("angle", std::numbers::pi / 2 - acuteAngle(a.line ? a.line->second : b.line->second, a.plane ? a.plane->second : b.plane->second));
    } else if (a.point && b.point) {
        addSpan((*a.point - *b.point).norm(), *a.point, *b.point, false);
    } else if ((a.point && b.line) || (a.line && b.point)) {
        const Point3& p = a.point ? *a.point : *b.point;
        const auto& l = a.point ? *b.line : *a.line;
        addSpan(distPointLine(p, l), p, footOnLine(p, l), !a.point);
    } else if ((a.point && b.plane) || (a.plane && b.point)) {
        const Point3& p = a.point ? *a.point : *b.point;
        const auto& pl = a.point ? *b.plane : *a.plane;
        addSpan(distPointPlane(p, pl), p, footOnPlane(p, pl), !a.point);
    } else if (a.line && b.line) {
        const Vec3 n = a.line->second.cross(b.line->second);
        if (parallel(a.line->second, b.line->second)) {
            const Point3 p = onLine(a);
            addSpan(distPointLine(a.line->first, *b.line), p, footOnLine(p, *b.line), false);
        } else {
            add("angle", acuteAngle(a.line->second, b.line->second));
            const double d = std::abs((b.line->first - a.line->first).dot(n.normalized()));
            if (d > MEASURE_COPLANAR_TOL) {
                const Vec3 u = a.line->second, v = b.line->second, w = a.line->first - b.line->first;
                const double uv = u.dot(v), den = 1 - uv * uv;
                const double sa = (uv * v.dot(w) - u.dot(w)) / den, sb = (v.dot(w) - uv * u.dot(w)) / den;
                addSpan(d, a.line->first + u * sa, b.line->first + v * sb, false);
            }
        }
    } else if (a.plane && b.plane) {
        if (parallel(a.plane->second, b.plane->second)) {
            const Point3 p = onPlane(a);
            addSpan(distPointPlane(a.plane->first, *b.plane), p, footOnPlane(p, *b.plane), false);
        } else {
            add("angle", acuteAngle(a.plane->second, b.plane->second));
        }
    } else if ((a.line && b.plane) || (a.plane && b.line)) {
        const Picked& lp = a.line ? a : b;
        const auto& l = *lp.line;
        const auto& pl = a.plane ? *a.plane : *b.plane;
        if (std::abs(l.second.dot(pl.second)) <= MEASURE_PARALLEL_TOL) {
            const Point3 p = onLine(lp);
            addSpan(distPointPlane(l.first, pl), p, footOnPlane(p, pl), !a.line);
        } else {
            add("angle", std::numbers::pi / 2 - acuteAngle(l.second, pl.second));
        }
    }
    if (a.body >= 0 && b.body >= 0 && a.body != b.body) {
        const auto d = kernel::measure(k).shapeDistance(s.bodies.at(size_t(a.body)).shape, {}, s.bodies.at(size_t(b.body)).shape, {});
        of = bodyName(a.body) + ", " + bodyName(b.body);
        if (d.overlap) {
            add("bodyIntersect", 0);
        } else if (std::isfinite(d.distance)) {
            add("bodyDistance", d.distance);
            out.back().span = std::array<Point3, 2>{d.pa, d.pb};
        }
    }
    return out;
}

}
