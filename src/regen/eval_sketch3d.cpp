// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/eval_common.h"
#include "regen/sketch3d_def.h"

#include "sketch/sketch3d.h"

#include <array>

namespace construe::regen {

namespace {

using sketch3d::ConstraintType;

struct Named {
    ConstraintType type;
    const char* name;
};
constexpr std::array<Named, 15> NAMES = {{{ConstraintType::Coincident, "coincident"},
                                          {ConstraintType::AlongX, "alongX"},
                                          {ConstraintType::AlongY, "alongY"},
                                          {ConstraintType::AlongZ, "alongZ"},
                                          {ConstraintType::Parallel, "parallel"},
                                          {ConstraintType::Perpendicular, "perpendicular"},
                                          {ConstraintType::Tangent, "tangent"},
                                          {ConstraintType::PointOnCurve, "pointOnCurve"},
                                          {ConstraintType::PointInPlane, "pointInPlane"},
                                          {ConstraintType::OnVertex, "onVertex"},
                                          {ConstraintType::Fix, "fix"},
                                          {ConstraintType::Distance, "distance"},
                                          {ConstraintType::Length, "length"},
                                          {ConstraintType::Radius, "radius"},
                                          {ConstraintType::Angle, "angle"}}};

}

std::optional<ConstraintType> sketch3dConstraintType(const std::string& name) {
    for (const auto& n : NAMES)
        if (name == n.name) return n.type;
    return std::nullopt;
}

const char* sketch3dConstraintName(ConstraintType t) {
    for (const auto& n : NAMES)
        if (n.type == t) return n.name;
    return "";
}

sketch3d::Data sketch3dData(const Json& def) {
    sketch3d::Data d;
    auto str = [](const Json& j, const char* k) { return j.contains(k) && j[k].is_string() ? j[k].get<std::string>() : std::string(); };
    if (def.contains("entities") && def["entities"].is_array())
        for (const auto& j : def["entities"]) {
            sketch3d::Entity e;
            e.id = str(j, "id");
            e.construction = j.value("construction", false);
            const std::string t = str(j, "type");
            if (t == "point") {
                e.type = sketch3d::EntityType::Point;
                e.p = Point3(j.value("x", 0.0), j.value("y", 0.0), j.value("z", 0.0));
            } else if (t == "line") {
                e.type = sketch3d::EntityType::Line;
                e.p1 = str(j, "p1"), e.p2 = str(j, "p2");
            } else if (t == "arc") {
                e.type = sketch3d::EntityType::Arc;
                e.center = str(j, "center"), e.start = str(j, "start"), e.end = str(j, "end");
            } else {
                e.type = sketch3d::EntityType::Spline;
                if (j.contains("poles") && j["poles"].is_array())
                    for (const auto& p : j["poles"]) e.poles.push_back(p.get<std::string>());
            }
            d.entities.push_back(std::move(e));
        }
    if (def.contains("constraints") && def["constraints"].is_array())
        for (const auto& j : def["constraints"]) {
            const auto t = sketch3dConstraintType(str(j, "type"));
            if (!t) continue;
            sketch3d::Constraint c;
            c.id = str(j, "id");
            c.type = *t;
            if (j.contains("refs") && j["refs"].is_array())
                for (const auto& r : j["refs"]) c.refs.push_back(r.get<std::string>());
            if (j.contains("target") && j["target"].is_array() && j["target"].size() == 3)
                c.target = Point3(j["target"][0].get<double>(), j["target"][1].get<double>(), j["target"][2].get<double>());
            c.bound = str(j, "bound");
            d.constraints.push_back(std::move(c));
        }
    return d;
}

namespace detail {

void evalSketch3d(Ctx& c, const PartState& in, PartState& st, const doc::Feature& f) {
    const Json& def = f.pattern()->def();
    const sketch3d::Data data = sketch3dData(def);
    sketch3d::Input input;
    const Json& cons = def["constraints"];
    for (size_t i = 0; i < cons.size(); ++i) {
        const Json& j = cons[i];
        const std::string id = j.value("id", std::string()), type = j.value("type", std::string());
        const std::string sub = "/constraints/" + std::to_string(i);
        if (j.contains("value") && j["value"].is_string()) {
            const auto v = c.field(j["value"].get<std::string>(), type == "angle" ? expr::Expected(expr::ANGLE) : expr::Expected(expr::LENGTH), sub + "/value");
            if (v) input.values[id] = *v;
        } else if (type == "pointInPlane") {
            if (const auto pl = refPlane(c, in, j["plane"], sub + "/plane")) input.planes[id] = {pl->origin, pl->normal.normalized()};
        } else if (type == "onVertex") {
            if (const auto p = refPoint(c, in, Json{{"vertex", j["vertex"]}}, sub)) input.vertices[id] = *p;
        }
    }
    if (c.hasError()) return;
    auto sol = std::make_shared<sketch3d::Solution>(sketch3d::solve(data, input));
    const bool err = sol->status == sketch::SketchStatus::Conflict || sol->status == sketch::SketchStatus::NotConverged ||
                     sol->status == sketch::SketchStatus::Error;
    for (const auto& m : sol->messages) c.push(m.code != "SKETCH_REDUNDANT" && err, m, {});
    SketchEntry e;
    e.result.status = sol->status;
    e.result.dof = sol->dof;
    e.result.conflicts = sol->conflicts;
    e.result.redundant = sol->redundant;
    e.result.messages = sol->messages;
    e.frame = Plane{};
    for (const auto& cv : sol->curves) {
        auto& list = cv.construction ? e.constructionCurves : e.curves;
        if (cv.type == sketch3d::EntityType::Line) list.push_back({cv.id, WorldCurve::Kind::Line, cv.a, cv.b, {}, Vec3::UnitZ(), 0});
        else if (cv.type == sketch3d::EntityType::Arc) list.push_back({cv.id, WorldCurve::Kind::Arc, cv.a, cv.b, cv.center, cv.normal, cv.radius});
    }
    e.points = sol->points;
    e.space = std::move(sol);
    st.sketches[f.id()] = std::move(e);
}

}

}
