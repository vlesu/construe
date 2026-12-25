// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/elastic_part.h"

#include "base_ids/hash.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "expr/expression.h"
#include "regen/part_queries.h"

#include <algorithm>
#include <cstdio>
#include <set>

namespace construe::regen {

namespace {

const std::set<std::string> COUNTS = {"n", "n1", "n3", "series", "parallel", "efficiency"};
const std::set<std::string> OWN_UNITS = {"F0", "allowStress", "vmax", "c1"};

Message error(Error e) { return Message{true, std::move(e)}; }
Message warning(Error e) { return Message{false, std::move(e)}; }

std::optional<double> toElasticUnits(const expr::Quantity& q) {
    const expr::Dim dim = q.dim;
    if (dim.dimensionless() || dim == expr::LENGTH || dim == expr::ANGLE) return q.value;
    if (dim == expr::FORCE) return q.value / 1000;
    if (dim == expr::PRESSURE) return q.value / 1000;
    if (dim == expr::Dim{1, 0, 0, -1}) return q.value / 1000;
    if (dim == expr::Dim{0, 0, 1, -2}) return q.value / 1000;
    return std::nullopt;
}

elastic::Material materialOf(const doc::Element& el, elastic::Kind kind) {
    elastic::Material m;
    if (!el.material()) return m;
    const Json& j = *el.material();
    m.name = j.value("name", std::string());
    m.E = j.value("youngModulus", 0.0);
    m.nu = j.value("poisson", 0.3);
    m.G = j.value("shearModulus", 0.0);
    m.density = j.value("density", 7850.0) * 1e-9;
    const bool wire = kind == elastic::Kind::Compression || kind == elastic::Kind::Extension || kind == elastic::Kind::Torsion;
    if (!wire) m.Rm = j.value("tensileStrength", 0.0);
    return m;
}

std::set<std::string> drivingNames(const doc::Document& d, const doc::Element& el) {
    std::set<std::string> names;
    auto refs = [&](const std::string& text) {
        if (auto ast = expr::parse(text)) {
            for (const auto& n : expr::references(*ast)) names.insert(n);
        }
    };
    for (const auto& f : el.features()) {
        for (const auto& e : doc::expressionFields(*f)) refs(e.text);
    }
    for (bool grew = true; grew;) {
        grew = false;
        for (const auto& v : d.variables()) {
            if (!names.count(v.name)) continue;
            const size_t before = names.size();
            refs(v.expr);
            grew = grew || names.size() > before;
        }
    }
    return names;
}

Error regenError(const Error& e) {
    std::string code = e.code;
    if (code.rfind("ELASTIC_", 0) == 0) code = "REGEN_ELASTIC_" + code.substr(8);
    if (code == "REGEN_ELASTIC_BAD_PARAM") code = "REGEN_ELASTIC_PARAM";
    Error out(code);
    out.params = e.params;
    return out;
}

}

elastic::Wire wireOf(const std::string& name) {
    if (name == "gost9389-2") return elastic::Wire::Gost9389Class2;
    if (name == "gost1071") return elastic::Wire::Gost1071;
    if (name == "gost14963") return elastic::Wire::Gost14963;
    return elastic::Wire::Gost9389Class1;
}

elastic::Ends endsOf(const std::string& name) {
    if (name == "oneFixed") return elastic::Ends::OneFixed;
    if (name == "pivoted") return elastic::Ends::Pivoted;
    if (name == "guided") return elastic::Ends::Guided;
    return elastic::Ends::Fixed;
}

std::string feaKey(const doc::Document& d, const doc::Element& el) {
    if (!el.elastic() || !el.elastic()->is_object() || !el.elastic()->contains("fea") || !(*el.elastic())["fea"].is_object()) return {};
    const Json& fea = (*el.elastic())["fea"];
    uint64_t h = hash64(std::string_view("construe-fea-key"));
    for (const auto& f : el.features()) h = hashCombine(h, doc::serializeFeature(*f));
    for (const auto& v : d.variables()) h = hashCombine(hashCombine(h, v.name), v.expr);
    const elastic::Material m = materialOf(el, elastic::Kind::Fea);
    h = hashCombine(hashCombine(hashCombine(h, m.E), m.nu), elastic::shearModulus(m));
    std::vector<std::string> fixed;
    for (const auto& f : fea.value("fixed", Json::array()))
        if (f.is_string()) fixed.push_back(f.get<std::string>());
    std::sort(fixed.begin(), fixed.end());
    h = hashCombine(h, uint64_t(fixed.size()));
    for (const auto& f : fixed) h = hashCombine(h, f);
    h = hashCombine(h, fea.value("loaded", std::string()));
    for (const auto& x : fea.value("direction", Json::array())) h = hashCombine(h, x.is_number() ? x.get<double>() : 0.0);
    char buf[17];
    std::snprintf(buf, sizeof buf, "%016llx", static_cast<unsigned long long>(h));
    return buf;
}

std::optional<ElasticEntry> elasticOf(const doc::Document& d, const doc::Element& el, const expr::VariableTable& vars) {
    if (!el.elastic() || !el.elastic()->is_object()) return std::nullopt;
    const Json& j = *el.elastic();
    ElasticEntry out;
    elastic::Params& p = out.params;
    p.kind = elastic::kindOf(j.value("kind", std::string())).value_or(elastic::Kind::Compression);
    p.springClass = j.value("springClass", 1);
    p.grade = j.value("grade", 1);
    p.wire = wireOf(j.value("wire", std::string()));
    p.ends = endsOf(j.value("ends", std::string()));
    p.leftHand = j.value("leftHand", false);
    p.stretch = j.value("stretch", false);
    out.material = materialOf(el, p.kind);
    const expr::DocumentUnits units = documentUnits(d);
    const expr::Env env = vars.env();
    bool ok = true;
    auto field = [&](const std::string& name, double& to) {
        if (!j.contains("params") || !j["params"].contains(name)) return;
        const std::string text = j["params"][name].get<std::string>();
        std::optional<expr::Dim> expected;
        if (COUNTS.count(name)) expected = expr::DIMLESS;
        else if (name == "limit") expected = elastic::angular(p.kind) ? expr::ANGLE : expr::LENGTH;
        else if (!OWN_UNITS.count(name)) expected = expr::LENGTH;
        auto q = expr::evaluateField(text, expected, env, units);
        std::optional<double> v = q ? toElasticUnits(*q) : std::nullopt;
        if (!v) {
            out.messages.push_back(error(Error("REGEN_ELASTIC_EXPR").with("name", name).with("code", q ? std::string("EXPR_DIMENSION") : q.error().code)));
            ok = false;
            return;
        }
        to = *v;
    };
    double series = 1, parallel = 1;
    field("d", p.d), field("D", p.D), field("n", p.n), field("n1", p.n1), field("n3", p.n3), field("L0", p.L0);
    field("c1", p.c1), field("d1", p.d1);
    field("F0", p.F0), field("hook", p.hook), field("leg1", p.leg1), field("leg2", p.leg2), field("gap", p.gap);
    field("vmax", p.vmax), field("De", p.De), field("Di", p.Di), field("t", p.t), field("h0", p.h0);
    field("series", series), field("parallel", parallel), field("flat", p.flat), field("edgeRadius", p.edgeRadius);
    field("width", p.width), field("thickness", p.thickness), field("length", p.length), field("efficiency", p.efficiency);
    field("allowStress", p.allowStress), field("limit", p.limit);
    p.series = int(std::lround(series));
    p.parallel = int(std::lround(parallel));
    if (j.contains("table")) {
        for (const auto& t : j["table"]) p.table.push_back({t.value("deformation", 0.0), t.value("force", 0.0)});
    }
    if (j.contains("fea")) {
        p.stiffness = j["fea"].value("stiffness", 0.0);
        p.stressPerForce = j["fea"].value("stressPerForce", 0.0);
        if (j["fea"].contains("key") && j["fea"]["key"].get<std::string>() != feaKey(d, el))
            out.messages.push_back(warning(Error("REGEN_ELASTIC_FEA_STALE").with("key", j["fea"]["key"].get<std::string>())));
    }
    if (!ok) return out;
    auto spring = elastic::calculate(p, out.material);
    if (!spring) {
        out.messages.push_back(error(regenError(spring.error())));
        return out;
    }
    out.spring = *spring;
    if (j.contains("points")) {
        for (const auto& t : j["points"]) {
            auto q = expr::evaluateField(t.get<std::string>(), std::nullopt, env, units);
            if (auto v = q ? toElasticUnits(*q) : std::nullopt) out.points.push_back(*v);
            else out.messages.push_back(error(Error("REGEN_ELASTIC_EXPR").with("name", std::string("points")).with("code", q ? std::string("EXPR_DIMENSION") : q.error().code)));
        }
    }
    if (!out.points.empty()) {
        const double v1 = out.points[0], v2 = out.points.size() > 1 ? out.points[1] : out.points[0];
        if (auto w = elastic::working(p, out.material, *out.spring, v1, v2)) out.working = *w;
    }
    out.state = j.value("state", std::string());
    if (!out.state.empty()) {
        const expr::VariableEntry* e = vars.find(out.state);
        if (!e || !e->value) {
            out.messages.push_back(warning(Error("REGEN_ELASTIC_NO_STATE").with("name", out.state)));
        } else {
            out.value = toElasticUnits(*e->value);
            if (!drivingNames(d, el).count(out.state))
                out.messages.push_back(warning(Error("REGEN_ELASTIC_STATE_UNUSED").with("name", out.state)));
        }
    }
    const double value = out.value.value_or(elastic::valueOf(p, *out.spring, 0));
    auto st = elastic::stateAt(p, out.material, elastic::deformationOf(p, *out.spring, value));
    if (st) {
        out.current = *st;
        if (st->beyond)
            out.messages.push_back(warning(Error("REGEN_ELASTIC_BEYOND").with("value", value).with("limit", out.spring->limitValue)));
    }
    return out;
}

}
