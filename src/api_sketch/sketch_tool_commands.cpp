// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_sketch/sketch_tools.h"
#include <cmath>
#include "sketch/spline_edit.h"
#include <numbers>
#include <Eigen/Eigenvalues>

#include "regen/part_queries.h"
#include "sketch/trim.h"

#include "api/errors.h"
#include "api_sketch/sketch_feature.h"
#include "api_sketch/sketch_commands.h"
#include "api/sketch_groups.h"
#include "api_sketch/sketch_ops.h"
#include "sketch/curves.h"
#include "sketch/corner_fillet.h"
#include "sketch/transfer.h"

#include "base_ids/ids.h"
#include "base_util/strings.h"
#include "base_util/number_format.h"
#include "doc/schema.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <numbers>
#include <regex>
#include <set>
#include <sstream>

namespace construe::api {

namespace {

bool writesCoordinates(sketch::SketchStatus s) {
    return s == sketch::SketchStatus::UnderConstrained || s == sketch::SketchStatus::FullyConstrained ||
           s == sketch::SketchStatus::OverConstrainedRedundant;
}

sketch::SketchData unlinkGroupsOf(sketch::SketchData sd, const std::vector<std::string>& curves) {
    for (const auto& id : curves)
        if (const auto* g = sd.groupOfMember(id)) {
            const std::string gid = g->id;
            sd = sketch::removeGroup(std::move(sd), gid, true);
        }
    return sd;
}

}

namespace {

struct Corner {
    std::string p, q, l1, l2;
    std::vector<std::string> coincident;
    std::vector<std::string> attached;
    std::string far1, far2;
    Point2 v, u1, u2, o1, o2;
    double len1 = 0, len2 = 0, theta = 0;
    sketch::CornerSide side1, side2;
    bool spline1 = false, spline2 = false;
};

sketch::CornerSide cornerSide(const sketch::SketchData& sd, const sketch::Entity& e, const std::string& end, const Point2& v,
                              const Point2& far) {
    sketch::CornerSide side;
    side.v = v, side.far = far;
    if (sketch::isSplineType(e.type)) {
        side.spline = true;
        side.f = spline::expand(sketch::splineCurve(e, {}, &sd));
        side.fromStart = e.poles.front() == end;
    }
    return side;
}

Result<Corner> cornerAt(const sketch::SketchData& sd, const std::string& point) {
    Corner c;
    auto bad = [&](const std::string& detail) { return badArg("point").with("detail", detail); };
    const auto f = sketchops::findCorner(sd, point);
    if (!f.problem.empty()) return bad(f.problem).with("count", double(f.lines));
    c.p = f.p, c.q = f.q, c.l1 = f.l1, c.l2 = f.l2;
    const std::set<std::string> cluster(f.cluster.begin(), f.cluster.end());
    for (const auto& k : sd.constraints) {
        if (k.type != "coincident" || k.refs.size() != 2 || !cluster.count(k.refs[0]) || !cluster.count(k.refs[1])) continue;
        const bool hasP = k.refs[0] == c.p || k.refs[1] == c.p, hasQ = k.refs[0] == c.q || k.refs[1] == c.q;
        if (!hasP && !hasQ) continue;
        c.coincident.push_back(k.id);
        for (const auto& r : k.refs)
            if (r != c.p && r != c.q && std::find(c.attached.begin(), c.attached.end(), r) == c.attached.end()) c.attached.push_back(r);
    }
    const auto* l1 = sd.findEntity(c.l1);
    const auto* l2 = sd.findEntity(c.l2);
    auto pos = [&](const std::string& id) { return sketch::pointPos(sd, id).value_or(Point2::Zero()); };
    c.v = pos(c.p);
    auto farEnd = [](const sketch::Entity& e, const std::string& end) {
        if (sketch::isSplineType(e.type)) return e.poles.front() == end ? e.poles.back() : e.poles.front();
        return e.p1 == end ? e.p2 : e.p1;
    };
    c.far1 = farEnd(*l1, c.p), c.far2 = farEnd(*l2, c.q);
    c.spline1 = f.splines.count(c.l1) > 0, c.spline2 = f.splines.count(c.l2) > 0;
    const Point2 o1 = pos(c.far1), o2 = pos(c.far2);
    c.o1 = o1, c.o2 = o2;
    c.len1 = (o1 - c.v).norm(), c.len2 = (o2 - pos(c.q)).norm();
    if (c.len1 <= 0 || c.len2 <= 0) return bad("degenerate");
    c.side1 = cornerSide(sd, *l1, c.p, c.v, o1), c.side2 = cornerSide(sd, *l2, c.q, pos(c.q), o2);
    c.u1 = c.side1.dir(0), c.u2 = c.side2.dir(0);
    if (c.u1.norm() <= 0 || c.u2.norm() <= 0) return bad("degenerate");
    c.theta = std::acos(std::clamp(c.u1.dot(c.u2), -1.0, 1.0));
    if (c.theta < 1e-6 || std::numbers::pi - c.theta < 1e-6) return bad("parallel");
    return c;
}

}

namespace {
std::string measuredValueText(double v, bool angle, const expr::DocumentUnits& u) {
    expr::Quantity q{v, angle ? expr::ANGLE : expr::LENGTH};
    std::string t = expr::format(q, u, 6);
    const std::string deg = "°";
    if (t.size() >= deg.size() && t.compare(t.size() - deg.size(), deg.size(), deg) == 0) t = t.substr(0, t.size() - deg.size()) + " deg";
    return t;
}
}

namespace {
Json weakItem(const sketch::Constraint& w, const SketchState& st, const std::function<std::string(double, bool)>& valueText) {
    Json item{{"type", w.type}, {"refs", w.refs}};
    if (w.branch && w.branch->kind == sketch::Branch::Kind::Angle)
        item["branch"] = Json{{"sign", w.branch->sign}, {"supplementary", w.branch->supplementary}};
    if (sketch::isDimensionType(w.type)) {
        const auto it = st.result.reference.find(w.id);
        item["value"] = valueText(it != st.result.reference.end() ? it->second : 0.0, sketch::isAngleDimension(w.type));
        item["driving"] = true;
    }
    return item;
}
Json weakItem(const sketch::Constraint& w, const SketchState& st, const expr::DocumentUnits& units) {
    return weakItem(w, st, [&](double v, bool angle) { return measuredValueText(v, angle, units); });
}
}

namespace {
Json bindWeakBases(const Json& batch, const SketchState& st) {
    Json out = Json::array();
    std::map<std::string, std::string> temp;
    for (const auto& it : batch)
        for (const auto& r : it["refs"])
            if (const auto b = st.weakBases.find(r.get<std::string>()); b != st.weakBases.end() && !temp.count(b->first)) {
                const std::string tid = "t" + std::to_string(900001 + temp.size());
                temp[b->first] = tid;
                out.push_back(Json{{"id", tid}, {"type", "projected"}, {"source", b->second}, {"construction", true}});
            }
    for (Json it : batch) {
        for (auto& r : it["refs"])
            if (const auto m = temp.find(r.get<std::string>()); m != temp.end()) r = m->second;
        out.push_back(std::move(it));
    }
    return out;
}
}

namespace {

bool sameConstraint(const sketch::Constraint& a, const sketch::Constraint& b) {
    if (a.type != b.type || a.refs.size() != b.refs.size()) return false;
    std::multiset<std::string> ra(a.refs.begin(), a.refs.end()), rb(b.refs.begin(), b.refs.end());
    return ra == rb;
}

constexpr double DUPLICATE_TOL = 1e-6;

std::optional<std::map<std::string, std::string>> duplicatePoints(const sketch::Entity& a, const sketch::Entity& b,
                                                                  const sketch::SolvedState& st, double tol) {
    auto P = [&](const std::string& id) {
        const auto it = st.points.find(id);
        return it != st.points.end() ? it->second : Point2(1e300, 1e300);
    };
    auto near = [&](const std::string& x, const std::string& y) { return (P(x) - P(y)).norm() <= tol; };
    auto R = [&](const sketch::Entity& e) {
        const auto it = st.radii.find(e.id);
        return it != st.radii.end() ? it->second : e.r;
    };
    using T = sketch::EntityType;
    if (a.type != b.type) return std::nullopt;
    switch (a.type) {
        case T::Line:
            if (near(a.p1, b.p1) && near(a.p2, b.p2)) return std::map<std::string, std::string>{{a.p1, b.p1}, {a.p2, b.p2}};
            if (near(a.p1, b.p2) && near(a.p2, b.p1)) return std::map<std::string, std::string>{{a.p1, b.p2}, {a.p2, b.p1}};
            return std::nullopt;
        case T::Circle:
            if (near(a.center, b.center) && std::abs(R(a) - R(b)) <= tol) return std::map<std::string, std::string>{{a.center, b.center}};
            return std::nullopt;
        case T::Arc:
            if (near(a.center, b.center) && near(a.start, b.start) && near(a.end, b.end))
                return std::map<std::string, std::string>{{a.center, b.center}, {a.start, b.start}, {a.end, b.end}};
            return std::nullopt;
        case T::Ellipse: {
            const auto ea = st.ellipses.find(a.id), eb = st.ellipses.find(b.id);
            if (ea == st.ellipses.end() || eb == st.ellipses.end() || !near(a.center, b.center)) return std::nullopt;
            const auto& x = ea->second;
            const auto& y = eb->second;
            if (std::abs(x.rx - y.rx) > tol || std::abs(x.ry - y.ry) > tol || std::abs(std::sin(x.angle - y.angle)) * x.rx > tol) return std::nullopt;
            return std::map<std::string, std::string>{{a.center, b.center}};
        }
        default: return std::nullopt;
    }
}

double curveSize(const sketch::Entity& e, const sketch::SolvedState& st) {
    auto P = [&](const std::string& id) {
        const auto it = st.points.find(id);
        return it != st.points.end() ? it->second : Point2(0, 0);
    };
    if (e.type == sketch::EntityType::Line) return (P(e.p2) - P(e.p1)).norm();
    if (e.type == sketch::EntityType::Arc) return (P(e.start) - P(e.center)).norm();
    if (const auto it = st.radii.find(e.id); it != st.radii.end()) return it->second;
    if (const auto it = st.ellipses.find(e.id); it != st.ellipses.end()) return std::max(it->second.rx, it->second.ry);
    return 1;
}

}

namespace {

std::optional<sketch::FormulaDef> formulaFromJson(const Json& j) {
    if (!j.is_object()) return std::nullopt;
    sketch::FormulaDef f;
    for (const auto& [k, v] : j.items()) {
        if (!v.is_string()) return std::nullopt;
        const std::string t = v.get<std::string>();
        if (k == "curve") f.curve = t;
        else if (k == "param") f.param = t;
        else if (k == "from") f.from = t;
        else if (k == "to") f.to = t;
        else if (k == "x") f.x = t;
        else if (k == "y") f.y = t;
        else if (k == "tolerance") f.tolerance = t;
        else return std::nullopt;
    }
    const bool byCurve = !f.curve.empty();
    if (byCurve && j.size() != 1) return std::nullopt;
    if (!byCurve && (f.from.empty() || f.to.empty() || f.x.empty() || f.y.empty() || f.param.empty())) return std::nullopt;
    return f;
}

}

namespace {

bool isIncidence(const std::string& t) {
    return t == "coincident" || t == "pointOnObject" || t == "midpoint" || t == "concentric";
}

constexpr double YIELD_INCIDENCE_TOL = 1e-6;

}

Result<std::map<std::string, std::string>> SketchToolsApi::sketchFillet(const std::string& point, const std::string& radius) {
    return sketchCorner(point, radius, "", false, true);
}

Result<std::map<std::string, std::string>> SketchToolsApi::sketchChamfer(const std::string& point, const std::string& d1,
                                                                  const std::string& second, bool secondIsAngle) {
    return sketchCorner(point, d1, second, secondIsAngle, false);
}

Result<std::vector<std::string>> SketchToolsApi::sketchFullyDefineWith(const FullyDefineLayout& layout,
                                                                      const std::function<std::string(double, bool)>& valueText,
                                                                      bool splines) {
    return self().fullyDefineWith(layout, valueText, splines);
}

Result<std::vector<std::string>> SketchToolsApi::sketchFullyDefine(const FullyDefineLayout& layout, bool splines) {
    const expr::DocumentUnits units = regen::documentUnits(self().doc());
    return self().fullyDefineWith(layout, [units](double v, bool angle) { return measuredValueText(v, angle, units); }, splines);
}

Result<std::string> SketchToolsApi::sketchStrengthen(const std::string& weakId, const std::optional<std::string>& value,
                                              const std::optional<Point2>& label) {
    if (!self().ctx_) return apiError("API_NO_SKETCH_CONTEXT");
    if (auto s = self().checkNoDrag(); !s) return s.error();
    auto st = self().sketchState(*self().ctx_);
    if (!st) return st.error();
    const auto w = std::find_if(st->weak.begin(), st->weak.end(), [&](const sketch::Constraint& c) { return c.id == weakId; });
    if (w == st->weak.end()) return notFound(weakId);
    Json item = weakItem(*w, *st, regen::documentUnits(self().doc()));
    item["id"] = "t1";
    if (value && sketch::isDimensionType(w->type)) {
        auto q = self().checkExpression(*value, sketch::isAngleDimension(w->type) ? expr::ANGLE : expr::LENGTH);
        if (!q) return badArg("value");
        sketch::Constraint c = *w;
        const auto it = st->result.reference.find(w->id);
        const double current = it != st->result.reference.end() ? it->second : 1.0;
        const Json ch = sketchops::dimensionValueChanges(c, current, *value, q->value)[0];
        item["value"] = ch["value"];
        if (ch.contains("refs")) item["refs"] = ch["refs"];
    }
    if (label && sketch::isDimensionType(w->type))
        if (auto d = self().withProjections(self().doc(), *self().doc().active().find(*self().ctx_))) {
            sketchops::addWeakBaseEntities(*d, *st);
            if (const auto off = sketchops::labelOffsetFor(*d, st->result.state, *w, *label))
                item["labelOffset"] = Json::array({(*off)[0], (*off)[1]});
        }
    const Json bound = bindWeakBases(Json::array({item}), *st);
    auto added = self().inGroup<std::map<std::string, std::string>>("undo.group.strengthen", [&] { return self().sketchAdd(bound); });
    if (!added) return added.error();
    return added->at("t1");
}

Result<std::map<std::string, std::string>> SketchToolsApi::sketchCorner(const std::string& point, const std::string& v1,
                                                                 const std::string& v2, bool v2Angle, bool fillet) {
    if (!self().ctx_) return apiError("API_NO_SKETCH_CONTEXT");
    if (auto s = self().checkNoDrag(); !s) return s.error();
    doc::Document nd = self().doc();
    const auto f = nd.active().find(*self().ctx_);
    sketch::SketchData sd = *f->sketchData();
    auto corner = cornerAt(sd, point);
    if (!corner) return corner.error();
    const Corner c = *corner;
    sd = unlinkGroupsOf(std::move(sd), {c.l1, c.l2});
    auto value = [&](const std::string& text, expr::Dim dim, const char* name) -> Result<double> {
        auto q = self().checkExpression(text, dim);
        if (!q || !(q->value > 0)) return badArg(name);
        return q->value;
    };
    const bool splineSide = c.spline1 || c.spline2;
    if (!fillet && splineSide && v2Angle) return badArg("point").with("detail", std::string("spline angle")).with("count", 2.0);
    Point2 t1, t2, center;
    std::optional<sketch::FilletContact> contact;
    if (!fillet && splineSide) {
        auto a = value(v1, expr::LENGTH, "d1");
        if (!a) return a.error();
        auto b = value(v2, expr::LENGTH, "second");
        if (!b) return b.error();
        const auto s1 = sketch::sideParamAtLength(c.side1, *a);
        if (!s1) return badArg("d1").with("actual", *a).with("detail", std::string("too large"));
        const auto s2 = sketch::sideParamAtLength(c.side2, *b);
        if (!s2) return badArg("second").with("actual", *b).with("detail", std::string("too large"));
        contact = sketch::FilletContact{c.side1.at(*s1), c.side2.at(*s2), Point2::Zero(), *s1, *s2};
        t1 = contact->t1, t2 = contact->t2;
    } else if (fillet && splineSide) {
        auto r = value(v1, expr::LENGTH, "radius");
        if (!r) return r.error();
        contact = sketch::filletContact(c.side1, c.side2, *r);
        if (!contact) return badArg("radius").with("actual", *r).with("detail", std::string("too large"));
        t1 = contact->t1, t2 = contact->t2, center = contact->center;
    } else if (fillet) {
        auto r = value(v1, expr::LENGTH, "radius");
        if (!r) return r.error();
        const double t = *r / std::tan(c.theta / 2);
        if (t >= c.len1 || t >= c.len2) return badArg("radius").with("actual", *r).with("detail", std::string("too large"));
        t1 = c.v + c.u1 * t, t2 = c.v + c.u2 * t;
        center = c.v + (c.u1 + c.u2).normalized() * (*r / std::sin(c.theta / 2));
    } else {
        auto a = value(v1, expr::LENGTH, "d1");
        if (!a) return a.error();
        double b = 0;
        if (v2Angle) {
            auto ang = value(v2, expr::ANGLE, "second");
            if (!ang) return ang.error();
            if (c.theta + *ang >= std::numbers::pi)
                return badArg("second").with("detail", std::string("too large"));
            b = *a * std::sin(*ang) / std::sin(c.theta + *ang);
        } else {
            auto bb = value(v2, expr::LENGTH, "second");
            if (!bb) return bb.error();
            b = *bb;
        }
        if (*a >= c.len1) return badArg("d1").with("actual", *a).with("detail", std::string("too large"));
        if (b >= c.len2) return badArg("second").with("actual", b).with("detail", std::string("too large"));
        t1 = c.v + c.u1 * *a, t2 = c.v + c.u2 * b;
    }
    std::erase_if(sd.constraints, [&](const sketch::Constraint& k) {
        return std::find(c.coincident.begin(), c.coincident.end(), k.id) != c.coincident.end();
    });
    std::set<std::string> movedPoles;
    if (contact) {
        const Allocate alloc = [&](bool entity) { return doc::allocate(nd, entity ? doc::IdKind::Entity : doc::IdKind::Constraint); };
        std::set<std::string> gone;
        auto shorten = [&](bool isSpline, const std::string& id, const sketch::CornerSide& side, double s) {
            if (!isSpline) return;
            auto sh = sketch::shortenSplineEnd(sd, id, side.fromStart, side.curveParam(s), alloc);
            movedPoles.insert(sh.moved.begin(), sh.moved.end());
            gone.insert(sh.gone.begin(), sh.gone.end());
        };
        shorten(c.spline1, c.l1, c.side1, contact->s1);
        shorten(c.spline2, c.l2, c.side2, contact->s2);
        if (!gone.empty()) sketch::removeEntitiesWithConstraints(sd, gone);
    }
    Point2 vertex = c.v;
    bool holdSplines = false;
    if (contact) {
        auto shortened = [&](bool isSpline, const std::string& id, const sketch::CornerSide& old, const Point2& end) {
            sketch::CornerSide side = old;
            if (isSpline) {
                side.f = spline::expand(sketch::splineCurve(*sd.findEntity(id), {}, &sd));
                side.v = end;
            }
            return side;
        };
        if (const auto x = sketch::cornerVertex(shortened(c.spline1, c.l1, c.side1, t1), shortened(c.spline2, c.l2, c.side2, t2), c.v);
            x && (*x - c.v).norm() <= sketch::SPLINE_EDIT_TOL)
            vertex = *x, holdSplines = true;
    }
    for (auto& e : sd.entities) {
        if (e.id == c.p) e.x = t1.x(), e.y = t1.y();
        if (e.id == c.q) e.x = t2.x(), e.y = t2.y();
    }
    const std::set<std::string> oldConstraints = [&] {
        std::set<std::string> s;
        for (const auto& k : sd.constraints) s.insert(k.id);
        return s;
    }();
    {
        doc::Feature nf = *f;
        nf.data() = sd;
        nd = api_sketch::replaceFeature(nd, nf);
    }
    auto pt = [](const std::string& id, const Point2& p) { return Json{{"id", id}, {"type", "point"}, {"x", p.x()}, {"y", p.y()}}; };
    auto con = [](const std::string& type, std::vector<std::string> refs) { return Json{{"type", type}, {"refs", refs}}; };
    Json items = Json::array();
    items.push_back(pt("t1", vertex));
    if (!c.spline1 || holdSplines) items.push_back(con("pointOnObject", {"t1", c.l1}));
    if (!c.spline2 || holdSplines) items.push_back(con("pointOnObject", {"t1", c.l2}));
    if (!c.spline1) {
        items.push_back(pt("t20", c.o1)), items.push_back(pt("t21", vertex));
        items.push_back(Json{{"id", "t22"}, {"type", "line"}, {"p1", "t20"}, {"p2", "t21"}, {"construction", true}});
        items.push_back(con("coincident", {"t20", c.far1})), items.push_back(con("coincident", {"t21", "t1"}));
    }
    if (!c.spline2) {
        items.push_back(pt("t23", c.o2)), items.push_back(pt("t24", vertex));
        items.push_back(Json{{"id", "t25"}, {"type", "line"}, {"p1", "t23"}, {"p2", "t24"}, {"construction", true}});
        items.push_back(con("coincident", {"t23", c.far2})), items.push_back(con("coincident", {"t24", "t1"}));
    }
    for (const auto& a : c.attached) items.push_back(con("coincident", {a, "t1"}));
    if (fillet) {
        const bool ccw = (t1 - center).x() * (t2 - center).y() - (t1 - center).y() * (t2 - center).x() > 0;
        items.push_back(pt("t2", center));
        items.push_back(pt("t3", ccw ? t1 : t2));
        items.push_back(pt("t4", ccw ? t2 : t1));
        items.push_back(Json{{"id", "t5"}, {"type", "arc"}, {"center", "t2"}, {"start", "t3"}, {"end", "t4"}});
        items.push_back(con("coincident", {"t3", ccw ? c.p : c.q}));
        items.push_back(con("coincident", {"t4", ccw ? c.q : c.p}));
        items.push_back(con("tangent", c.spline1 ? std::vector<std::string>{"t5", c.l1} : std::vector<std::string>{c.l1, "t5"}));
        items.push_back(con("tangent", c.spline2 ? std::vector<std::string>{"t5", c.l2} : std::vector<std::string>{c.l2, "t5"}));
        items.push_back(Json{{"type", "radius"}, {"refs", {"t5"}}, {"value", v1}, {"driving", true}});
    } else {
        items.push_back(pt("t2", t1)), items.push_back(pt("t3", t2));
        items.push_back(Json{{"id", "t4"}, {"type", "line"}, {"p1", "t2"}, {"p2", "t3"}});
        items.push_back(con("coincident", {"t2", c.p})), items.push_back(con("coincident", {"t3", c.q}));
        if (!c.spline1) items.push_back(Json{{"type", "distance"}, {"refs", {"t1", c.p}}, {"value", v1}, {"driving", true}});
        if (v2Angle) items.push_back(Json{{"type", "angle"}, {"refs", {c.l1, "t4"}}, {"value", v2}, {"driving", true}});
        else if (!c.spline2) items.push_back(Json{{"type", "distance"}, {"refs", {"t1", c.q}}, {"value", v2}, {"driving", true}});
    }
    auto added = sketchAddItems(nd, *self().ctx_, items, [this](const doc::Document& d, const doc::Feature& ff, sketch::SketchData x) {
        return self().withProjections(d, ff, std::move(x));
    });
    if (!added) return added.error();
    const std::string vv = added->response.at("t1");
    sketch::ConstraintTransfer transfer;
    transfer.points = {{c.p, vv}, {c.q, vv}};
    for (const auto& id : movedPoles) transfer.points[id] = "";
    auto side = [&](const std::string& line, const std::string& far, const char* standIn, bool isSpline) {
        sketch::ExtentChange ch;
        if (isSpline) {
            ch.type = sd.findEntity(line)->type;
            transfer.curves[line] = ch;
            return;
        }
        ch.type = sketch::EntityType::Line;
        ch.standIn = sketch::ExtentStandIn{added->response.at(standIn), far, vv};
        transfer.curves[line] = ch;
    };
    side(c.l1, c.far1, "t22", c.spline1);
    side(c.l2, c.far2, "t25", c.spline2);
    sketch::transferConstraints(added->data, transfer, &oldConstraints);
    self().restoreYielded(nd, *f, *f->sketchData(), added->data);
    auto r = withSketch(nd, *self().ctx_, added->data);
    if (!r) return r.error();
    if (auto s = self().commit(std::move(*r), fillet ? "undo.sketchFillet" : "undo.sketchChamfer", {*self().ctx_}, *self().ctx_); !s) return s.error();
    std::map<std::string, std::string> roles;
    auto role = [&](const char* name, const char* temp) {
        if (const auto it = added->response.find(temp); it != added->response.end()) roles[name] = it->second;
    };
    role("vertex", "t1");
    if (fillet) role("arc", "t5"), role("center", "t2"), role("start", "t3"), role("end", "t4");
    else role("chamfer", "t4"), role("start", "t2"), role("end", "t3");
    role("side1", "t22");
    role("side2", "t25");
    return roles;
}

Result<std::string> SketchToolsApi::sketchGroupCreate(const std::string& type, const std::vector<std::string>& sources, const Json& params) {
    if (!self().ctx_) return apiError("API_NO_SKETCH_CONTEXT");
    if (auto s = self().checkNoDrag(); !s) return s.error();
    doc::Document nd = self().doc();
    const auto f = nd.active().find(*self().ctx_);
    const sketch::SketchData sd = self().withProjections(nd, *f).value_or(*f->sketchData());
    const std::string id = doc::allocate(nd, doc::IdKind::Group);
    const Allocate alloc = [&](bool entity) { return doc::allocate(nd, entity ? doc::IdKind::Entity : doc::IdKind::Constraint); };
    auto r = rebuildGroup(sd, id, type, sources, params, regen::documentUnits(nd), regen::documentVariables(nd).env(), alloc);
    if (!r) return r.error();
    auto w = withSketch(nd, *self().ctx_, *r);
    if (!w) return w.error();
    if (auto c = self().commit(std::move(*w), "undo.sketchGroupCreate", {*self().ctx_}, *self().ctx_); !c) return c.error();
    return id;
}

Status SketchToolsApi::sketchGroupUpdate(const std::string& id, const std::vector<std::string>& sources, const Json& params) {
    if (!self().ctx_) return apiError("API_NO_SKETCH_CONTEXT");
    if (auto s = self().checkNoDrag(); !s) return s;
    doc::Document nd = self().doc();
    const auto f = nd.active().find(*self().ctx_);
    const sketch::SketchData sd = self().withProjections(nd, *f).value_or(*f->sketchData());
    const sketch::Group* g = sd.findGroup(id);
    if (!g) return notFound(id);
    const Allocate alloc = [&](bool entity) { return doc::allocate(nd, entity ? doc::IdKind::Entity : doc::IdKind::Constraint); };
    const auto units = regen::documentUnits(nd);
    const expr::Env env = regen::documentVariables(nd).env();
    auto r = rebuildGroup(sd, id, g->type, sources, params, units, env, alloc);
    if (!r) return r.error();
    *r = reconcileGroups(std::move(*r), units, env, alloc);
    auto w = withSketch(nd, *self().ctx_, *r);
    if (!w) return w.error();
    return self().commit(std::move(*w), "undo.sketchGroupUpdate", {*self().ctx_}, *self().ctx_);
}

Status SketchToolsApi::sketchGroupUnlink(const std::string& id) {
    if (!self().ctx_) return apiError("API_NO_SKETCH_CONTEXT");
    if (auto s = self().checkNoDrag(); !s) return s;
    const sketch::SketchData& sd = *self().doc().active().find(*self().ctx_)->sketchData();
    if (!sd.findGroup(id)) return notFound(id);
    auto w = withSketch(self().doc(), *self().ctx_, sketch::removeGroup(sd, id, true));
    if (!w) return w.error();
    return self().commit(std::move(*w), "undo.sketchGroupUnlink", {*self().ctx_}, *self().ctx_);
}

Status SketchToolsApi::sketchFormulaCheck(const Json& formula) const {
    if (!self().ctx_) return apiError("API_NO_SKETCH_CONTEXT");
    auto f = formulaFromJson(formula);
    if (!f) return invalidItems("", "formula not by the schema");
    const doc::Document& d = self().doc();
    const doc::FeaturePtr sf = d.active().find(*self().ctx_);
    sketch::SketchData sd;
    sketch::Entity e;
    e.id = "e1";
    e.type = sketch::EntityType::BSpline;
    e.formula = *f;
    sd.entities.push_back(e);
    regen::StatePtr before;
    if (PartResultPtr pr = self().regenResult()) {
        const int idx = d.active().indexOf(sf->id());
        if (idx == 0) before = pr->initial;
        else if (idx > 0)
            if (auto a = pr->after.find(d.active().features()[size_t(idx) - 1]->id()); a != pr->after.end()) before = a->second;
    }
    if (!before) before = std::make_shared<regen::PartState>();
    Plane frame;
    if (auto fr = self().sketchFrame(*sf)) frame = *fr;
    const auto vars = self().sketchVariables(d, sf->id());
    auto g = sketch::formulaGeometry(*f, regen::formulaContext(*before, frame, vars, regen::documentUnits(d)));
    if (!g) return g.error();
    return okStatus();
}

Status SketchToolsApi::sketchSetFormula(const std::string& id, const Json& formula) {
    if (!self().ctx_) return apiError("API_NO_SKETCH_CONTEXT");
    if (auto s = self().checkNoDrag(); !s) return s;
    sketch::SketchData sd = *self().doc().active().find(*self().ctx_)->sketchData();
    sketch::Entity* e = nullptr;
    for (auto& x : sd.entities)
        if (x.id == id) e = &x;
    if (!e) return notFound(id);
    if (!sketch::isFormulaCurve(*e)) return invalidItems(id, "not a curve by a formula");
    auto f = formulaFromJson(formula);
    if (!f) return invalidItems(id, "formula not by the schema");
    auto shape = [](sketch::FormulaDef x) {
        x.transform.reset();
        return x;
    };
    const sketch::FormulaDef old = shape(*e->formula);
    for (auto& x : sd.entities)
        if (sketch::isFormulaCurve(x) && shape(*x.formula) == old) {
            const auto t = x.formula->transform;
            x.formula = *f;
            x.formula->transform = t;
        }
    auto w = withSketch(self().doc(), *self().ctx_, sd);
    if (!w) return w.error();
    return self().commit(std::move(*w), "undo.sketchSetFormula", {*self().ctx_}, *self().ctx_);
}

Status SketchToolsApi::sketchToSpline(const std::vector<std::string>& ids) {
    if (!self().ctx_) return apiError("API_NO_SKETCH_CONTEXT");
    if (auto s = self().checkNoDrag(); !s) return s;
    sketch::SketchData sd = *self().doc().active().find(*self().ctx_)->sketchData();
    for (const auto& id : ids) {
        sketch::Entity* e = nullptr;
        for (auto& x : sd.entities)
            if (x.id == id) e = &x;
        if (!e) return notFound(id);
        if (!sketch::isFormulaCurve(*e)) return invalidItems(id, "not a curve by a formula");
        e->formula.reset();
    }
    auto w = withSketch(self().doc(), *self().ctx_, sd);
    if (!w) return w.error();
    return self().commit(std::move(*w), "undo.sketchToSpline", {*self().ctx_}, *self().ctx_);
}

Result<Plane> SketchToolsApi::curvePlane(const std::string& curve) const {
    const doc::FeaturePtr f = self().doc().active().find(curve);
    if (!f || f->type() != doc::FeatureType::ParamCurve) return notFound(curve);
    PartResultPtr pr = self().regenResult();
    const regen::PartState* st = pr && pr->final ? pr->final.get() : nullptr;
    const auto it = st ? st->curves.find(curve) : decltype(st->curves.end()){};
    if (!st || it == st->curves.end()) return Error("API_STATE_UNAVAILABLE").with("id", curve);
    auto pl = sketch::curvePlane(it->second);
    if (!pl) return Error("SKETCH_CURVE_NOT_PLANAR").with("id", curve).with("curve", curve);
    return *pl;
}

Result<std::string> SketchToolsApi::sketchFromCurve(const std::string& curve) {
    if (auto s = self().checkNoDrag(); !s) return s.error();
    auto pl = curvePlane(curve);
    if (!pl) return pl.error();
    auto arr = [](const Vec3& v) { return Json::array({v.x(), v.y(), v.z()}); };
    const Json plane{{"frame", Json{{"origin", arr(pl->origin)}, {"x", arr(pl->x)}, {"y", arr(pl->y)}}}};
    return self().inGroup<std::string>("undo.sketchFromCurve", [&]() -> Result<std::string> {
        auto id = self().createSketch(plane);
        if (!id) return id.error();
        const Json items = Json::array({Json{{"id", "t1"}, {"type", "point"}, {"x", 0.0}, {"y", 0.0}},
                                        Json{{"id", "t2"}, {"type", "point"}, {"x", 0.0}, {"y", 0.0}},
                                        Json{{"id", "t3"},
                                             {"type", "bspline"},
                                             {"poles", Json::array({"t1", "t2"})},
                                             {"degree", 1},
                                             {"knots", Json::array({0.0, 1.0})},
                                             {"mults", Json::array({2, 2})},
                                             {"formula", Json{{"curve", curve}}}}});
        if (auto r = self().sketchAdd(items); !r) return r.error();
        return id;
    });
}Status SketchToolsApi::sketchSetWeakAnchor(const std::string& point) {
    if (!self().ctx_) return apiError("API_NO_SKETCH_CONTEXT");
    if (auto s = self().checkNoDrag(); !s) return s;
    sketch::SketchData sd = *self().doc().active().find(*self().ctx_)->sketchData();
    const sketch::Entity* e = sd.findEntity(point);
    if (!e) return notFound(point);
    if (e->type != sketch::EntityType::Point) return invalidItems(point, "not a point");
    std::erase(sd.weakAnchors, point);
    sd.weakAnchors.insert(sd.weakAnchors.begin(), point);
    auto w = withSketch(self().doc(), *self().ctx_, sd);
    if (!w) return w.error();
    return self().commit(std::move(*w), "undo.sketchSetWeakAnchor", {*self().ctx_}, *self().ctx_);
}

Status SketchToolsApi::sketchSetWeakChain(const std::string& point, bool on) {
    if (!self().ctx_) return apiError("API_NO_SKETCH_CONTEXT");
    if (auto s = self().checkNoDrag(); !s) return s;
    sketch::SketchData sd = *self().doc().active().find(*self().ctx_)->sketchData();
    const sketch::Entity* e = sd.findEntity(point);
    if (!e) return notFound(point);
    if (e->type != sketch::EntityType::Point) return invalidItems(point, "not a point");
    const bool was = std::find(sd.weakChains.begin(), sd.weakChains.end(), point) != sd.weakChains.end();
    const bool first = !sd.weakAnchors.empty() && sd.weakAnchors.front() == point;
    if (was == on && (!on || first)) return okStatus();
    std::erase(sd.weakChains, point);
    if (on) {
        sd.weakChains.push_back(point);
        std::erase(sd.weakAnchors, point);
        sd.weakAnchors.insert(sd.weakAnchors.begin(), point);
    }
    auto w = withSketch(self().doc(), *self().ctx_, sd);
    if (!w) return w.error();
    return self().commit(std::move(*w), "undo.sketchSetWeakChain", {*self().ctx_}, *self().ctx_);
}

std::string SketchToolsApi::underlayImageType(const std::string& bytes) {
    for (const char* m : {"image/png", "image/jpeg"})
        if (sketch::underlayBytesMatch(m, bytes)) return m;
    return {};
}

Status SketchToolsApi::sketchSetUnderlay(const std::optional<sketch::Underlay>& underlay) {
    if (!self().ctx_) return apiError("API_NO_SKETCH_CONTEXT");
    if (auto s = self().checkNoDrag(); !s) return s;
    if (underlay) {
        const sketch::Underlay& u = *underlay;
        if (u.mime != "image/png" && u.mime != "image/jpeg") return badArg("mime");
        if (!sketch::underlayBytesMatch(u.mime, u.bytes)) return badArg("image");
        if (u.bytes.size() > sketch::UNDERLAY_MAX_BYTES) return badArg("image").with("bytes", double(u.bytes.size()));
        if (!(u.width > 0) || !std::isfinite(u.width)) return badArg("width");
        if (!std::isfinite(u.x) || !std::isfinite(u.y)) return badArg("origin");
        if (!(u.opacity > 0 && u.opacity <= 1)) return badArg("opacity");
    }
    sketch::SketchData sd = *self().doc().active().find(*self().ctx_)->sketchData();
    const auto& old = sd.underlay;
    if (!underlay && !old) return okStatus();
    if (underlay && old && old->bytes == underlay->bytes && old->mime == underlay->mime && old->x == underlay->x &&
        old->y == underlay->y && old->width == underlay->width && old->opacity == underlay->opacity &&
        old->visible == underlay->visible)
        return okStatus();
    if (underlay && old && old->bytes == underlay->bytes) {
        auto u = std::make_shared<sketch::Underlay>(*underlay);
        u->bytes = old->bytes;
        sd.underlay = std::move(u);
    } else {
        sd.underlay = underlay ? std::make_shared<const sketch::Underlay>(*underlay) : nullptr;
    }
    auto w = withSketch(self().doc(), *self().ctx_, sd);
    if (!w) return w.error();
    return self().commit(std::move(*w), "undo.sketchSetUnderlay", {*self().ctx_}, *self().ctx_);
}

Result<std::string> SketchToolsApi::sketchYieldAuto(const std::vector<std::string>& added) {
    if (!self().ctx_) return apiError("API_NO_SKETCH_CONTEXT");
    if (auto s = self().checkNoDrag(); !s) return s.error();
    const doc::Document& d = self().doc();
    const int idx = d.active().indexOf(*self().ctx_);
    const doc::Feature& f = *d.active().features()[idx];
    const sketch::SketchData base = self().withProjections(d, f).value_or(*f.sketchData());
    const auto values = regen::dimensionValues(base, self().sketchVariables(d, f.id()), regen::documentUnits(d),
                                               "/elements/" + std::to_string(d.activeIndex()) + "/features/" + std::to_string(idx));
    const sketch::SketchResult cur = sketch::solve(base, values);
    auto troubled = [&](const sketch::SketchResult& r, const std::string& except) {
        if (r.status == sketch::SketchStatus::NotConverged) return static_cast<int>(added.size()) + 1;
        std::set<std::string> bad(r.redundant.begin(), r.redundant.end());
        for (const auto& g : r.conflicts) bad.insert(g.ids.begin(), g.ids.end());
        int n = 0, all = 0;
        for (const auto& a : added) n += a != except && bad.count(a), all += a != except;
        if (r.status == sketch::SketchStatus::Conflict && n == 0) return all;
        return n;
    };
    const int before = troubled(cur, {});
    if (before == 0) return std::string();
    std::set<std::string> grounded{"origin"};
    for (const auto& e : base.entities)
        if (e.type == sketch::EntityType::Projected) grounded.insert(e.id);
    for (const auto& c : base.constraints)
        if (c.type == "fix") grounded.insert(c.refs.begin(), c.refs.end());
    for (bool grew = true; grew;) {
        grew = false;
        for (const auto& c : base.constraints)
            if (c.type == "coincident" && c.refs.size() == 2 && grounded.count(c.refs[0]) != grounded.count(c.refs[1])) {
                grounded.insert(c.refs.begin(), c.refs.end());
                grew = true;
            }
    }
    auto rank = [&](const sketch::Constraint& c) {
        if (c.type == "equal") {
            const auto* e = c.refs.empty() ? nullptr : base.findEntity(c.refs[0]);
            const bool radii = e && (e->type == sketch::EntityType::Arc || e->type == sketch::EntityType::Circle);
            return radii ? 2 : -1;
        }
        if ((c.type == "horizontal" || c.type == "vertical") && c.refs.size() == 2)
            return grounded.count(c.refs[0]) || grounded.count(c.refs[1]) ? 1 : 0;
        if (c.type == "horizontal" || c.type == "vertical" || c.type == "parallel" || c.type == "perpendicular" || c.type == "tangent") return 3;
        if (c.type == "coincident" || c.type == "pointOnObject") return 5;
        return 4;
    };
    sketch::Values probe = values;
    bool probed = false;
    for (const auto& a : added)
        if (auto it = probe.find(a); it != probe.end() && it->second) it->second = *it->second + 1e-3, probed = true;
    struct Candidate {
        std::string id;
        int rank;
        double score;
    };
    std::vector<Candidate> cands;
    auto displacement = [](const sketch::SketchData& d, const sketch::SketchResult& r) {
        double s = 0;
        for (const auto& e : d.entities) {
            if (e.type == sketch::EntityType::Point)
                if (auto it = r.state.points.find(e.id); it != r.state.points.end()) s += (it->second - Point2(e.x, e.y)).norm();
            if (e.type == sketch::EntityType::Circle)
                if (auto it = r.state.radii.find(e.id); it != r.state.radii.end()) s += std::abs(it->second - e.r);
        }
        return s;
    };
    for (const auto& c : base.constraints) {
        if (!c.automatic) continue;
        sketch::SketchData trial = base;
        std::erase_if(trial.constraints, [&](const sketch::Constraint& x) { return x.id == c.id; });
        const sketch::SketchResult r = sketch::solve(trial, values);
        if (troubled(r, c.id) >= before) continue;
        if (isIncidence(c.type)) {
            const sketch::SketchResult ri = probed ? sketch::solve(trial, probe) : r;
            if (!writesCoordinates(ri.status)) continue;
            sketch::SketchData back = trial;
            for (auto& e : back.entities) {
                if (e.type == sketch::EntityType::Point)
                    if (auto it = ri.state.points.find(e.id); it != ri.state.points.end()) e.x = it->second.x(), e.y = it->second.y();
                if (e.type == sketch::EntityType::Circle)
                    if (auto it = ri.state.radii.find(e.id); it != ri.state.radii.end()) e.r = it->second;
            }
            back.constraints.push_back(c);
            const sketch::SketchResult rb = sketch::solve(back, probed ? probe : values);
            if (!writesCoordinates(rb.status) || displacement(back, rb) > YIELD_INCIDENCE_TOL) continue;
        }
        const sketch::SketchResult rp = probed ? sketch::solve(trial, probe) : r;
        double score = std::numeric_limits<double>::infinity();
        if (writesCoordinates(rp.status)) {
            score = 0;
            for (const auto& e : base.entities) {
                if (e.type == sketch::EntityType::Point)
                    if (auto it = rp.state.points.find(e.id); it != rp.state.points.end()) score += (it->second - Point2(e.x, e.y)).norm();
                if (e.type == sketch::EntityType::Circle)
                    if (auto it = rp.state.radii.find(e.id); it != rp.state.radii.end()) score += std::abs(it->second - e.r);
            }
        }
        cands.push_back({c.id, rank(c), score});
    }
    if (cands.empty()) return std::string();
    const Candidate* v = nullptr;
    for (const auto& c : cands)
        if (!v || c.rank < v->rank ||
            (c.rank == v->rank && (c.score < v->score - 1e-9 || (std::abs(c.score - v->score) <= 1e-9 && compareIds(v->id, c.id) < 0))))
            v = &c;
    const std::string victim = v->id;
    sketch::SketchData sd = *f.sketchData();
    sketch::Constraint snap = *sd.findConstraint(victim);
    snap.yielded.clear();
    for (auto& c : sd.constraints)
        if (std::find(added.begin(), added.end(), c.id) != added.end()) c.yielded.push_back(snap);
    auto del = sketchApplyDelete(std::move(sd), {victim});
    if (!del) return del.error();
    auto nd = withSketch(d, *self().ctx_, *del);
    if (!nd) return nd.error();
    if (auto s = self().commit(std::move(*nd), "undo.sketchDelete", {*self().ctx_}, *self().ctx_); !s) return s.error();
    return victim;
}

Result<TrimResult> SketchToolsApi::sketchTrim(const std::string& curve, const Point2& pick) {
    if (!self().ctx_) return apiError("API_NO_SKETCH_CONTEXT");
    if (auto s = self().checkNoDrag(); !s) return s.error();
    doc::Document nd = self().doc();
    const doc::Feature& cf = *nd.active().find(*self().ctx_);
    const sketch::SketchData sd0 = self().withProjections(nd, cf).value_or(*cf.sketchData());
    const auto* e = sd0.findEntity(curve);
    if (!e) return notFound(curve);
    if (e->type != sketch::EntityType::Line && e->type != sketch::EntityType::Circle && e->type != sketch::EntityType::Arc &&
        !sketch::isEllipseType(e->type) && !sketch::isSplineType(e->type))
        return invalidItems(curve, "not a curve");
    sketch::SketchData sd = unlinkGroupsOf(sd0, {curve});
    const Allocate alloc = [&](bool entity) { return doc::allocate(nd, entity ? doc::IdKind::Entity : doc::IdKind::Constraint); };
    auto t = sketch::trim(sd, curve, pick, alloc);
    if (!t) return t.error();
    if (auto wp = self().withProjections(nd, *nd.active().find(*self().ctx_), t->sketch)) t->sketch = std::move(*wp);
    std::set<std::string> retyped;
    if (const auto* after = t->sketch.findEntity(curve); after && after->type != e->type) retyped.insert(curve);
    t->sketch = reconcileGroups(std::move(t->sketch), regen::documentUnits(nd), regen::documentVariables(nd).env(), alloc, retyped);
    self().restoreYielded(nd, *nd.active().find(*self().ctx_), sd, t->sketch);
    auto r = withSketch(nd, *self().ctx_, t->sketch);
    if (!r) return r.error();
    if (auto c = self().commit(std::move(*r), "undo.sketchTrim", {*self().ctx_}, *self().ctx_); !c) return c.error();
    return TrimResult{t->removedConstraints, t->created};
}

Status SketchToolsApi::commitSketchEdit(doc::Document nd, const sketch::SketchData& before, sketch::SketchData after,
                                 const std::set<std::string>& retyped, const std::string& undoKey) {
    const Allocate alloc = [&](bool entity) { return doc::allocate(nd, entity ? doc::IdKind::Entity : doc::IdKind::Constraint); };
    after = reconcileGroups(std::move(after), regen::documentUnits(nd), regen::documentVariables(nd).env(), alloc, retyped);
    self().restoreYielded(nd, *nd.active().find(*self().ctx_), before, after);
    auto r = withSketch(nd, *self().ctx_, after);
    if (!r) return r.error();
    return self().commit(std::move(*r), undoKey, {*self().ctx_}, *self().ctx_);
}

Result<TrimResult> SketchToolsApi::sketchTrimPath(const std::vector<Point2>& path) {
    if (!self().ctx_) return apiError("API_NO_SKETCH_CONTEXT");
    if (auto s = self().checkNoDrag(); !s) return s.error();
    doc::Document nd = self().doc();
    const doc::Feature& cf = *nd.active().find(*self().ctx_);
    const sketch::SketchData sd0 = self().withProjections(nd, cf).value_or(*cf.sketchData());
    std::vector<std::string> crossed;
    for (const auto& c : sketch::pathCrossings(sd0, path)) crossed.push_back(c.curve);
    const sketch::SketchData sd = unlinkGroupsOf(sd0, crossed);
    const Allocate alloc = [&](bool entity) { return doc::allocate(nd, entity ? doc::IdKind::Entity : doc::IdKind::Constraint); };
    auto t = sketch::trimPath(sd, path, alloc);
    if (!t) return t.error();
    std::set<std::string> retyped;
    for (const auto& id : crossed)
        if (const auto* after = t->sketch.findEntity(id); after && after->type != sd.findEntity(id)->type) retyped.insert(id);
    if (auto c = commitSketchEdit(std::move(nd), sd, t->sketch, retyped, "undo.sketchTrim"); !c) return c.error();
    return TrimResult{t->removedConstraints, t->created};
}

Result<TrimResult> SketchToolsApi::sketchCorner(const std::string& a, const std::optional<Point2>& pickA, const std::string& b,
                                         const std::optional<Point2>& pickB) {
    if (!self().ctx_) return apiError("API_NO_SKETCH_CONTEXT");
    if (auto s = self().checkNoDrag(); !s) return s.error();
    doc::Document nd = self().doc();
    const doc::Feature& cf = *nd.active().find(*self().ctx_);
    const sketch::SketchData sd0 = self().withProjections(nd, cf).value_or(*cf.sketchData());
    for (const auto& id : {a, b})
        if (!sd0.findEntity(id)) return notFound(id);
    const sketch::SketchData sd = unlinkGroupsOf(sd0, {a, b});
    const Allocate alloc = [&](bool entity) { return doc::allocate(nd, entity ? doc::IdKind::Entity : doc::IdKind::Constraint); };
    auto t = sketch::corner(sd, a, pickA, b, pickB, alloc);
    if (!t) return t.error();
    if (auto c = commitSketchEdit(std::move(nd), sd, t->sketch, {}, "undo.sketchCorner"); !c) return c.error();
    return TrimResult{t->removedConstraints, t->created};
}

std::vector<sketch::ExtendTarget> SketchToolsApi::extendTargets() const {
    std::vector<sketch::ExtendTarget> out;
    for (const char* src : {"sketch:x", "sketch:y"}) {
        sketch::ExtendTarget t;
        t.source = src;
        t.geometry.kind = sketch::Projection::Kind::Line;
        const bool x = t.source == "sketch:x";
        t.geometry.x1 = x ? -sketch::SKETCH_AXIS_HALF : 0, t.geometry.y1 = x ? 0 : -sketch::SKETCH_AXIS_HALF;
        t.geometry.x2 = x ? sketch::SKETCH_AXIS_HALF : 0, t.geometry.y2 = x ? 0 : sketch::SKETCH_AXIS_HALF;
        out.push_back(t);
    }
    if (!self().ctx_) return out;
    const doc::Document& d = self().doc();
    const int idx = d.active().indexOf(*self().ctx_);
    if (idx < 0) return out;
    const regen::StatePtr before = self().sketchBeforeState(idx);
    const auto frame = self().sketchFrame(*d.active().features()[idx]);
    if (!before || !frame) return out;
    for (auto& t : regen::inPlaneEdgeTargets(*frame, *before, self().k_)) out.push_back({t.source, t.geometry});
    return out;
}

Result<sketch::ExtendPlan> SketchToolsApi::sketchExtendPreview(const std::string& curve, const std::optional<Point2>& pick) const {
    if (!self().ctx_) return apiError("API_NO_SKETCH_CONTEXT");
    const doc::Feature& cf = *self().doc().active().find(*self().ctx_);
    const sketch::SketchData sd = self().withProjections(self().doc(), cf).value_or(*cf.sketchData());
    if (!sd.findEntity(curve)) return notFound(curve);
    return sketch::extendPlan(sd, curve, pick, extendTargets());
}

Result<ExtendResult> SketchToolsApi::sketchExtend(const std::vector<sketch::ExtendPick>& picks) {
    if (!self().ctx_) return apiError("API_NO_SKETCH_CONTEXT");
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (picks.empty()) return apiError("API_INVALID_ARGUMENT").with("name", std::string("picks"));
    doc::Document nd = self().doc();
    const doc::Feature& cf = *nd.active().find(*self().ctx_);
    const sketch::SketchData sd0 = self().withProjections(nd, cf).value_or(*cf.sketchData());
    std::vector<std::string> curves;
    for (const auto& p : picks) {
        if (!sd0.findEntity(p.curve)) return notFound(p.curve);
        curves.push_back(p.curve);
    }
    const sketch::SketchData sd = unlinkGroupsOf(sd0, curves);
    const Allocate alloc = [&](bool entity) { return doc::allocate(nd, entity ? doc::IdKind::Entity : doc::IdKind::Constraint); };
    auto x = sketch::extend(sd, picks, extendTargets(), alloc);
    if (!x) return x.error();
    x->sketch = reconcileGroups(std::move(x->sketch), regen::documentUnits(nd), regen::documentVariables(nd).env(), alloc, {});
    self().restoreYielded(nd, *nd.active().find(*self().ctx_), sd, x->sketch);
    auto r = withSketch(nd, *self().ctx_, x->sketch);
    if (!r) return r.error();
    if (auto c = self().commit(std::move(*r), "undo.sketchExtend", {*self().ctx_}, *self().ctx_); !c) return c.error();
    ExtendResult out;
    out.extended = x->extended;
    for (const auto& [curve, err] : x->skipped) out.skipped.push_back({curve, err.code});
    out.removedConstraints = x->removedConstraints;
    out.created = x->created;
    return out;
}

Result<TransformResult> SketchToolsApi::sketchTransform(const std::vector<std::string>& ids, const sketchops::Motion& motion, int copies,
                                                        bool keepRelations) {
    if (!self().ctx_) return apiError("API_NO_SKETCH_CONTEXT");
    if (auto s = self().checkNoDrag(); !s) return s.error();
    doc::Document nd = self().doc();
    const int idx = nd.active().indexOf(*self().ctx_);
    const doc::Feature& f = *nd.active().features()[idx];
    const sketch::SketchData own = *f.sketchData();
    auto plan = sketchops::transform(own, ids, motion, copies, keepRelations, [&](bool constraint) {
        return doc::allocate(nd, constraint ? doc::IdKind::Constraint : doc::IdKind::Entity);
    });
    if (!plan) return plan.error();
    if (keepRelations && copies == 0) {
        const std::string path = "/elements/" + std::to_string(nd.activeIndex()) + "/features/" + std::to_string(idx);
        const auto vars = self().sketchVariables(nd, f.id());
        const auto units = regen::documentUnits(nd);
        const sketch::SketchData full = self().withProjections(nd, f, plan->data).value_or(plan->data);
        const sketch::SketchResult r = sketch::solve(full, regen::dimensionValues(full, vars, units, path));
        if (!r.conflicts.empty() || r.status == sketch::SketchStatus::Conflict || r.status == sketch::SketchStatus::NotConverged) {
            std::vector<std::string> conflict;
            for (const auto& g : r.conflicts) conflict.insert(conflict.end(), g.ids.begin(), g.ids.end());
            if (conflict.empty()) conflict = r.unsatisfied;
            return Error("SKETCH_CONFLICT").with("ids", conflict);
        }
    }
    self().restoreYielded(nd, *nd.active().find(*self().ctx_), own, plan->data);
    auto w = withSketch(nd, *self().ctx_, plan->data);
    if (!w) return w.error();
    const char* key = copies > 0                                       ? "undo.sketchCopy"
                      : motion.kind == sketchops::Motion::Kind::Move   ? "undo.sketchMove"
                      : motion.kind == sketchops::Motion::Kind::Rotate ? "undo.sketchRotate"
                                                                        : "undo.sketchScale";
    if (auto c = self().commit(std::move(*w), key, {*self().ctx_}, *self().ctx_); !c) return c.error();
    return TransformResult{plan->created, plan->removed};
}

Result<std::vector<std::string>> SketchToolsApi::sketchDetachProjection(const std::vector<std::string>& ids) {
    if (!self().ctx_) return apiError("API_NO_SKETCH_CONTEXT");
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (ids.empty()) return apiError("API_INVALID_ARGUMENT").with("name", std::string("ids"));
    doc::Document nd = self().doc();
    const doc::Feature& cf = *nd.active().find(*self().ctx_);
    const sketch::SketchData sd0 = self().withProjections(nd, cf).value_or(*cf.sketchData());
    for (const auto& id : ids) {
        const auto* e = sd0.findEntity(id);
        if (!e) return notFound(id);
        if (e->type != sketch::EntityType::Projected) return invalidItems(id, "not a projection");
        if (sketch::isAxisProjectionSource(e->source)) return invalidItems(id, "axis projection");
        if (!sd0.projections.count(id)) return invalidItems(id, "projection without geometry");
    }
    sketch::SketchData sd = unlinkGroupsOf(sd0, ids);
    std::vector<std::string> created;
    std::map<std::string, std::string> centerOf;
    auto newPoint = [&](double x, double y) {
        sketch::Entity p;
        p.id = doc::allocate(nd, doc::IdKind::Entity), p.type = sketch::EntityType::Point, p.x = x, p.y = y;
        created.push_back(p.id);
        sd.entities.push_back(p);
        return p.id;
    };
    for (const auto& id : ids) {
        const sketch::Projection g = sd.projections.at(id);
        auto find = [&] { return std::find_if(sd.entities.begin(), sd.entities.end(), [&](const sketch::Entity& x) { return x.id == id; }); };
        sketch::Entity e = *find();
        e.source.clear();
        switch (g.kind) {
            case sketch::Projection::Kind::Point: e.type = sketch::EntityType::Point, e.x = g.px, e.y = g.py; break;
            case sketch::Projection::Kind::Line:
                e.type = sketch::EntityType::Line, e.p1 = newPoint(g.x1, g.y1), e.p2 = newPoint(g.x2, g.y2);
                break;
            case sketch::Projection::Kind::Circle:
                e.type = sketch::EntityType::Circle, e.center = newPoint(g.cx, g.cy), e.r = g.r;
                centerOf[id] = e.center;
                break;
            case sketch::Projection::Kind::Arc:
                e.type = sketch::EntityType::Arc, e.center = newPoint(g.cx, g.cy);
                e.start = newPoint(g.sx, g.sy), e.end = newPoint(g.ex, g.ey);
                centerOf[id] = e.center;
                break;
            case sketch::Projection::Kind::Ellipse:
            case sketch::Projection::Kind::EllipseArc:
                e.type = g.kind == sketch::Projection::Kind::Ellipse ? sketch::EntityType::Ellipse : sketch::EntityType::EllipseArc;
                e.center = newPoint(g.cx, g.cy), e.rx = g.rx, e.ry = g.ry, e.angle = g.angle;
                if (g.kind == sketch::Projection::Kind::EllipseArc) e.start = newPoint(g.sx, g.sy), e.end = newPoint(g.ex, g.ey);
                break;
            case sketch::Projection::Kind::Spline:
                e.type = sketch::EntityType::BSpline;
                e.poles.clear();
                for (const Point2& q : g.spline.poles) e.poles.push_back(newPoint(q.x(), q.y()));
                e.degree = g.spline.degree, e.knots = g.spline.knots, e.mults = g.spline.mults, e.periodic = g.spline.periodic;
                e.weights = g.spline.weights;
                if (std::all_of(e.weights.begin(), e.weights.end(), [](double w) { return w == 1.0; })) e.weights.clear();
                break;
        }
        *find() = e;
        sd.projections.erase(id);
    }
    for (auto& c : sd.constraints)
        if (c.type == "coincident" && c.refs.size() == 2)
            if (const auto it = centerOf.find(c.refs[1]); it != centerOf.end()) c.refs[1] = it->second;
    self().restoreYielded(nd, *nd.active().find(*self().ctx_), sd0, sd);
    auto r = withSketch(nd, *self().ctx_, sd);
    if (!r) return r.error();
    if (auto c = self().commit(std::move(*r), "undo.sketchDetachProjection", {*self().ctx_}, *self().ctx_); !c) return c.error();
    return created;
}

Result<SplitResult> SketchToolsApi::sketchSplit(const std::string& curve, const std::vector<Point2>& at) {
    if (!self().ctx_) return apiError("API_NO_SKETCH_CONTEXT");
    if (auto s = self().checkNoDrag(); !s) return s.error();
    doc::Document nd = self().doc();
    const doc::Feature& cf = *nd.active().find(*self().ctx_);
    const sketch::SketchData sd0 = self().withProjections(nd, cf).value_or(*cf.sketchData());
    if (!sd0.findEntity(curve)) return notFound(curve);
    const sketch::SketchData sd = unlinkGroupsOf(sd0, {curve});
    const Allocate alloc = [&](bool entity) { return doc::allocate(nd, entity ? doc::IdKind::Entity : doc::IdKind::Constraint); };
    auto sp = sketch::split(sd, curve, at, alloc);
    if (!sp) return sp.error();
    std::set<std::string> retyped;
    if (const auto* after = sp->sketch.findEntity(curve); after && after->type != sd.findEntity(curve)->type) retyped.insert(curve);
    sp->sketch = reconcileGroups(std::move(sp->sketch), regen::documentUnits(nd), regen::documentVariables(nd).env(), alloc, retyped);
    self().restoreYielded(nd, *nd.active().find(*self().ctx_), sd, sp->sketch);
    auto r = withSketch(nd, *self().ctx_, sp->sketch);
    if (!r) return r.error();
    if (auto c = self().commit(std::move(*r), "undo.sketchSplit", {*self().ctx_}, *self().ctx_); !c) return c.error();
    return SplitResult{sp->parts, sp->removedConstraints, sp->created};
}

Result<SplineEditResult> SketchToolsApi::sketchSplineEdit(const std::string& spline, const sketch::SplineEditOp& op) {
    if (!self().ctx_) return apiError("API_NO_SKETCH_CONTEXT");
    if (auto s = self().checkNoDrag(); !s) return s.error();
    doc::Document nd = self().doc();
    const doc::Feature& cf = *nd.active().find(*self().ctx_);
    const sketch::SketchData sd0 = self().withProjections(nd, cf).value_or(*cf.sketchData());
    if (!sd0.findEntity(spline)) return notFound(spline);
    const sketch::SketchData sd = unlinkGroupsOf(sd0, {spline});
    const Allocate alloc = [&](bool entity) { return doc::allocate(nd, entity ? doc::IdKind::Entity : doc::IdKind::Constraint); };
    auto ed = sketch::editSpline(sd, spline, op, alloc);
    if (!ed) return ed.error();
    ed->sketch = reconcileGroups(std::move(ed->sketch), regen::documentUnits(nd), regen::documentVariables(nd).env(), alloc, {});
    self().restoreYielded(nd, *nd.active().find(*self().ctx_), sd, ed->sketch);
    auto r = withSketch(nd, *self().ctx_, ed->sketch);
    if (!r) return r.error();
    if (auto c = self().commit(std::move(*r), "undo.sketchSplineEdit", {*self().ctx_}, *self().ctx_); !c) return c.error();
    return SplineEditResult{ed->removedConstraints, ed->created, ed->deviation, ed->deviation > sketch::SPLINE_EDIT_TOL};
}

Result<SplitResult> SketchToolsApi::sketchSplitAtIntersections(const std::vector<std::string>& curves) {
    if (!self().ctx_) return apiError("API_NO_SKETCH_CONTEXT");
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (curves.empty()) return apiError("API_INVALID_ARGUMENT").with("name", std::string("curves"));
    doc::Document nd = self().doc();
    const doc::Feature& cf = *nd.active().find(*self().ctx_);
    const sketch::SketchData sd0 = self().withProjections(nd, cf).value_or(*cf.sketchData());
    for (const auto& c : curves)
        if (!sd0.findEntity(c)) return notFound(c);
    const sketch::SketchData sd = unlinkGroupsOf(sd0, curves);
    std::vector<std::vector<Point2>> points;
    for (const auto& c : curves) points.push_back(sketch::cutPoints(sd, c));
    const Allocate alloc = [&](bool entity) { return doc::allocate(nd, entity ? doc::IdKind::Entity : doc::IdKind::Constraint); };
    sketch::SketchData cur = sd;
    SplitResult out;
    std::optional<Error> first;
    std::set<std::string> retyped;
    for (size_t i = 0; i < curves.size(); ++i) {
        const auto type0 = cur.findEntity(curves[i]) ? cur.findEntity(curves[i])->type : sketch::EntityType::Point;
        auto sp = sketch::split(cur, curves[i], points[i], alloc);
        if (!sp) {
            if (!first) first = sp.error();
            continue;
        }
        if (const auto* after = sp->sketch.findEntity(curves[i]); after && after->type != type0) retyped.insert(curves[i]);
        cur = std::move(sp->sketch);
        out.parts.insert(out.parts.end(), sp->parts.begin(), sp->parts.end());
        out.removedConstraints.insert(out.removedConstraints.end(), sp->removedConstraints.begin(), sp->removedConstraints.end());
        out.created.insert(out.created.end(), sp->created.begin(), sp->created.end());
    }
    if (out.parts.empty()) return first ? *first : Error("SKETCH_SPLIT_NO_POINT");
    cur = reconcileGroups(std::move(cur), regen::documentUnits(nd), regen::documentVariables(nd).env(), alloc, retyped);
    self().restoreYielded(nd, *nd.active().find(*self().ctx_), sd, cur);
    auto r = withSketch(nd, *self().ctx_, cur);
    if (!r) return r.error();
    if (auto c = self().commit(std::move(*r), "undo.sketchSplit", {*self().ctx_}, *self().ctx_); !c) return c.error();
    return out;
}

Result<DuplicateMerge> SketchToolsApi::sketchMergeDuplicate(const std::string& curve) {
    if (!self().ctx_) return apiError("API_NO_SKETCH_CONTEXT");
    if (auto s = self().checkNoDrag(); !s) return s.error();
    const doc::Document& d = self().doc();
    const int idx = d.active().indexOf(*self().ctx_);
    const doc::Feature& f = *d.active().features()[idx];
    const sketch::SketchData& own = *f.sketchData();
    const auto* c = own.findEntity(curve);
    if (!c) return notFound(curve);
    const std::string path = "/elements/" + std::to_string(d.activeIndex()) + "/features/" + std::to_string(idx);
    const auto vars = self().sketchVariables(d, f.id());
    const auto units = regen::documentUnits(d);
    auto solveData = [&](const sketch::SketchData& x) {
        const sketch::SketchData full = self().withProjections(d, f, x).value_or(x);
        return sketch::solve(full, regen::dimensionValues(full, vars, units, path));
    };
    const sketch::SketchResult cur = solveData(own);
    DuplicateMerge out;
    const double tol = DUPLICATE_TOL * std::max(1.0, curveSize(*c, cur.state));
    const sketch::Entity* other = nullptr;
    std::map<std::string, std::string> points;
    for (const auto& e : own.entities) {
        if (e.id == c->id || (!e.construction && !c->construction)) continue;
        if (auto m = duplicatePoints(*c, e, cur.state, tol)) {
            other = &e, points = *m;
            break;
        }
    }
    if (!other) return out;
    const bool removeCurve = c->construction;
    const sketch::Entity& removed = removeCurve ? *c : *other;
    const sketch::Entity& kept = removeCurve ? *other : *c;
    if (!removeCurve) {
        std::map<std::string, std::string> inv;
        for (const auto& [a, b] : points) inv[b] = a;
        points = inv;
    }
    auto refuse = [&] {
        out.refused = true;
        return out;
    };
    for (const auto& g : own.groups) {
        if (g.hasMember(removed.id) || std::find(g.sources.begin(), g.sources.end(), removed.id) != g.sources.end()) return refuse();
        for (const auto& [p, q] : points)
            if (g.hasMember(p)) return refuse();
    }
    std::map<std::string, std::string> map = points;
    map[removed.id] = kept.id;
    const std::set<std::string> keptPoints = [&] {
        std::set<std::string> v;
        for (const auto& p : sketch::ownedPoints(kept)) v.insert(p);
        return v;
    }();
    sketch::SketchData nd = own;
    std::erase_if(nd.entities, [&](const sketch::Entity& e) { return e.id == removed.id || points.count(e.id); });
    std::vector<sketch::Constraint> result, touchedOnes;
    for (const auto& k : own.constraints) {
        sketch::Constraint m = k;
        bool touched = false;
        for (auto& r : m.refs)
            if (const auto it = map.find(r); it != map.end()) r = it->second, touched = true;
        (touched ? touchedOnes : result).push_back(m);
    }
    for (const auto& m : touchedOnes) {
        const std::set<std::string> distinctRefs(m.refs.begin(), m.refs.end());
        if (distinctRefs.size() < m.refs.size()) {
            static const std::set<std::string> tautologies = {"coincident", "equal", "parallel", "collinear", "concentric"};
            if (tautologies.count(m.type)) continue;
            return refuse();
        }
        if (m.type == "pointOnObject" && m.refs.size() == 2 && m.refs[1] == kept.id && keptPoints.count(m.refs[0])) continue;
        const bool same = std::any_of(result.begin(), result.end(), [&](const sketch::Constraint& x) {
            return sameConstraint(x, m) && (!sketch::isDimensionType(m.type) || (x.value == m.value && x.driving == m.driving));
        });
        if (!same) result.push_back(m);
    }
    nd.constraints = result;
    std::erase_if(nd.weakAnchors, [&](const std::string& a) { return points.count(a) > 0; });
    std::erase_if(nd.weakChains, [&](const std::string& a) { return points.count(a) > 0; });
    for (auto& k : nd.constraints) {
        auto refs = sketch::normalizeRefs(nd, k);
        if (!refs) return refuse();
        k.refs = *refs;
    }
    const sketch::SketchResult r = solveData(nd);
    auto troubled = [](const sketch::SketchResult& x) {
        return x.status == sketch::SketchStatus::Conflict || x.status == sketch::SketchStatus::NotConverged || x.status == sketch::SketchStatus::Error;
    };
    if (troubled(r) && !troubled(cur)) return refuse();
    if (r.redundant.size() > cur.redundant.size() || !r.errors.empty()) return refuse();
    const double ptol = DUPLICATE_TOL * 10 * std::max(1.0, curveSize(kept, cur.state));
    for (const auto& [id, p] : r.state.points)
        if (const auto it = cur.state.points.find(id); it != cur.state.points.end() && (it->second - p).norm() > ptol) return refuse();
    for (const auto& [id, rr] : r.state.radii)
        if (const auto it = cur.state.radii.find(id); it != cur.state.radii.end() && std::abs(it->second - rr) > ptol) return refuse();
    out.removed = removed.id, out.kept = kept.id;
    auto w = withSketch(d, *self().ctx_, nd);
    if (!w) return w.error();
    if (auto s = self().commit(std::move(*w), "undo.sketchMerge", {*self().ctx_}, *self().ctx_); !s) {
        out.removed.clear(), out.kept.clear();
        return s.error();
    }
    return out;
}

}
