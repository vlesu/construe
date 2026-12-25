// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api/session_state.h"

#include "base_ids/ids.h"
#include "base_geom/spline.h"
#include "kernel/algorithms.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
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

#include <algorithm>
#include <cmath>
#include <numbers>
#include <initializer_list>
#include <set>

namespace construe::api {

namespace {

using Polylines = std::vector<std::vector<Point3>>;

std::vector<std::string> idsOf(const Error& e, std::initializer_list<const char*> keys) {
    std::vector<std::string> out;
    for (const char* k : keys) {
        auto it = e.params.find(k);
        if (it == e.params.end()) continue;
        if (const auto* s = std::get_if<std::string>(&it->second)) out.push_back(*s);
        else if (const auto* v = std::get_if<std::vector<std::string>>(&it->second)) out.insert(out.end(), v->begin(), v->end());
    }
    return out;
}

std::vector<Point3> arcPoints(const Point3& c, const Vec3& u, const Vec3& v, double r, double a0, double a1) {
    const int n = std::max(2, int(std::ceil(ERROR_PLACE_ARC_STEPS * std::abs(a1 - a0) / (2 * std::numbers::pi))));
    std::vector<Point3> out;
    for (int i = 0; i <= n; ++i) {
        const double a = a0 + (a1 - a0) * i / n;
        out.push_back(c + r * (std::cos(a) * u + std::sin(a) * v));
    }
    return out;
}

std::vector<Point3> entityPolyline(const sketch::SketchData& sd, const SketchState& st, const sketch::Entity& e) {
    const auto& P = st.result.state.points;
    const Plane& fr = st.frame;
    auto W = [&](const Point2& q) { return fr.toWorld(q); };
    auto pt = [&](const std::string& id) -> std::optional<Point2> {
        auto it = P.find(id);
        if (it == P.end()) return std::nullopt;
        return it->second;
    };
    auto arc2 = [&](const Point2& c, double r, double a0, double a1) {
        std::vector<Point3> out;
        const int n = std::max(2, int(std::ceil(ERROR_PLACE_ARC_STEPS * std::abs(a1 - a0) / (2 * std::numbers::pi))));
        for (int i = 0; i <= n; ++i) {
            const double a = a0 + (a1 - a0) * i / n;
            out.push_back(W(c + Point2(r * std::cos(a), r * std::sin(a))));
        }
        return out;
    };
    using T = sketch::EntityType;
    switch (e.type) {
        case T::Point:
            if (auto p = pt(e.id)) return {W(*p)};
            return {};
        case T::Line: {
            auto a = pt(e.p1), b = pt(e.p2);
            if (a && b) return {W(*a), W(*b)};
            return {};
        }
        case T::Circle: {
            auto c = pt(e.center);
            if (!c) return {};
            double r = e.r;
            if (auto it = st.result.state.radii.find(e.id); it != st.result.state.radii.end()) r = it->second;
            return arc2(*c, r, 0, 2 * std::numbers::pi);
        }
        case T::Arc: {
            auto c = pt(e.center), s = pt(e.start), en = pt(e.end);
            if (!c || !s || !en) return {};
            const Point2 s0 = *s - *c, s1 = *en - *c;
            const double a0 = std::atan2(s0.y(), s0.x());
            double a1 = std::atan2(s1.y(), s1.x());
            if (a1 <= a0) a1 += 2 * std::numbers::pi;
            return arc2(*c, s0.norm(), a0, a1);
        }
        case T::Ellipse:
        case T::EllipseArc: {
            auto c = pt(e.center);
            if (!c) return {};
            double rx = e.rx, ry = e.ry, ang = e.angle;
            if (auto it = st.result.state.ellipses.find(e.id); it != st.result.state.ellipses.end())
                rx = it->second.rx, ry = it->second.ry, ang = it->second.angle;
            const Point2 ux(std::cos(ang), std::sin(ang)), uy(-std::sin(ang), std::cos(ang));
            double t0 = 0, t1 = 2 * std::numbers::pi;
            if (e.type == T::EllipseArc) {
                auto s = pt(e.start), en = pt(e.end);
                if (!s || !en || rx <= 0 || ry <= 0) return {};
                auto param = [&](const Point2& q) {
                    const Point2 d = q - *c;
                    return std::atan2(d.dot(uy) / ry, d.dot(ux) / rx);
                };
                t0 = param(*s);
                t1 = param(*en);
                if (t1 <= t0) t1 += 2 * std::numbers::pi;
            }
            std::vector<Point3> out;
            for (int i = 0; i <= ERROR_PLACE_ARC_STEPS; ++i) {
                const double t = t0 + (t1 - t0) * i / ERROR_PLACE_ARC_STEPS;
                out.push_back(W(*c + rx * std::cos(t) * ux + ry * std::sin(t) * uy));
            }
            return out;
        }
        case T::Bezier:
        case T::BSpline: {
            const spline::Flat f = spline::expand(sketch::splineCurve(e, st.result.state, &sd));
            if (!(f.b > f.a)) return {};
            std::vector<Point3> out;
            for (int i = 0; i <= ERROR_PLACE_ARC_STEPS; ++i) out.push_back(W(spline::eval(f, f.a + (f.b - f.a) * i / ERROR_PLACE_ARC_STEPS)));
            return out;
        }
        case T::Projected: {
            auto it = st.projections.find(e.id);
            if (it == st.projections.end()) return {};
            const auto& pj = it->second;
            using K = sketch::Projection::Kind;
            switch (pj.kind) {
                case K::Point: return {W(Point2(pj.px, pj.py))};
                case K::Line: return {W(Point2(pj.x1, pj.y1)), W(Point2(pj.x2, pj.y2))};
                case K::Circle: return arc2(Point2(pj.cx, pj.cy), pj.r, 0, 2 * std::numbers::pi);
                case K::Arc: {
                    const double a0 = std::atan2(pj.sy - pj.cy, pj.sx - pj.cx);
                    double a1 = std::atan2(pj.ey - pj.cy, pj.ex - pj.cx);
                    if (a1 <= a0) a1 += 2 * std::numbers::pi;
                    return arc2(Point2(pj.cx, pj.cy), pj.r, a0, a1);
                }
                case K::Ellipse:
                case K::EllipseArc:
                case K::Spline: {
                    std::vector<Point3> out;
                    for (const Point2& q : sketch::projectionPoints(pj, ERROR_PLACE_ARC_STEPS)) out.push_back(W(q));
                    return out;
                }
            }
            return {};
        }
        case T::Text: return {};
    }
    return {};
}

void collectStrings(const Json& j, std::vector<std::string>& out) {
    if (j.is_string()) out.push_back(j.get<std::string>());
    else if (j.is_array() || j.is_object())
        for (const auto& v : j) collectStrings(v, out);
}

std::string featureSubPath(const std::string& path) {
    const std::string key = "/features/";
    const auto at = path.find(key);
    if (at == std::string::npos) return path;
    const auto slash = path.find('/', at + key.size());
    return slash == std::string::npos ? std::string() : path.substr(slash);
}

void shapeEdges(const kernel::Kernel& k, const kernel::Shape& s, Polylines& out) {
    if (s.null()) return;
    const auto topo = kernel::canonicalTopology(k, s);
    for (size_t i = 0; i < topo.logicalEdges.size(); ++i) {
        kernel::CurveSet q;
        q.edge = int(i);
        if (auto r = kernel::geometry(k).curvePoints(s, q, ERROR_PLACE_DEFLECTION))
            for (auto& l : *r)
                if (!l.empty()) out.push_back(std::move(l));
    }
}

}

ErrorPlace SessionState::errorPlaceOf(const std::string& featureId) const {
    ErrorPlace p;
    const doc::Document& d = doc();
    const int idx = d.active().indexOf(featureId);
    if (idx < 0) return p;
    p.input = idx == 0 ? StateRef::initial() : StateRef::after(d.active().features()[size_t(idx - 1)]->id());
    const doc::Feature& f = *d.active().features()[size_t(idx)];
    if (f.sketchData()) p.sketch = featureId;
    else {
        p.definition = doc::featureToJsonValue(f);
        const Json& j = p.definition;
        if (j.is_object() && j.contains("sketch") && j["sketch"].is_string()) p.sketch = j["sketch"].get<std::string>();
    }
    p.tool = StateRef::after(featureId);
    p.toolFeature = featureId;
    return p;
}

std::vector<std::vector<Point3>> SessionState::errorPlace(const Error& e, const ErrorPlace& place) const {
    Polylines out;
    const std::string& c = e.code;
    if (c == "SKETCH_CONFLICT" || c == "SKETCH_REDUNDANT") return out;
    const doc::Document& d = doc();
    std::vector<std::string> sketches;
    auto addSketch = [&](const std::string& id) {
        if (id.empty() || std::find(sketches.begin(), sketches.end(), id) != sketches.end()) return;
        if (const auto f = d.active().find(id); f && f->sketchData()) sketches.push_back(id);
    };
    addSketch(place.sketch);
    std::vector<std::string> defStrings;
    collectStrings(place.definition, defStrings);
    for (const auto& sId : defStrings) addSketch(sId);
    auto placeNames = [&](const std::vector<std::string>& names, const std::vector<std::string>& order) -> std::string {
        std::vector<std::string> rest;
        if (auto st = stateOf(place.input); st && *st) {
            const regen::PartState& s = **st;
            std::set<int> seen;
            auto edge = [&](int index) {
                if (!seen.insert(index).second) return;
                const auto& ee = s.names.edges.at(size_t(index));
                if (ee.body < 0 || size_t(ee.body) >= s.bodies.size()) return;
                kernel::CurveSet q;
                q.edge = ee.logical;
                if (auto r = kernel::geometry(k_).curvePoints(s.bodies[size_t(ee.body)].shape, q, ERROR_PLACE_DEFLECTION))
                    for (auto& l : *r)
                        if (!l.empty()) out.push_back(std::move(l));
            };
            for (const auto& name : names) {
                bool hit = false;
                for (const auto kind : {naming::EntityKind::Edge, naming::EntityKind::Face}) {
                    const auto rr = regen::resolveName(k_, s, name, kind);
                    for (const auto& ent : rr.entities) {
                        if (ent.kind != kind) continue;
                        hit = true;
                        if (kind == naming::EntityKind::Edge) edge(ent.index);
                        else
                            for (size_t i = 0; i < s.names.edges.size(); ++i)
                                if (s.names.edges[i].f1 == ent.index || s.names.edges[i].f2 == ent.index) edge(int(i));
                    }
                }
                if (!hit) rest.push_back(name);
            }
        } else {
            rest = names;
        }
        if (rest.empty()) return {};
        std::set<std::string> wanted;
        for (std::string id : rest) {
            if (auto at = id.find('@'); at != std::string::npos) id.resize(at);
            wanted.insert(id);
        }
        for (const auto& skId : order) {
            const auto f = d.active().find(skId);
            if (!f || !f->sketchData()) continue;
            const auto& ents = f->sketchData()->entities;
            if (std::none_of(ents.begin(), ents.end(), [&](const sketch::Entity& en) { return wanted.count(en.id) > 0; })) continue;
            if (auto st = sketchState(skId))
                for (const auto& en : ents)
                    if (wanted.count(en.id)) {
                        auto l = entityPolyline(*f->sketchData(), *st, en);
                        if (!l.empty()) out.push_back(std::move(l));
                    }
            return skId;
        }
        return {};
    };
    std::vector<std::string> ids = idsOf(e, {"ids", "containerIds"});
    if (!ids.empty()) {
        std::vector<std::string> order;
        if (const std::string* own = e.stringParam("id"))
            if (std::find(sketches.begin(), sketches.end(), *own) != sketches.end()) order.push_back(*own);
        for (const auto& sk : sketches)
            if (std::find(order.begin(), order.end(), sk) == order.end()) order.push_back(sk);
        placeNames(ids, order);
        if (!out.empty()) return out;
    }
    if (c == "REGEN_NO_EFFECT") {
        if (!place.tool) return out;
        auto st = stateOf(*place.tool);
        if (!st || !*st) return out;
        const regen::PartState& s = **st;
        if (place.tool->kind == StateRef::Kind::PreviewTool) {
            for (const auto& b : s.bodies) shapeEdges(k_, b.shape, out);
        } else if (auto it = s.tools.find(place.toolFeature); it != s.tools.end()) {
            shapeEdges(k_, it->second.shape, out);
        }
        return out;
    }
    if (c == "SOL_CUT_MISSED") {
        const auto x = e.numberParam("x"), y = e.numberParam("y"), z = e.numberParam("z");
        const auto dx = e.numberParam("dx"), dy = e.numberParam("dy"), dz = e.numberParam("dz");
        const auto r = e.numberParam("r"), z0 = e.numberParam("z0"), z1 = e.numberParam("z1");
        if (!x || !y || !z || !dx || !dy || !dz || !r || !z0 || !z1) return out;
        Vec3 a(*dx, *dy, *dz);
        if (a.norm() < 1e-12) return out;
        a.normalize();
        const Vec3 ref = std::abs(a.x()) < 0.9 ? Vec3(Vec3::UnitX()) : Vec3(Vec3::UnitY());
        const Vec3 u = ref.cross(a).normalized();
        const Vec3 v = a.cross(u);
        const Point3 o(*x, *y, *z);
        const Point3 c0 = o + *z0 * a, c1 = o + *z1 * a;
        if (*r > 0) {
            out.push_back(arcPoints(c0, u, v, *r, 0, 2 * std::numbers::pi));
            if (std::abs(*z1 - *z0) > 1e-9) out.push_back(arcPoints(c1, u, v, *r, 0, 2 * std::numbers::pi));
        }
        out.push_back({c0, c1});
        return out;
    }
    const std::string sub = e.path ? featureSubPath(*e.path) : std::string();
    if (sub.empty() || !place.definition.is_object()) return out;
    std::vector<std::string> fieldStrings;
    try {
        const Json::json_pointer ptr(sub);
        if (!place.definition.contains(ptr)) return out;
        collectStrings(place.definition.at(ptr), fieldStrings);
    } catch (const std::exception&) {
        return out;
    }
    std::vector<std::string> named;
    for (const auto& sId : fieldStrings)
        if (std::find(sketches.begin(), sketches.end(), sId) != sketches.end() && std::find(named.begin(), named.end(), sId) == named.end())
            named.push_back(sId);
    std::vector<std::string> order = named;
    for (const auto& sk : sketches)
        if (std::find(order.begin(), order.end(), sk) == order.end()) order.push_back(sk);
    const std::string used = placeNames(fieldStrings, order);
    for (const auto& sId : named) {
        if (sId == used) continue;
        const auto f = d.active().find(sId);
        if (auto st = sketchState(sId))
            for (const auto& en : f->sketchData()->entities) {
                if (en.construction || en.type == sketch::EntityType::Point) continue;
                auto l = entityPolyline(*f->sketchData(), *st, en);
                if (!l.empty()) out.push_back(std::move(l));
            }
    }
    return out;
}

}
