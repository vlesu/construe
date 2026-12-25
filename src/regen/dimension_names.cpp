// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/regen.h"

#include <algorithm>
#include <set>

namespace construe::regen {

namespace {

expr::Dim dimensionDim(const std::string& type) {
    return sketch::isAngleDimension(type) ? expr::ANGLE : sketch::isNumberDimension(type) ? expr::DIMLESS : expr::LENGTH;
}

bool driving(const sketch::Constraint& c) { return c.driving.value_or(true); }

expr::Quantity nameValue(double internal, const std::string& type, const expr::DocumentUnits& u) {
    if (sketch::isAngleDimension(type)) return {internal / expr::angleFactor(u.angle), expr::DIMLESS};
    if (sketch::isNumberDimension(type)) return {internal, expr::DIMLESS};
    return {internal / expr::lengthFactor(u.length), expr::DIMLESS};
}

const char* const PENDING = "REGEN_DIMENSION_PENDING";
const char* const OWN_REFERENCE = "REGEN_DIMENSION_OWN_REFERENCE";

}

DimensionEvaluation evaluateDimensions(const sketch::SketchData& s, const expr::VariableTable& vars, const expr::DocumentUnits& units,
                                       const std::string& featurePath) {
    DimensionEvaluation out;
    std::map<std::string, size_t> ownDriving;
    std::set<std::string> ownReference;
    for (size_t ci = 0; ci < s.constraints.size(); ++ci) {
        const auto& c = s.constraints[ci];
        if (!c.name || !sketch::isDimensionType(c.type)) continue;
        if (c.value && driving(c)) ownDriving.emplace(*c.name, ci);
        else ownReference.insert(*c.name);
    }
    std::map<std::string, Result<expr::Quantity>> resolved;
    const expr::Env base = vars.env();
    const expr::Env env(
        [&](const std::string& n) -> expr::EnvValue {
            if (auto it = resolved.find(n); it != resolved.end()) {
                if (it->second.ok()) return Result<expr::Quantity>(nameValue(it->second->value, s.constraints[ownDriving.at(n)].type, units));
                return Result<expr::Quantity>(Error("REGEN_DIMENSION_ERROR").with("name", n));
            }
            if (ownDriving.count(n)) return Result<expr::Quantity>(Error(PENDING).with("name", n));
            if (ownReference.count(n)) return Result<expr::Quantity>(Error(OWN_REFERENCE).with("name", n));
            return base ? base(n) : std::nullopt;
        },
        base.functions);
    std::vector<size_t> todo;
    for (size_t ci = 0; ci < s.constraints.size(); ++ci) {
        const auto& c = s.constraints[ci];
        if (c.value && driving(c) && sketch::isDimensionType(c.type)) todo.push_back(ci);
    }
    std::map<size_t, Result<expr::Quantity>> results;
    for (bool progress = true; progress && !todo.empty();) {
        progress = false;
        for (auto it = todo.begin(); it != todo.end();) {
            const auto& c = s.constraints[*it];
            auto q = expr::evaluateField(*c.value, dimensionDim(c.type), env, units);
            if (!q && q.error().code == "EXPR_DEPENDS_ON_ERROR") {
                const std::string* n = q.error().stringParam("name");
                if (n && ownDriving.count(*n) && !resolved.count(*n)) {
                    ++it;
                    continue;
                }
                if (n && ownReference.count(*n)) q = Error("EXPR_CYCLE").with("names", std::vector<std::string>{*n});
            }
            results.emplace(*it, q);
            if (c.name && ownDriving.count(*c.name) && ownDriving.at(*c.name) == *it) resolved.emplace(*c.name, q);
            it = todo.erase(it);
            progress = true;
        }
    }
    if (!todo.empty()) {
        std::vector<std::string> names;
        for (size_t ci : todo)
            if (const auto& c = s.constraints[ci]; c.name && std::find(names.begin(), names.end(), *c.name) == names.end())
                names.push_back(*c.name);
        for (size_t ci : todo) {
            results.emplace(ci, Error("EXPR_CYCLE").with("names", names));
            if (const auto& c = s.constraints[ci]; c.name && ownDriving.count(*c.name) && ownDriving.at(*c.name) == ci)
                resolved.emplace(*c.name, Error("EXPR_CYCLE").with("names", names));
        }
    }
    for (const auto& [ci, q] : results) {
        const auto& c = s.constraints[ci];
        if (q) {
            out.values.emplace(c.id, Result<double>(q->value));
        } else {
            Error e = q.error();
            e.at(featurePath + "/constraints/" + std::to_string(ci) + "/value");
            out.values.emplace(c.id, Result<double>(e));
        }
        if (c.name && ownDriving.count(*c.name) && ownDriving.at(*c.name) == ci) {
            expr::VariableEntry e;
            e.id = c.id;
            e.name = *c.name;
            e.value = q ? Result<expr::Quantity>(nameValue(q->value, c.type, units))
                        : Result<expr::Quantity>(Error(q.error().code).with("name", *c.name));
            out.named.push_back(std::move(e));
        }
    }
    return out;
}

sketch::Values dimensionValues(const sketch::SketchData& s, const expr::VariableTable& vars, const expr::DocumentUnits& units,
                               const std::string& featurePath) {
    return evaluateDimensions(s, vars, units, featurePath).values;
}

std::vector<expr::VariableEntry> dimensionNames(const doc::Feature& f, const expr::VariableTable& vars, const expr::DocumentUnits& units,
                                                const sketch::SketchResult* solved) {
    std::vector<expr::VariableEntry> out;
    const sketch::SketchData* s = f.sketchData();
    if (!s) return out;
    const bool any = std::any_of(s->constraints.begin(), s->constraints.end(),
                                 [](const sketch::Constraint& c) { return c.name && sketch::isDimensionType(c.type); });
    if (!any) return out;
    std::map<std::string, expr::VariableEntry> drivingNames;
    if (!f.suppressed())
        for (auto& e : evaluateDimensions(*s, vars, units, "").named) drivingNames.emplace(e.id, std::move(e));
    for (const auto& c : s->constraints) {
        if (!c.name || !sketch::isDimensionType(c.type)) continue;
        expr::VariableEntry e;
        e.id = c.id;
        e.name = *c.name;
        if (f.suppressed()) {
            e.value = Error("REGEN_SUPPRESSED").with("name", *c.name);
        } else if (c.value && driving(c)) {
            auto it = drivingNames.find(c.id);
            if (it != drivingNames.end()) e.value = it->second.value;
            else e.value = Error("EXPR_NAME_CONFLICT").with("name", *c.name);
        } else if (solved) {
            auto it = solved->reference.find(c.id);
            if (it != solved->reference.end()) e.value = nameValue(it->second, c.type, units);
            else e.value = Error("REGEN_NOT_SOLVED").with("name", *c.name);
        } else {
            e.value = Error("REGEN_NOT_SOLVED").with("name", *c.name);
        }
        out.push_back(std::move(e));
    }
    return out;
}

std::vector<Error> appendDimensionNames(expr::VariableTable& table, const std::vector<expr::VariableEntry>& names) {
    std::vector<Error> warnings;
    for (const auto& n : names) {
        expr::VariableEntry e = n;
        bool conflict = false;
        for (auto& x : table.entries)
            if (x.name == n.name) {
                x.value = Error("EXPR_NAME_CONFLICT").with("name", n.name);
                x.function.reset();
                x.textList = false;
                if (x.type == expr::VarType::String) x.type = expr::VarType::Float;
                conflict = true;
            }
        if (conflict) {
            e.value = Error("EXPR_NAME_CONFLICT").with("name", n.name);
            warnings.push_back(Error("EXPR_NAME_CONFLICT").with("name", n.name).with("id", n.id));
        }
        table.entries.push_back(std::move(e));
    }
    return warnings;
}

expr::VariableTable variablesBefore(const doc::Document& d, const std::string& featureId, const expr::VariableTable& docVars,
                                    const PartResult* last) {
    expr::VariableTable t = docVars;
    const expr::DocumentUnits units = documentUnits(d);
    const doc::Element& el = d.active();
    for (const auto& fp : el.features()) {
        if (fp->id() == featureId) break;
        if (fp->type() != doc::FeatureType::Sketch) continue;
        const sketch::SketchResult* solved = nullptr;
        if (last)
            if (auto a = last->after.find(fp->id()); a != last->after.end() && a->second)
                if (auto it = a->second->sketches.find(fp->id()); it != a->second->sketches.end()) solved = &it->second.result;
        appendDimensionNames(t, dimensionNames(*fp, t, units, solved));
    }
    return t;
}

}
