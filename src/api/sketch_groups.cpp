// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api/sketch_groups_internal.h"

#include "api/errors.h"
#include "doc/traverse.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "regen/assembly_model.h"
#include "base_geom/approx.h"
#include "base_error/cancel.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/types.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "kernel/kernel_fwd.h"
#include "kernel/operation_params.h"
#include "kernel/profile.h"
#include "kernel/projection.h"
#include "kernel/shape.h"
#include "regen/public_constants.h"
#include "regen/names.h"
#include "kernel/history.h"
#include "base_json/json.h"
#include "sheet/sheet_fwd.h"
#include "sketch/projection.h"
#include "sketch/result.h"
#include "regen/part_model.h"
#include "regen/frame_profile.h"
#include "sketch/sketch.h"
#include "regen/connections.h"
#include "regen/part_queries.h"
#include "regen/rebuild.h"
#include "sketch/formula_curve.h"
#include "solutions/solutions.h"
#include "sketch/curves.h"
#include "sketch/offset.h"
#include "sketch/primitives.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <numbers>
#include <set>
#include <tuple>

namespace construe::api {

std::map<std::string, sketch::GroupParam> groupParamsFromJson(const Json& params) {
    std::map<std::string, sketch::GroupParam> out;
    if (!params.is_object()) return out;
    for (auto it = params.begin(); it != params.end(); ++it) {
        const Json& v = it.value();
        if (v.is_string()) out[it.key()] = sketch::GroupParam::str(v.get<std::string>());
        else if (v.is_boolean()) out[it.key()] = sketch::GroupParam::boolean(v.get<bool>());
        else if (v.is_number()) out[it.key()] = sketch::GroupParam::num(v.get<double>());
    }
    return out;
}

Json groupParamsToJson(const std::map<std::string, sketch::GroupParam>& params) {
    Json p = Json::object();
    for (const auto& [k, v] : params) {
        switch (v.kind) {
            case sketch::GroupParam::Kind::Number: p[k] = v.number; break;
            case sketch::GroupParam::Kind::Text: p[k] = v.text; break;
            case sketch::GroupParam::Kind::Flag: p[k] = v.flag; break;
        }
    }
    return p;
}

namespace {

Status checkKeys(const Json& params, const std::vector<std::string>& keys) {
    if (!params.is_object()) return badArg("params");
    for (const auto& k : keys)
        if (!params.contains(k)) return badArg(k);
    for (auto it = params.begin(); it != params.end(); ++it)
        if (std::find(keys.begin(), keys.end(), it.key()) == keys.end()) return badArg(it.key());
    return okStatus();
}

Result<double> constant(const Json& params, const std::string& key, expr::Dim dim, const expr::DocumentUnits& units,
                        const expr::Env& env) {
    const Json& v = params[key];
    if (!v.is_string() || v.get<std::string>().empty()) return badArg(key);
    const expr::Env none = [](const std::string&) -> expr::EnvValue { return std::nullopt; };
    auto q = expr::evaluateField(v.get<std::string>(), dim, env ? env : none, units);
    if (!q) return badArg(key);
    return q->value;
}

Result<int> count(const Json& params, const std::string& key, int lo, const expr::DocumentUnits& units, const expr::Env& env) {
    const Json& v = params[key];
    double d = 0;
    if (v.is_number()) {
        d = v.get<double>();
        if (d != std::floor(d)) return badArg(key);
    } else {
        auto q = constant(params, key, expr::DIMLESS, units, env);
        if (!q) return q.error();
        d = std::round(*q);
        if (std::abs(*q - d) > sketch::PATTERN_COUNT_TOL) return badArg(key);
    }
    if (d < lo || d > sketch::PATTERN_MAX_INSTANCES) return badArg(key);
    return static_cast<int>(d);
}

Status checkPatternSources(const sketch::SketchData& s, const std::vector<std::string>& sources, const std::string& selfId) {
    if (sources.empty()) return invalidItems("", "sources");
    std::set<std::string> owned, seen;
    for (const auto& e : s.entities)
        for (const auto& p : sketch::ownedPoints(e)) owned.insert(p);
    const sketch::Group* self = s.findGroup(selfId);
    for (const auto& id : sources) {
        const sketch::Entity* e = s.findEntity(id);
        if (!e) return invalidItems(id, "sources");
        const bool kindOk = sketch::acceptsElement(s, sketch::SketchOp::LinearPattern, id) &&
                            (e->type != sketch::EntityType::Point || !owned.count(id));
        if (!kindOk || !seen.insert(id).second || (self && self->hasMember(id))) return invalidItems(id, "sources");
    }
    return okStatus();
}

}

Result<std::vector<sketch::GroupItem>> generateGroup(const sketch::SketchData& s, const std::string& type,
                                                     const std::vector<std::string>& sources, const Json& params,
                                                     const expr::DocumentUnits& units, const expr::Env& env,
                                                     const std::string& selfId, const sketch::Group* old) {
    if (type == "linearPattern") {
        const bool withLine = params.is_object() && params.contains("line");
        const bool withLine2 = params.is_object() && params.contains("line2");
        std::vector<std::string> keys = {"count1", "step1", "angle1", "count2", "step2", "angle2"};
        if (withLine) keys.push_back("line");
        if (withLine2) keys.push_back("line2");
        if (auto st = checkKeys(params, keys); !st) return st.error();
        sketch::LinearPattern p;
        auto c1 = count(params, "count1", 1, units, env);
        if (!c1) return c1.error();
        auto c2 = count(params, "count2", 1, units, env);
        if (!c2) return c2.error();
        p.count1 = *c1, p.count2 = *c2;
        if (p.count1 * p.count2 < 2 || p.count1 * p.count2 > sketch::PATTERN_MAX_INSTANCES) return badArg("count1");
        for (auto [key, out, dim] : {std::tuple{"step1", &p.step1, expr::LENGTH}, std::tuple{"angle1", &p.angle1, expr::ANGLE},
                                     std::tuple{"step2", &p.step2, expr::LENGTH}, std::tuple{"angle2", &p.angle2, expr::ANGLE}}) {
            auto v = constant(params, key, dim, units, env);
            if (!v) return v.error();
            if (dim == expr::LENGTH && *v <= 0) return badArg(key);
            *out = *v;
        }
        for (const char* key : {"line", "line2"}) {
            if (!params.contains(key)) continue;
            if (!params[key].is_string()) return badArg(key);
            const std::string id = params[key].get<std::string>();
            const sketch::Entity* l = s.findEntity(id);
            const sketch::Group* self = s.findGroup(selfId);
            const bool proj = l && l->type == sketch::EntityType::Projected;
            if (!l || (l->type != sketch::EntityType::Line && !proj) || (self && self->hasMember(id))) return badArg(key);
            const auto seg = sketch::patternAxisSegment(s, id);
            if (proj && !seg && s.projections.count(id)) return badArg(key);
            if (!proj && !seg) return badArg(key);
            if (seg && (seg->second - seg->first).norm() <= 1e-9) return badArg(key);
            (std::string(key) == "line" ? p.line : p.line2) = id;
        }
        if (auto st = checkPatternSources(s, sources, selfId); !st) return st.error();
        return sketch::linearPatternItems(s, sources, p);
    }
    if (type == "circularPattern") {
        if (auto st = checkKeys(params, {"center", "count", "angle"}); !st) return st.error();
        sketch::CircularPattern p;
        if (!params["center"].is_string()) return badArg("center");
        p.center = params["center"].get<std::string>();
        if (p.center != "origin") {
            const sketch::Entity* c = s.findEntity(p.center);
            const sketch::Group* self = s.findGroup(selfId);
            const bool proj = c && c->type == sketch::EntityType::Projected;
            const bool pointProj = proj && (!s.projections.count(p.center) || sketch::patternCenterPoint(s, p.center));
            if (!c || (c->type != sketch::EntityType::Point && !pointProj) ||
                std::find(sources.begin(), sources.end(), p.center) != sources.end() || (self && self->hasMember(p.center)))
                return badArg("center");
        }
        auto n = count(params, "count", 2, units, env);
        if (!n) return n.error();
        p.count = *n;
        auto a = constant(params, "angle", expr::ANGLE, units, env);
        if (!a) return a.error();
        if (!(std::abs(*a) > 0 && std::abs(*a) <= 2 * std::numbers::pi + sketch::PATTERN_FULL_TOL)) return badArg("angle");
        p.angle = *a;
        if (auto st = checkPatternSources(s, sources, selfId); !st) return st.error();
        return sketch::circularPatternItems(s, sources, p);
    }
    if (type == "polygon" || type == "star") {
        if (!sources.empty()) return invalidItems("", "sources");
        const bool poly = type == "polygon";
        if (auto st = checkKeys(params, poly ? std::vector<std::string>{"sides", "inscribed", "x", "y", "size", "angle"}
                                             : std::vector<std::string>{"rays", "d1", "d2", "x", "y", "angle"});
            !st)
            return st.error();
        auto n = count(params, poly ? "sides" : "rays", 3, units, env);
        if (!n || *n > sketch::PRIMITIVE_MAX_SIDES) return badArg(poly ? "sides" : "rays");
        sketch::PrimitivePlacement start;
        for (auto [key, out] : {std::pair{"x", &start.x}, std::pair{"y", &start.y}, std::pair{"angle", &start.angle}}) {
            if (!params[key].is_number()) return badArg(key);
            *out = params[key].get<double>();
        }
        if (poly) {
            if (!params["inscribed"].is_boolean()) return badArg("inscribed");
            if (!params["size"].is_number() || !(params["size"].get<double>() > 0)) return badArg("size");
            start.size = params["size"].get<double>();
            sketch::PolygonParams p;
            p.sides = *n;
            p.inscribed = params["inscribed"].get<bool>();
            p.start = start;
            return sketch::polygonItems(s, old, p);
        }
        sketch::StarParams p;
        p.rays = *n;
        p.start = start;
        auto d1 = constant(params, "d1", expr::LENGTH, units, env);
        if (!d1 || !(*d1 > 0)) return badArg("d1");
        auto d2 = constant(params, "d2", expr::LENGTH, units, env);
        if (!d2 || !(*d2 > 0) || std::abs(*d2 - *d1) <= 1e-9 * std::max(*d1, *d2)) return badArg("d2");
        p.d1 = *d1, p.d2 = *d2;
        p.d1Text = params["d1"].get<std::string>(), p.d2Text = params["d2"].get<std::string>();
        return sketch::starItems(s, old, p);
    }
    if (type == "slot") {
        if (!sources.empty()) return invalidItems("", "sources");
        if (!params.is_object() || !params.contains("shape") || !params["shape"].is_string()) return badArg("shape");
        const std::string shape = params["shape"].get<std::string>();
        if (shape != "straight" && shape != "arc") return badArg("shape");
        sketch::SlotParams p;
        p.arc = shape == "arc";
        if (auto st = checkKeys(params, p.arc ? std::vector<std::string>{"shape", "width", "length", "x", "y", "angle", "radius"}
                                              : std::vector<std::string>{"shape", "width", "length", "x", "y", "angle"});
            !st)
            return st.error();
        for (auto [key, out] : {std::pair{"x", &p.start.x}, std::pair{"y", &p.start.y}, std::pair{"angle", &p.start.angle}}) {
            if (!params[key].is_number()) return badArg(key);
            *out = params[key].get<double>();
        }
        if (p.arc) {
            if (!params["radius"].is_number() || !(params["radius"].get<double>() > 0)) return badArg("radius");
            p.radius = params["radius"].get<double>();
        }
        for (auto [key, out, text] : {std::tuple{"width", &p.width, &p.widthText}, std::tuple{"length", &p.length, &p.lengthText}}) {
            if (!params[key].is_string()) return badArg(key);
            auto v = constant(params, key, expr::LENGTH, units, env);
            if (!v || !(*v > 0)) return badArg(key);
            *out = *v, *text = params[key].get<std::string>();
        }
        double radius = p.radius;
        if (old)
            if (auto cur = sketch::slotPlacement(s, *old, true); cur && p.arc) radius = cur->size;
        if (const std::string bad = sketch::slotFits(p.arc, p.width, p.length, radius); !bad.empty()) return badArg(bad);
        return sketch::slotItems(s, old, p);
    }
    if (type == "offset") {
        if (auto st = checkKeys(params, {"distance"}); !st) return st.error();
        auto v = constant(params, "distance", expr::LENGTH, units, env);
        if (!v || !(std::abs(*v) > sketch::OFFSET_MIN)) return badArg("distance");
        auto r = sketch::offsetItems(s, sources, *v, offsetValueText(params["distance"].get<std::string>(), *v, units, env), selfId);
        if (r.error == "sources") return invalidItems(r.errorId, "sources");
        if (!r.error.empty()) return badArg("distance");
        return std::move(r.items);
    }
    return badArg("type");
}

std::string offsetValueText(const std::string& text, double value, const expr::DocumentUnits& units, const expr::Env& env) {
    if (value > 0) return text;
    std::string t = text;
    while (!t.empty() && std::isspace(static_cast<unsigned char>(t.front()))) t.erase(t.begin());
    if (!t.empty() && t.front() == '-') {
        const std::string rest = t.substr(1);
        const expr::Env none = [](const std::string&) -> expr::EnvValue { return std::nullopt; };
        if (auto q = expr::evaluateField(rest, expr::LENGTH, env ? env : none, units); q && std::abs(q->value + value) <= 1e-9 * std::max(1.0, -value))
            return rest;
    }
    return "-(" + text + ")";
}

Result<sketch::SketchData> rebuildGroup(const sketch::SketchData& s, const std::string& groupId, const std::string& type,
                                        const std::vector<std::string>& sources, const Json& params,
                                        const expr::DocumentUnits& units, const expr::Env& env, const Allocate& allocate) {
    const sketch::Group* old = s.findGroup(groupId);
    auto items = generateGroup(s, type, sources, params, units, env, groupId, old);
    if (!items) return items.error();
    sketch::Group g = old ? *old : sketch::Group{};
    g.id = groupId;
    g.type = type;
    g.sources = sources;
    g.params = groupParamsFromJson(params);
    return sketch::applyGroupItems(s, std::move(g), *items, allocate);
}

sketch::SketchData reconcileGroups(sketch::SketchData s, const expr::DocumentUnits& units, const expr::Env& env,
                                   const Allocate& allocate, const std::set<std::string>& retyped) {
    std::set<std::string> rebuiltForType;
    for (size_t pass = 0; pass <= s.groups.size() + 1; ++pass) {
        bool changed = false;
        for (size_t k = 0; k < s.groups.size() && !changed; ++k) {
            const sketch::Group g = s.groups[k];
            std::vector<std::string> sources;
            for (const auto& id : g.sources)
                if (s.findEntity(id)) sources.push_back(id);
            bool memberLost = false;
            for (const auto& m : g.members) memberLost = memberLost || (!s.findEntity(m.id) && !s.findConstraint(m.id));
            bool centerLost = false;
            if (auto it = g.params.find("center"); it != g.params.end() && it->second.text != "origin")
                centerLost = !s.findEntity(it->second.text);
            for (const char* key : {"line", "line2"})
                if (auto it = g.params.find(key); it != g.params.end()) centerLost = centerLost || !s.findEntity(it->second.text);
            const bool needsSources = g.type == "linearPattern" || g.type == "circularPattern";
            if (g.type == "offset" && (sources != g.sources || memberLost)) {
                s = sketch::removeGroup(std::move(s), g.id, true);
                changed = true;
            } else if (centerLost || (needsSources && sources.empty())) {
                s = sketch::removeGroup(std::move(s), g.id, false);
                changed = true;
            } else if (sources != g.sources || memberLost) {
                auto r = rebuildGroup(s, g.id, g.type, sources, groupParamsToJson(g.params), units, env, allocate);
                s = r ? std::move(*r) : sketch::removeGroup(std::move(s), g.id, false);
                changed = true;
            } else if (!rebuiltForType.count(g.id) &&
                       std::any_of(sources.begin(), sources.end(), [&](const std::string& id) { return retyped.count(id) > 0; })) {
                rebuiltForType.insert(g.id);
                auto r = rebuildGroup(s, g.id, g.type, sources, groupParamsToJson(g.params), units, env, allocate);
                s = r ? std::move(*r) : sketch::removeGroup(std::move(s), g.id, true);
                changed = true;
            }
        }
        if (!changed) break;
    }
    return s;
}

doc::Document rebuildVariableGroups(doc::Document d) {
    const auto units = regen::documentUnits(d);
    const expr::Env env = regen::documentVariables(d).env();
    auto usesNames = [](const sketch::Group& g) {
        for (const auto& [k, v] : g.params) {
            if (v.kind != sketch::GroupParam::Kind::Text || k == "center" || k == "line" || k == "line2") continue;
            auto ast = expr::parse(v.text);
            if (ast && !expr::references(*ast).empty()) return true;
        }
        return false;
    };
    const Allocate alloc = [&](bool entity) { return doc::allocate(d, entity ? doc::IdKind::Entity : doc::IdKind::Constraint); };
    doc::forEachSketchMut(d, [&](const sketch::SketchData& sd0, size_t) -> std::optional<sketch::SketchData> {
        if (sd0.groups.empty()) return std::nullopt;
        sketch::SketchData sd = sd0;
        bool changed = false;
        for (size_t k = 0; k < sd.groups.size(); ++k) {
            const sketch::Group g = sd.groups[k];
            if (!usesNames(g)) continue;
            if (auto r = rebuildGroup(sd, g.id, g.type, g.sources, groupParamsToJson(g.params), units, env, alloc)) {
                sd = reconcileGroups(std::move(*r), units, env, alloc);
                changed = true;
            }
        }
        if (!changed) return std::nullopt;
        return sd;
    });
    return d;
}

doc::Document migrateOffsetGroups(doc::Document d, bool* anyChanged) {
    const auto units = regen::documentUnits(d);
    const expr::Env env = regen::documentVariables(d).env();
    const Allocate alloc = [&](bool entity) { return doc::allocate(d, entity ? doc::IdKind::Entity : doc::IdKind::Constraint); };
    doc::forEachSketchMut(d, [&](const sketch::SketchData& sd0, size_t) -> std::optional<sketch::SketchData> {
        if (sd0.groups.empty()) return std::nullopt;
        sketch::SketchData sd = sd0;
        bool changed = false;
        for (size_t k = 0; k < sd.groups.size(); ++k) {
            const sketch::Group g = sd.groups[k];
            if (g.type != "offset") continue;
            const Json params = groupParamsToJson(g.params);
            auto items = generateGroup(sd, g.type, g.sources, params, units, env, g.id, &g);
            if (!items) continue;
            std::set<std::string> now, was;
            auto pole = [](const std::string& r) { return r.find("/pole") != std::string::npos; };
            for (const auto& it : *items)
                if (!pole(it.role)) now.insert(it.role);
            for (const auto& m : g.members)
                if (!pole(m.role)) was.insert(m.role);
            if (now == was) continue;
            if (auto r = rebuildGroup(sd, g.id, g.type, g.sources, params, units, env, alloc)) {
                sd = std::move(*r);
                changed = true;
            }
        }
        if (!changed) return std::nullopt;
        if (anyChanged) *anyChanged = true;
        return sd;
    });
    return d;
}

std::pair<sketch::SketchData, std::vector<std::string>> deleteGroupsOf(sketch::SketchData s, const std::vector<std::string>& ids) {
    std::vector<std::string> rest;
    std::set<std::string> groups;
    for (const auto& id : ids) {
        if (s.findGroup(id)) groups.insert(id);
        else if (const sketch::Group* g = s.groupOfMember(id)) groups.insert(g->id);
        else rest.push_back(id);
    }
    for (const auto& g : groups) s = sketch::removeGroup(std::move(s), g, false);
    return {std::move(s), std::move(rest)};
}

}
