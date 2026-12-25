// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_features/elastic_json.h"
#include "api_features/features.h"

#include "api/errors.h"
#include "api/theme_host.h"
#include "doc/model.h"
#include "doc/document_io.h"
#include "doc/naming.h"
#include "regen/elastic_part.h"
#include "regen/part_model.h"

#include <algorithm>
#include <cstdio>
#include <tuple>
#include <set>
#include <string>
#include <vector>

namespace construe::api_features {

namespace {

constexpr double TORSION_MODEL_GAP = 0.1;

Status partHost(const doc::Document& d) {
    const doc::Element& a = d.active();
    if (a.isBody() || a.isDrawing() || a.isSpecification()) return notPart(a.id());
    return okStatus();
}

Result<doc::Document> reread(const Json& tree) {
    auto d = doc::readDocumentJson(tree);
    if (d) return std::move(*d);
    if (d.error().code != "DOC_SCHEMA") return d.error();
    Error e("API_INVALID_DEFINITION");
    e.params = d.error().params;
    e.path = d.error().path;
    return e;
}

std::string num(double v, const char* unit = "") {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.10g", v);
    std::string s = buf;
    if (*unit) s += std::string(" ") + unit;
    return s;
}

std::set<std::string> variableNames(const doc::Document& d) {
    std::set<std::string> out;
    for (const auto& v : d.variables()) out.insert(v.name);
    return out;
}

std::string freeName(const std::set<std::string>& used, const std::string& base) {
    if (!used.count(base)) return base;
    for (int i = 2;; ++i)
        if (!used.count(base + std::to_string(i))) return base + std::to_string(i);
}

std::pair<std::string, std::string> roundSection(const Json& sketch) {
    if (!sketch.contains("entities") || !sketch.contains("constraints")) return {};
    std::string circle, center;
    for (const auto& e : sketch["entities"])
        if (e.value("type", std::string()) == "circle") {
            if (!circle.empty()) return {};
            circle = e.value("id", std::string());
            center = e.value("center", std::string());
        }
    if (circle.empty()) return {};
    std::string dia, rad;
    for (const auto& c : sketch["constraints"]) {
        const std::string t = c.value("type", std::string());
        const Json refs = c.value("refs", Json::array());
        if (t == "diameter" && refs.size() == 1 && refs[0] == circle) dia = c.value("value", std::string());
        if (t == "radius" && refs.size() == 1 && refs[0] == circle) dia = "2 * (" + c.value("value", std::string()) + ")";
        if (t == "distanceX" && refs.size() == 2 && refs[0] == "origin" && refs[1] == center) rad = c.value("value", std::string());
    }
    if (dia.empty() || rad.empty()) return {};
    return {dia, rad};
}

Json featureRecord(const std::string& id, const std::string& name, Json body) {
    Json f = {{"id", id}, {"type", body["type"]}, {"name", name}, {"suppressed", false}};
    for (auto it = body.begin(); it != body.end(); ++it)
        if (it.key() != "type") f[it.key()] = it.value();
    return f;
}

}

Status Features::setElastic(const Json& elastic) {
    ThemeHost h(*s_);
    if (auto s = h.checkNoDrag(); !s) return s;
    const doc::Document d = *h.document();
    if (auto s = partHost(d); !s) return s;
    if (d.active().kind() != "part") return notPart(d.active().id());
    if (!elastic.is_null() && !elastic.is_object()) return Error("API_INVALID_ARGUMENT").with("name", std::string("elastic"));
    Json tree = doc::documentToJsonValue(d);
    Json& el = tree["elements"][size_t(d.activeIndex())];
    if (elastic.is_null()) el.erase("elastic");
    else el["elastic"] = elastic;
    auto nd = reread(tree);
    if (!nd) return nd.error();
    return h.commit(std::move(*nd), "undo.setElastic");
}

Result<Json> Features::makeElastic() {
    ThemeHost h(*s_);
    if (auto s = h.checkNoDrag(); !s) return s.error();
    const doc::Document d = *h.document();
    if (auto s = partHost(d); !s) return s.error();
    if (d.active().kind() != "part") return notPart(d.active().id());
    if (d.active().elastic()) return Error("API_INVALID_ARGUMENT").with("name", std::string("elastic"));
    Json tree = doc::documentToJsonValue(d);
    Json& el = tree["elements"][size_t(d.activeIndex())];
    Json field = {{"kind", "table"}};
    for (auto& f : el["features"]) {
        if (f.value("type", std::string()) != "sweep" || !f.contains("path") || !f["path"].value("helix", false)) continue;
        Json sketch;
        for (const auto& s : el["features"])
            if (s.value("id", std::string()) == f.value("sketch", std::string())) sketch = s;
        const auto [dia, rad] = roundSection(sketch);
        if (dia.empty() || !f.contains("pitch") || !f.contains("turns")) break;
        const std::string pitch = f["pitch"].get<std::string>(), turns = f["turns"].get<std::string>();
        doc::Document ids = d;
        const std::string state = freeName(variableNames(d), "L");
        const std::string free = "(" + turns + ") * (" + pitch + ") + " + dia;
        tree["variables"].push_back({{"id", doc::allocate(ids, doc::IdKind::Variable)}, {"name", state}, {"expr", free},
                                     {"comment", "Длина пружины (переменная состояния)"}});
        tree["counters"] = doc::documentToJsonValue(ids)["counters"];
        f["pitch"] = "(" + state + " - " + dia + ") / (" + turns + ")";
        field = {{"kind", "compression"},
                 {"params", {{"d", dia}, {"D", "2 * (" + rad + ")"}, {"n", turns}, {"n1", turns}, {"n3", "0"}, {"L0", free}}},
                 {"state", state}};
        break;
    }
    el["elastic"] = field;
    auto nd = reread(tree);
    if (!nd) return nd.error();
    if (auto s = h.commit(std::move(*nd), "undo.makeElastic"); !s) return s.error();
    return field;
}

Result<Json> Features::createSpringPart(const Json& variantJson, const std::optional<std::array<double, 3>>& position) {
    ThemeHost h(*s_);
    if (auto s = h.checkNoDrag(); !s) return s.error();
    auto variant = variantOf(variantJson);
    if (!variant) return variant.error();
    const elastic::Params& p = variant->params;
    doc::Document d = *h.document();
    if (auto s = partHost(d); !s) return s.error();
    const bool assembly = d.active().isAssembly();
    const bool helical = p.kind == elastic::Kind::Compression || p.kind == elastic::Kind::Extension || p.kind == elastic::Kind::Torsion;
    const bool strip = p.kind == elastic::Kind::Cantilever || p.kind == elastic::Kind::TwoSupport || p.kind == elastic::Kind::Spiral;
    if (!helical && !strip) return Error("API_INVALID_ARGUMENT").with("name", std::string("kind"));
    if (helical && !(p.d > 0 && p.D > p.d && p.n > 0)) return Error("API_INVALID_ARGUMENT").with("name", std::string("params"));
    if (strip && !(p.width > 0 && p.thickness > 0 && p.length > 0)) return Error("API_INVALID_ARGUMENT").with("name", std::string("params"));
    elastic::Material m;
    m.E = 206000, m.G = 78500, m.nu = 0.3;
    auto spring = elastic::calculate(p, m);
    if (!spring) return Error("API_INVALID_ARGUMENT").with("name", std::string("params")).with("code", spring.error().code);

    const auto used = variableNames(d);
    int k = 1;
    while (used.count("spr" + std::to_string(k) + "_d") || used.count("spr" + std::to_string(k) + "_b")) ++k;
    const std::string base = "spr" + std::to_string(k) + "_";
    auto var = [&](const std::string& n) { return base + n; };
    std::vector<std::tuple<std::string, std::string, std::string>> vars;
    Json params = Json::object();
    Json model = Json::array();
    const std::string elId = doc::allocate(d, doc::IdKind::Element);
    const std::string sketchId = doc::allocate(d, doc::IdKind::Feature), bodyId = doc::allocate(d, doc::IdKind::Feature);
    std::string state;
    if (helical) {
        const double n1 = p.n1 > 0 ? p.n1 : p.n;
        vars = {{var("d"), num(p.d, "mm"), "Диаметр проволоки"},
                {var("D"), num(p.D, "mm"), "Средний диаметр пружины"},
                {var("n"), num(p.n), "Число рабочих витков"},
                {var("n1"), num(n1), "Полное число витков модели"}};
        params = {{"d", var("d")}, {"D", var("D")}, {"n", var("n")}, {"n1", var("n1")}};
        std::string pitch;
        if (p.kind == elastic::Kind::Torsion) {
            vars.emplace_back(var("gap"), num(std::max(p.gap, TORSION_MODEL_GAP * p.d), "mm"), "Зазор между витками");
            params["gap"] = var("gap");
            if (p.leg1 > 0) params["leg1"] = num(p.leg1, "mm");
            if (p.leg2 > 0) params["leg2"] = num(p.leg2, "mm");
            pitch = var("d") + " + " + var("gap");
        } else {
            params["n3"] = "0";
            vars.emplace_back(var("L0"), num(spring->free, "mm"), "Длина пружины в свободном состоянии");
            vars.emplace_back(var("L"), var("L0"), "Длина пружины (переменная состояния)");
            params["L0"] = var("L0");
            if (p.kind == elastic::Kind::Extension && p.F0 > 0) params["F0"] = num(p.F0, "N");
            state = var("L");
            pitch = "(" + var("L") + " - " + var("d") + ") / " + var("n1");
        }
        const std::string e1 = doc::allocate(d, doc::IdKind::Entity), e2 = doc::allocate(d, doc::IdKind::Entity);
        const std::string c1 = doc::allocate(d, doc::IdKind::Constraint), c2 = doc::allocate(d, doc::IdKind::Constraint),
                          c3 = doc::allocate(d, doc::IdKind::Constraint);
        model.push_back(featureRecord(
            sketchId, "Эскиз1",
            {{"type", "sketch"},
             {"plane", {{"datum", "plane:front"}}},
             {"entities", Json::array({{{"id", e1}, {"type", "point"}, {"x", p.D / 2}, {"y", p.d / 2}},
                                       {{"id", e2}, {"type", "circle"}, {"center", e1}, {"r", p.d / 2}}})},
             {"constraints", Json::array({{{"id", c1}, {"type", "distanceX"}, {"refs", {"origin", e1}}, {"value", var("D") + " / 2"}, {"driving", true}},
                                          {{"id", c2}, {"type", "diameter"}, {"refs", {e2}}, {"value", var("d")}, {"driving", true}},
                                          {{"id", c3}, {"type", "distanceY"}, {"refs", {"origin", e1}}, {"value", var("d") + " / 2"}, {"driving", true}}})}}));
        model.push_back(featureRecord(bodyId, "Протягивание1",
                                      {{"type", "sweep"}, {"sketch", sketchId}, {"profiles", "all"}, {"path", {{"helix", true}}},
                                       {"axis", {{"datum", "axis:y"}}}, {"pitch", pitch}, {"turns", var("n1")}, {"operation", "add"}}));
    } else {
        vars = {{var("b"), num(p.width, "mm"), "Ширина ленты"},
                {var("s"), num(p.thickness, "mm"), "Толщина ленты"},
                {var("l"), num(p.length, "mm"), p.kind == elastic::Kind::Spiral ? "Развёрнутая длина ленты" : "Рабочая длина пластины"}};
        params = {{"width", var("b")}, {"thickness", var("s")}, {"length", var("l")}};
        if (p.kind == elastic::Kind::Spiral && p.efficiency != 1) params["efficiency"] = num(p.efficiency);
        std::vector<std::string> pt, ln, cs;
        for (int i = 0; i < 4; ++i) pt.push_back(doc::allocate(d, doc::IdKind::Entity));
        for (int i = 0; i < 4; ++i) ln.push_back(doc::allocate(d, doc::IdKind::Entity));
        for (int i = 0; i < 7; ++i) cs.push_back(doc::allocate(d, doc::IdKind::Constraint));
        const double L = p.length, T = p.thickness;
        Json entities = Json::array({{{"id", pt[0]}, {"type", "point"}, {"x", 0}, {"y", 0}},
                                     {{"id", pt[1]}, {"type", "point"}, {"x", L}, {"y", 0}},
                                     {{"id", pt[2]}, {"type", "point"}, {"x", L}, {"y", T}},
                                     {{"id", pt[3]}, {"type", "point"}, {"x", 0}, {"y", T}}});
        for (int i = 0; i < 4; ++i) entities.push_back({{"id", ln[i]}, {"type", "line"}, {"p1", pt[i]}, {"p2", pt[(i + 1) % 4]}});
        Json constraints = Json::array({{{"id", cs[0]}, {"type", "fix"}, {"refs", {pt[0]}}, {"target", {0, 0}}},
                                        {{"id", cs[1]}, {"type", "horizontal"}, {"refs", {ln[0]}}},
                                        {{"id", cs[2]}, {"type", "horizontal"}, {"refs", {ln[2]}}},
                                        {{"id", cs[3]}, {"type", "vertical"}, {"refs", {ln[1]}}},
                                        {{"id", cs[4]}, {"type", "vertical"}, {"refs", {ln[3]}}},
                                        {{"id", cs[5]}, {"type", "distanceX"}, {"refs", {pt[0], pt[1]}}, {"value", var("l")}, {"driving", true}},
                                        {{"id", cs[6]}, {"type", "distanceY"}, {"refs", {pt[0], pt[3]}}, {"value", var("s")}, {"driving", true}}});
        model.push_back(featureRecord(sketchId, "Эскиз1",
                                      {{"type", "sketch"}, {"plane", {{"datum", "plane:front"}}}, {"entities", entities}, {"constraints", constraints}}));
        model.push_back(featureRecord(bodyId, "Выдавливание1",
                                      {{"type", "extrude"}, {"sketch", sketchId}, {"profiles", "all"}, {"direction", "symmetric"},
                                       {"end", {{"type", "blind"}, {"depth", var("b")}}}, {"operation", "add"}, {"targets", "all"}}));
    }
    Json field = {{"kind", elastic::kindName(p.kind)}, {"params", params}};
    if (p.kind == elastic::Kind::Compression || p.kind == elastic::Kind::Extension || p.kind == elastic::Kind::Torsion) {
        field["springClass"] = p.springClass;
        field["grade"] = p.grade;
        field["wire"] = wireName(p.wire);
    }
    if (p.kind == elastic::Kind::Compression && p.ends != elastic::Ends::Fixed) field["ends"] = endsName(p.ends);
    if (p.leftHand) field["leftHand"] = true;
    if (!state.empty()) field["state"] = state;
    if (variant->points.p1.value != 0 || variant->points.p2.value != 0)
        field["points"] = {num(variant->points.p1.value, elastic::angular(p.kind) ? "rad" : "mm"),
                           num(variant->points.p2.value, elastic::angular(p.kind) ? "rad" : "mm")};

    std::set<std::string> names;
    for (const auto& e : d.elements()) names.insert(e.name());
    int n = 1;
    while (names.count("Пружина " + std::to_string(n))) ++n;
    const std::string name = "Пружина " + std::to_string(n);
    Json element = {{"id", elId}, {"kind", "part"}, {"name", name}, {"rollback", nullptr}, {"features", model}};
    element["material"] = {{"name", "Сталь 60С2А"}, {"density", 7850}, {"youngModulus", 206000}, {"poisson", 0.3},
                           {"yieldStrength", 1375}, {"tensileStrength", 1570}, {"shearModulus", 78500}, {"color", "#7F8387"},
                           {"hatch", "metal"}};
    element["elastic"] = field;
    std::vector<std::string> varIds;
    for (size_t i = 0; i < vars.size(); ++i) varIds.push_back(doc::allocate(d, doc::IdKind::Variable));
    Json tree = doc::documentToJsonValue(d);
    for (size_t i = 0; i < vars.size(); ++i)
        tree["variables"].push_back({{"id", varIds[i]}, {"name", std::get<0>(vars[i])}, {"expr", std::get<1>(vars[i])}, {"comment", std::get<2>(vars[i])}});
    tree["elements"].push_back(element);
    auto nd = reread(tree);
    if (!nd) return nd.error();
    Json out = {{"element", elId}};
    if (assembly) {
        doc::Instance in;
        in.id() = doc::allocate(*nd, doc::IdKind::Instance);
        in.refElement() = elId;
        h.placeNewInstance(nd->active(), in, name, position);
        nd->active().instances().push_back(in);
        out["instance"] = in.id();
    }
    if (auto s = h.commit(std::move(*nd), "undo.createSpringPart"); !s) return s.error();
    return out;
}

Result<Json> Features::elasticResult() const {
    ThemeHost h(*s_);
    const auto d = h.document();
    if (auto s = partHost(*d); !s) return s.error();
    const auto r = h.result();
    if (!r || !r->final || !r->final->elastic) return Json(nullptr);
    const regen::ElasticEntry& e = *r->final->elastic;
    Json out = {{"params", paramsJson(e.params)}, {"state", e.state}};
    if (e.spring) out["spring"] = springJson(*e.spring);
    if (e.working) out["working"] = {{"p1", stateJson(e.working->p1)}, {"p2", stateJson(e.working->p2)}, {"p3", stateJson(e.working->p3)}};
    if (e.value) out["value"] = *e.value;
    if (e.current) out["current"] = stateJson(*e.current);
    Json messages = Json::array();
    for (const auto& m : e.messages) {
        Json params = Json::object();
        for (const auto& [key, v] : m.e.params) {
            if (const auto* s = std::get_if<std::string>(&v)) params[key] = *s;
            else if (const auto* x = std::get_if<double>(&v)) params[key] = *x;
        }
        messages.push_back({{"error", m.error}, {"code", m.e.code}, {"params", params}});
    }
    out["messages"] = messages;
    return out;
}

}
