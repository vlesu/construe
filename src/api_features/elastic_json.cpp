// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_features/elastic_json.h"

#include <utility>
#include <vector>

namespace construe::api_features {

namespace {

Error badArgument(const std::string& name) { return Error("API_INVALID_ARGUMENT").with("name", name); }

std::vector<std::pair<const char*, double elastic::Params::*>> numericFields() {
    using P = elastic::Params;
    return {{"d", &P::d},         {"D", &P::D},           {"n", &P::n},          {"n1", &P::n1},
            {"n3", &P::n3},       {"c1", &P::c1},         {"d1", &P::d1},        {"L0", &P::L0},
            {"F0", &P::F0},       {"hook", &P::hook},     {"leg1", &P::leg1},    {"leg2", &P::leg2},
            {"gap", &P::gap},     {"vmax", &P::vmax},     {"De", &P::De},        {"Di", &P::Di},
            {"t", &P::t},         {"h0", &P::h0},         {"flat", &P::flat},    {"edgeRadius", &P::edgeRadius},
            {"width", &P::width}, {"thickness", &P::thickness}, {"length", &P::length}, {"efficiency", &P::efficiency},
            {"allowStress", &P::allowStress}, {"stiffness", &P::stiffness}, {"stressPerForce", &P::stressPerForce},
            {"limit", &P::limit}};
}

}

std::string wireName(elastic::Wire w) {
    switch (w) {
        case elastic::Wire::Gost9389Class2: return "gost9389-2";
        case elastic::Wire::Gost1071: return "gost1071";
        case elastic::Wire::Gost14963: return "gost14963";
        default: return "gost9389-1";
    }
}

std::string endsName(elastic::Ends e) {
    switch (e) {
        case elastic::Ends::OneFixed: return "oneFixed";
        case elastic::Ends::Pivoted: return "pivoted";
        case elastic::Ends::Guided: return "guided";
        default: return "fixed";
    }
}

Json paramsJson(const elastic::Params& p) {
    Json j = Json::object();
    j["kind"] = elastic::kindName(p.kind);
    j["springClass"] = p.springClass;
    j["grade"] = p.grade;
    j["wire"] = wireName(p.wire);
    j["ends"] = endsName(p.ends);
    if (p.leftHand) j["leftHand"] = true;
    if (p.stretch) j["stretch"] = true;
    for (const auto& [name, field] : numericFields())
        if (p.*field != 0 && !(std::string(name) == "efficiency" && p.*field == 1) && !(std::string(name) == "n3" && p.*field == 1.5))
            j[name] = p.*field;
    if (p.n3 != 1.5) j["n3"] = p.n3;
    if (p.series != 1) j["series"] = p.series;
    if (p.parallel != 1) j["parallel"] = p.parallel;
    if (!p.table.empty()) {
        Json t = Json::array();
        for (const auto& pt : p.table) t.push_back({{"deformation", pt.deformation}, {"force", pt.force}});
        j["table"] = t;
    }
    return j;
}

Result<elastic::Params> paramsOf(const Json& j) {
    if (!j.is_object()) return badArgument("params");
    elastic::Params p;
    const auto kind = elastic::kindOf(j.value("kind", std::string()));
    if (!kind) return badArgument("kind");
    p.kind = *kind;
    auto integer = [&](const char* name, int& to) -> bool {
        if (!j.contains(name)) return true;
        if (!j[name].is_number_integer()) return false;
        to = j[name].get<int>();
        return true;
    };
    if (!integer("springClass", p.springClass)) return badArgument("springClass");
    if (!integer("grade", p.grade)) return badArgument("grade");
    if (!integer("series", p.series)) return badArgument("series");
    if (!integer("parallel", p.parallel)) return badArgument("parallel");
    if (j.contains("wire")) {
        if (!j["wire"].is_string()) return badArgument("wire");
        const std::string w = j["wire"].get<std::string>();
        p.wire = w == "gost9389-2" ? elastic::Wire::Gost9389Class2
                 : w == "gost1071" ? elastic::Wire::Gost1071
                 : w == "gost14963" ? elastic::Wire::Gost14963
                                    : elastic::Wire::Gost9389Class1;
    }
    if (j.contains("ends")) {
        if (!j["ends"].is_string()) return badArgument("ends");
        const std::string e = j["ends"].get<std::string>();
        p.ends = e == "oneFixed" ? elastic::Ends::OneFixed
                 : e == "pivoted" ? elastic::Ends::Pivoted
                 : e == "guided" ? elastic::Ends::Guided
                                 : elastic::Ends::Fixed;
    }
    p.leftHand = j.value("leftHand", false);
    p.stretch = j.value("stretch", false);
    for (const auto& [name, field] : numericFields()) {
        if (!j.contains(name)) continue;
        if (!j[name].is_number()) return badArgument(name);
        p.*field = j[name].get<double>();
    }
    if (j.contains("table")) {
        if (!j["table"].is_array()) return badArgument("table");
        for (const auto& t : j["table"]) {
            if (!t.is_object() || !t.contains("deformation") || !t.contains("force") || !t["deformation"].is_number() ||
                !t["force"].is_number())
                return badArgument("table");
            p.table.push_back({t["deformation"].get<double>(), t["force"].get<double>()});
        }
    }
    return p;
}

Json springJson(const elastic::Spring& s) {
    Json checks = Json::array();
    for (const auto& c : s.checks) checks.push_back({{"code", c.code}, {"ok", c.ok}, {"value", c.value}, {"limit", c.limit}});
    return {{"kind", elastic::kindName(s.kind)},
            {"c", s.c},
            {"c1", s.c1},
            {"G", s.G},
            {"index", s.index},
            {"k", s.k},
            {"free", s.free},
            {"limitDeformation", s.limitDeformation},
            {"limitValue", s.limitValue},
            {"F3", s.F3},
            {"tau3", s.tau3},
            {"allowed", s.allowed},
            {"pitch", s.pitch},
            {"developed", s.developed},
            {"mass", s.mass},
            {"checks", checks}};
}

Json stateJson(const elastic::State& s) {
    return {{"deformation", s.deformation}, {"value", s.value}, {"force", s.force}, {"stiffness", s.stiffness},
            {"stress", s.stress},           {"free", s.free},   {"beyond", s.beyond}};
}

Json variantJson(const elastic::Variant& v) {
    return {{"package", v.package},
            {"row", v.row},
            {"params", paramsJson(v.params)},
            {"spring", springJson(v.spring)},
            {"points", {{"p1", stateJson(v.points.p1)}, {"p2", stateJson(v.points.p2)}, {"p3", stateJson(v.points.p3)}}},
            {"ok", v.ok}};
}

Result<elastic::Variant> variantOf(const Json& j) {
    if (!j.is_object()) return badArgument("variant");
    elastic::Variant v;
    if (j.contains("package") && !j["package"].is_string()) return badArgument("package");
    if (j.contains("row") && !j["row"].is_string()) return badArgument("row");
    v.package = j.value("package", std::string());
    v.row = j.value("row", std::string());
    if (!j.contains("params")) return badArgument("params");
    auto p = paramsOf(j["params"]);
    if (!p) return p.error();
    v.params = *p;
    return v;
}

Result<elastic::Requirement> requirementOf(const Json& j) {
    if (!j.is_object()) return badArgument("requirement");
    elastic::Requirement r;
    const auto kind = elastic::kindOf(j.value("kind", std::string("compression")));
    if (!kind) return badArgument("kind");
    r.kind = *kind;
    const std::vector<std::pair<const char*, double*>> numbers = {
        {"F1", &r.F1},           {"F2", &r.F2},           {"stroke", &r.stroke}, {"L1", &r.L1},
        {"L2", &r.L2},           {"maxOuter", &r.maxOuter}, {"minInner", &r.minInner}, {"maxFree", &r.maxFree},
        {"cycles", &r.cycles},   {"vmax", &r.vmax},       {"length", &r.length}};
    for (const auto& [name, to] : numbers) {
        if (!j.contains(name)) continue;
        if (!j[name].is_number()) return badArgument(name);
        *to = j[name].get<double>();
    }
    if (j.contains("ends")) {
        if (!j["ends"].is_string()) return badArgument("ends");
        const std::string e = j["ends"].get<std::string>();
        r.ends = e == "oneFixed" ? elastic::Ends::OneFixed
                 : e == "pivoted" ? elastic::Ends::Pivoted
                 : e == "guided" ? elastic::Ends::Guided
                                 : elastic::Ends::Fixed;
    }
    if (j.contains("material")) {
        const Json& m = j["material"];
        if (!m.is_object()) return badArgument("material");
        r.material.name = m.value("name", std::string());
        r.material.E = m.value("youngModulus", m.value("E", 0.0));
        r.material.nu = m.value("poisson", m.value("nu", 0.3));
        r.material.G = m.value("shearModulus", m.value("G", 0.0));
        r.material.Rm = m.value("Rm", 0.0);
        if (m.contains("density") && m["density"].is_number()) r.material.density = m["density"].get<double>() * 1e-9;
    }
    return r;
}

}
