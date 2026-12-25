// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_variables/variable_edit.h"

#include "api/errors.h"
#include "base_json/json.h"
#include "base_util/charconv.h"
#include "base_util/number_format.h"
#include "doc/model.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "regen/part_queries.h"

#include <algorithm>
#include <cctype>
#include <functional>
#include <map>
#include <optional>
#include <regex>
#include <set>
#include <string>
#include <vector>

namespace construe::api_variables {

using namespace construe::api;

Status checkVariableName(const doc::Document& d, const std::string& name, const std::string& id) {
    static const std::regex re("[A-Za-z_][A-Za-z0-9_]*");
    if (!std::regex_match(name, re)) return Error("API_INVALID_NAME").with("name", name);
    if (expr::isReservedName(name)) return Error("EXPR_RESERVED_NAME").with("name", name);
    for (const auto& v : d.variables())
        if (v.name == name && v.id != id) return Error("DOC_DUPLICATE_NAME").with("name", name);
    return okStatus();
}

std::set<std::string> localQualifiers(const doc::Document& d) {
    const auto q = regen::instanceQualifiers(d);
    std::set<std::string> out;
    for (const auto& el : d.elements())
        for (const auto& in : el.instances())
            if (in.refFile().empty())
                if (auto it = q.find(in.id()); it != q.end()) out.insert(it->second);
    return out;
}

namespace {

std::function<std::optional<std::string>(const std::string&)> variableRename(const std::string& from, const std::string& to,
                                                                             const std::set<std::string>& quals) {
    return [&from, &to, &quals](const std::string& n) -> std::optional<std::string> {
        if (n == from) return to;
        const size_t dot = n.find('.');
        if (dot == std::string::npos || n.find('.', dot + 1) != std::string::npos) return std::nullopt;
        if (n.compare(dot + 1, std::string::npos, from) != 0 || !quals.count(n.substr(0, dot))) return std::nullopt;
        return n.substr(0, dot + 1) + to;
    };
}

struct ShadowedFormula {
    size_t element, feature;
    Json def;
};
std::vector<ShadowedFormula> shadowedFormulas(const doc::Document& d, const std::string& name) {
    std::vector<ShadowedFormula> out;
    for (size_t e = 0; e < d.elements().size(); ++e)
        for (size_t k = 0; k < d.elements()[e].features().size(); ++k) {
            const auto& f = *d.elements()[e].features()[k];
            if (f.type() != doc::FeatureType::ParamCurve && f.type() != doc::FeatureType::ParamSurface) continue;
            const Json& def = f.refGeom()->def();
            for (const char* key : {"param", "paramU", "paramV"})
                if (def.contains(key) && def[key] == name) {
                    out.push_back({e, k, def});
                    break;
                }
        }
    return out;
}
void restoreFormulas(doc::Document& d, const std::vector<ShadowedFormula>& kept) {
    for (const auto& k : kept) {
        auto copy = std::make_shared<doc::Feature>(*d.elements()[k.element].features()[k.feature]);
        auto* g = std::get_if<doc::RefGeomData>(&copy->data());
        for (const char* key : {"x", "y", "z"})
            if (k.def.contains(key)) g->def()[key] = k.def[key];
        d.elements()[k.element].features()[k.feature] = copy;
    }
}

}

void renameVariableReferences(doc::Document& d, const std::string& id, const std::string& name) {
    doc::Variable* v = nullptr;
    for (auto& x : d.variables())
        if (x.id == id) v = &x;
    if (!v) return;
    const std::string from = v->name;
    v->name = name;
    const auto quals = localQualifiers(d);
    const auto fn = variableRename(from, name, quals);
    std::map<std::string, std::string> kept;
    for (const auto& x : d.variables())
        if (std::find(x.params.begin(), x.params.end(), from) != x.params.end()) kept[x.id] = x.expr;
    const auto formulas = shadowedFormulas(d, from);
    doc::visitExpressions(d, [&](std::string& t, doc::ExprDim) { t = expr::renameReferences(t, fn); });
    for (auto& x : d.variables())
        if (auto it = kept.find(x.id); it != kept.end()) x.expr = it->second;
    restoreFormulas(d, formulas);
    for (auto& el : d.elements())
        if (el.designation()) el.designation() = expr::renameTemplateReference(*el.designation(), from, name);
}

int variableReferenceCount(const doc::Document& d, const std::string& id) {
    const doc::Variable* var = d.variable(id);
    if (!var) return 0;
    const std::string name = var->name, probe = name + "_";
    const std::string* own = &var->expr;
    std::set<const std::string*> shadowed;
    for (const auto& x : d.variables())
        if (std::find(x.params.begin(), x.params.end(), name) != x.params.end()) shadowed.insert(&x.expr);

    const auto quals = localQualifiers(d);
    const auto fn = variableRename(name, probe, quals);
    int n = 0;
    doc::visitExpressions(d, [&](const std::string& t, doc::ExprDim) {
        if (&t != own && !shadowed.count(&t) && expr::renameReferences(t, fn) != t) ++n;
    });
    for (const auto& sf : shadowedFormulas(d, name))
        for (const char* key : {"x", "y", "z"})
            if (sf.def.contains(key) && sf.def[key].is_string() &&
                expr::renameReferences(sf.def[key].get<std::string>(), fn) != sf.def[key].get<std::string>())
                --n;
    for (const auto& el : d.elements())
        if (el.designation() && expr::renameTemplateReference(*el.designation(), name, probe) != *el.designation()) ++n;
    for (const auto& el : d.elements())
        for (const auto& in : el.instances())
            if (in.refFile().empty())
                n += int(std::count_if(in.overrides().begin(), in.overrides().end(), [&](const doc::Instance::Override& o) { return o.variable == id; }));
    return n;
}

void convertUnitless(std::string& text, doc::ExprDim dim, const std::string& fromLength, const std::string& fromAngle,
                     const std::string& toLength, const std::string& toAngle) {
    double from = 1, to = 1;
    if (dim == doc::ExprDim::Length) {
        const auto a = expr::parseLengthUnit(fromLength), b = expr::parseLengthUnit(toLength);
        if (!a || !b) return;
        from = expr::lengthFactor(*a), to = expr::lengthFactor(*b);
    } else if (dim == doc::ExprDim::Angle) {
        const auto a = expr::parseAngleUnit(fromAngle), b = expr::parseAngleUnit(toAngle);
        if (!a || !b) return;
        from = expr::angleFactor(*a), to = expr::angleFactor(*b);
    } else {
        return;
    }
    static const std::regex bare(R"(^\s*[+-]?(\d+\.?\d*|\.\d+)([eE][+-]?\d+)?\s*$)");
    if (from == to || !std::regex_match(text, bare)) return;
    size_t a = 0, b = text.size();
    while (a < b && std::isspace(static_cast<unsigned char>(text[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(text[b - 1]))) --b;
    if (a < b && text[a] == '+') ++a;
    double v = 0;
    parseDouble(text.data() + a, text.data() + b, v);
    text = canonicalNumber(v * from / to);
}

Status checkVariableType(const std::string& type, const std::vector<std::string>& values) {
    if (!expr::parseVarType(type)) return badArg("type");
    if (type != "list") return values.empty() ? okStatus() : Status(badArg("values"));
    if (values.empty()) return badArg("values");
    std::set<std::string> seen;
    for (const auto& v : values)
        if (v.empty() || !seen.insert(v).second) return badArg("values");
    return okStatus();
}

bool setVariantCell(doc::Document& d, const std::string& variableId, const std::string& text) {
    for (auto& t : d.variantTables()) {
        auto c = std::find(t.columns.begin(), t.columns.end(), variableId);
        if (c == t.columns.end()) continue;
        for (auto& r : t.variants)
            if (r.name == t.active) r.values[size_t(c - t.columns.begin())] = text;
        return true;
    }
    return false;
}

void removeVariantColumn(doc::Document& d, const std::string& variableId) {
    for (auto& t : d.variantTables()) {
        auto c = std::find(t.columns.begin(), t.columns.end(), variableId);
        if (c == t.columns.end()) continue;
        const size_t k = size_t(c - t.columns.begin());
        t.columns.erase(c);
        for (auto& r : t.variants) r.values.erase(r.values.begin() + std::ptrdiff_t(k));
    }
    std::erase_if(d.variantTables(), [](const doc::VariantTable& t) { return t.columns.empty(); });
}

}
