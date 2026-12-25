// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/regen.h"
#include "regen/constants.h"

#include "base_ids/hash.h"
#include "base_util/number_format.h"

#include <algorithm>
#include <cctype>
#include <set>

namespace construe::regen {

namespace {

bool identifierName(const std::string& n) {
    if (n.empty() || !(std::isalpha(static_cast<unsigned char>(n[0])) || n[0] == '_')) return false;
    for (unsigned char c : n)
        if (c >= 0x80 || !(std::isalnum(c) || c == '_')) return false;
    return !expr::isReservedName(n);
}

const std::string* chosenRow(const doc::Instance& in, const std::string& table) {
    for (const auto& r : in.variantRows())
        if (r.table == table) return &r.row;
    return nullptr;
}

const std::string* overrideOf(const doc::Instance& in, const std::string& variable) {
    for (const auto& o : in.overrides())
        if (o.variable == variable) return &o.expr;
    return nullptr;
}

expr::VarType varType(const doc::Variable& v) { return expr::parseVarType(v.type).value_or(expr::VarType::Float); }

struct CopySource {
    enum Kind { Document, Formula, Row } kind = Document;
    std::string name;
    std::string row;
};
using CopySources = std::map<std::string, CopySource>;

struct RowRequest {
    std::string key;
    std::string name;
    std::string used;
};

struct VariablesWalk {
    const LinkMap* links;
    std::vector<expr::VariableInput>& in;
    const std::map<std::string, std::string>* resolved = nullptr;
    std::vector<RowRequest>* requests = nullptr;

    const std::string* rowOf(const doc::Instance& inst, const doc::VariantTable& table, const std::string& path, const std::string& P) {
        for (const auto& r : inst.variantRows()) {
            if (r.table != table.id) continue;
            if (r.variable.empty()) return &r.row;
            const std::string key = path + "|" + table.id;
            const std::string* row = &r.row;
            if (resolved)
                if (auto it = resolved->find(key); it != resolved->end() && table.row(it->second)) row = &it->second;
            if (requests) requests->push_back({key, P + r.variable, *row});
            return row;
        }
        return nullptr;
    }
    std::map<std::string, std::map<std::string, std::string>> quals;
    std::map<std::string, expr::VariableTable> ownTables;

    const expr::VariableTable& ownOf(const doc::Document& T, const std::string& file) {
        auto it = ownTables.find(file);
        if (it != ownTables.end()) return it->second;
        std::vector<expr::VariableInput> vs;
        for (const auto& v : T.variables()) {
            vs.push_back({v.id, v.name, T.effectiveExpr(v), varType(v), v.values});
            vs.back().textValues = v.textValues;
            vs.back().params = v.params;
        }
        return ownTables.emplace(file, expr::evaluateVariables(vs, documentUnits(T))).first->second;
    }

    const std::map<std::string, std::string>& qualsOf(const doc::Document& D, const std::string& file) {
        auto it = quals.find(file);
        if (it == quals.end()) it = quals.emplace(file, instanceQualifiers(D)).first;
        return it->second;
    }

    void instance(const doc::Document& D, const std::string& file, const doc::Instance& inst, const std::string& P,
                  const std::string& idPrefix, std::optional<expr::AngleUnit> angle, std::optional<expr::LengthUnit> length,
                  const CopySources* parent, std::vector<std::string> chain) {
        std::string tfile;
        const doc::Document* T = instanceTarget(D, inst, links, file, &tfile);
        if (!T || instanceVariablesError(inst, *T)) return;
        const bool same = T == &D || tfile == file;
        const std::string Q = P + qualsOf(D, file).at(inst.id()) + ".";
        const expr::DocumentUnits tUnits = documentUnits(*T);
        const std::optional<expr::AngleUnit> tAngle = same ? angle : std::optional<expr::AngleUnit>(tUnits.angle);
        const std::optional<expr::LengthUnit> tLength = same ? length : std::optional<expr::LengthUnit>(tUnits.length);
        CopySources own;
        for (const auto& v : T->variables()) {
            expr::VariableInput x{idPrefix + inst.id() + "/" + v.id, Q + v.name, {}, varType(v), v.values};
            x.textValues = v.textValues;
            x.params = v.params;
            const doc::VariantTable* t = T->tableOfVariable(v.id);
            const std::string* row = t ? rowOf(inst, *t, idPrefix + inst.id(), P) : nullptr;
            CopySource src;
            if (const std::string* o = overrideOf(inst, v.id)) {
                x.expression = *o;
                x.scope = P;
                x.angle = angle;
                x.length = length;
                if (!same)
                    if (const expr::VariableEntry* e = ownOf(*T, tfile).find(v.name); e && e->value.ok())
                        x.convert = expr::VariableInput::Convert{tUnits, e->value->dim};
                src = {CopySource::Formula, Q + v.name, {}};
            } else if (row) {
                x.expression = T->effectiveExpr(v, *row);
                x.scope = Q;
                x.angle = tAngle;
                x.length = tLength;
                src = {CopySource::Row, {}, *row};
            } else if (const CopySource* up = same && parent ? &parent->at(v.id) : nullptr; up && up->kind == CopySource::Formula) {
                x.expression = up->name;
                src = *up;
            } else if (up && up->kind == CopySource::Row) {
                x.expression = T->effectiveExpr(v, up->row);
                x.scope = Q;
                x.angle = tAngle;
                x.length = tLength;
                src = *up;
            } else {
                x.expression = T->effectiveExpr(v);
                x.scope = Q;
                x.angle = tAngle;
                x.length = tLength;
            }
            own[v.id] = src;
            in.push_back(std::move(x));
        }
        if (!same) {
            if (std::find(chain.begin(), chain.end(), tfile) != chain.end()) return;
            chain.push_back(tfile);
            for (const auto& el : T->elements())
                if (el.isAssembly())
                    for (const auto& y : el.instances()) instance(*T, tfile, y, Q, idPrefix + inst.id() + "/", tAngle, tLength, nullptr, chain);
            return;
        }
        const int ei = T->elementIndex(inst.refElement());
        if (ei < 0 || !T->elements()[size_t(ei)].isAssembly()) return;
        const std::string key = file + "#" + inst.refElement();
        if (std::find(chain.begin(), chain.end(), key) != chain.end()) return;
        chain.push_back(key);
        for (const auto& y : T->elements()[size_t(ei)].instances()) instance(D, file, y, Q, idPrefix + inst.id() + "/", angle, length, &own, chain);
    }
};

expr::VariableTable evaluateOnce(const doc::Document& d, const LinkMap* links, const std::string& selfPath,
                                 const std::map<std::string, std::string>& resolved, std::vector<RowRequest>& requests) {
    std::vector<expr::VariableInput> in;
    for (const auto& v : d.variables()) {
        in.push_back({v.id, v.name, d.effectiveExpr(v), varType(v), v.values});
        in.back().textValues = v.textValues;
        in.back().params = v.params;
    }
    VariablesWalk w{links, in, &resolved, &requests, {}, {}};
    for (const auto& el : d.elements()) {
        if (!el.isAssembly()) continue;
        for (const auto& inst : el.instances()) w.instance(d, selfPath, inst, "", "", std::nullopt, std::nullopt, nullptr, {selfPath, selfPath + "#" + el.id()});
    }
    return expr::evaluateVariables(in, documentUnits(d));
}

expr::VariableTable evaluateWithInstances(const doc::Document& d, const LinkMap* links, const std::string& selfPath) {
    std::map<std::string, std::string> resolved;
    for (int pass = 0;; ++pass) {
        std::vector<RowRequest> requests;
        expr::VariableTable t = evaluateOnce(d, links, selfPath, resolved, requests);
        if (requests.empty() || pass + 1 >= VARIANT_ROW_PASSES) return t;
        bool changed = false;
        for (const auto& r : requests) {
            const expr::VariableEntry* e = t.find(r.name);
            if (!e || e->text.empty()) continue;
            if (e->text != r.used && resolved[r.key] != e->text) changed = true;
            resolved[r.key] = e->text;
        }
        if (!changed) return t;
    }
}

}

std::map<std::string, std::string> instanceQualifiers(const doc::Document& d) {
    std::map<std::string, int> nameCount;
    std::set<std::string> ids;
    for (const auto& el : d.elements())
        for (const auto& in : el.instances()) {
            ++nameCount[in.name()];
            ids.insert(in.id());
        }
    std::map<std::string, std::string> out;
    for (const auto& el : d.elements())
        for (const auto& in : el.instances()) {
            const bool byName = identifierName(in.name()) && nameCount[in.name()] == 1 && (!ids.count(in.name()) || in.name() == in.id());
            out[in.id()] = byName ? in.name() : in.id();
        }
    return out;
}

const doc::Document* instanceTarget(const doc::Document& d, const doc::Instance& in, const LinkMap* links, const std::string& selfPath,
                                    std::string* file) {
    const doc::Document* T = &d;
    std::string abs = selfPath;
    if (!in.refFile().empty()) {
        abs = linkKey(links, selfPath, in.refFile());
        T = nullptr;
        if (links)
            if (auto it = links->find(abs); it != links->end() && it->second.doc) T = static_cast<const doc::Document*>(it->second.doc);
    }
    if (!T || T->elementIndex(in.refElement()) < 0) return nullptr;
    if (file) *file = abs;
    return T;
}

std::optional<Error> instanceVariablesError(const doc::Instance& in, const doc::Document& target) {
    for (const auto& r : in.variantRows()) {
        const doc::VariantTable* t = target.variantTable(r.table);
        if (!t || !t->row(r.row)) return Error("ASM_VARIANT_NOT_FOUND").with("table", r.table).with("row", r.row);
    }
    for (const auto& o : in.overrides())
        if (!target.variable(o.variable)) return Error("ASM_VARIABLE_NOT_FOUND").with("id", o.variable);
    return std::nullopt;
}

std::optional<Error> placeDiameterWarning(const doc::Instance& in, const doc::LibraryPart& copy) {
    const auto& pd = copy.placeDiameter;
    if (pd.variable.empty() || !copy.document) return std::nullopt;
    const doc::Document& T = *copy.document;
    const doc::VariantTable* t = T.variantTable(copy.sizesTable);
    const std::string* row = chosenRow(in, copy.sizesTable);
    const doc::VariantRow* r = t && row ? t->row(*row) : nullptr;
    if (!r) return std::nullopt;
    const expr::DocumentUnits units = documentUnits(T);
    auto mm = [&](const std::string& text) -> std::optional<double> {
        auto q = expr::evaluateField(text, expr::LENGTH, expr::Env{}, units);
        if (!q) return std::nullopt;
        return q->value;
    };
    auto cell = [&](const std::string& name) -> std::optional<double> {
        for (size_t k = 0; k < t->columns.size() && k < r->values.size(); ++k)
            if (const doc::Variable* v = T.variable(t->columns[k]); v && v->name == name) return mm(r->values[k]);
        return std::nullopt;
    };
    std::optional<double> d;
    for (const auto& o : in.overrides())
        if (const doc::Variable* v = T.variable(o.variable); v && v->name == pd.variable) d = mm(o.expr);
    const auto lo = cell(pd.min), hi = cell(pd.max);
    if (!d || !lo || !hi) return std::nullopt;
    const double tol = doc::LIBRARY_DIAMETER_TOL * std::max(1.0, *d);
    if (*d >= *lo - tol && *d <= *hi + tol) return std::nullopt;
    return Error("ASM_LIBRARY_DIAMETER").with("d", *d).with("min", *lo).with("max", *hi);
}

expr::VariableTable documentVariables(const doc::Document& d, const LinkMap* links, const std::string& selfPath) {
    return evaluateWithInstances(d, links, selfPath);
}

expr::VariableTable instanceVariableTable(const expr::VariableTable& docTable, const std::string& qualifier, const doc::Document& target,
                                          bool sameFile) {
    const std::string Q = qualifier + ".";
    expr::VariableTable t;
    for (const auto& v : target.variables()) {
        const expr::VariableEntry* e = docTable.find(Q + v.name);
        expr::VariableEntry x = e ? *e : expr::VariableEntry{};
        x.id = v.id;
        x.name = v.name;
        t.entries.push_back(std::move(x));
    }
    for (const auto& e : docTable.entries) {
        if (!expr::isQualifiedName(e.name)) continue;
        if (sameFile) {
            t.entries.push_back(e);
        } else if (e.name.rfind(Q, 0) == 0 && expr::isQualifiedName(e.name.substr(Q.size()))) {
            expr::VariableEntry x = e;
            x.name = e.name.substr(Q.size());
            t.entries.push_back(std::move(x));
        }
    }
    return t;
}

expr::VariableTable subassemblyVariableTable(const expr::VariableTable& docTable, const std::string& qualifier, const doc::Document& target,
                                             bool sameFile) {
    if (!sameFile) return instanceVariableTable(docTable, qualifier, target, false);
    const std::string Q = qualifier + ".";
    expr::VariableTable t = docTable;
    std::map<std::string, size_t> at;
    for (size_t i = 0; i < t.entries.size(); ++i) at.emplace(t.entries[i].name, i);
    for (const auto& e : docTable.entries) {
        if (e.name.size() <= Q.size() || e.name.compare(0, Q.size(), Q) != 0) continue;
        expr::VariableEntry x = e;
        x.name = e.name.substr(Q.size());
        if (auto it = at.find(x.name); it != at.end()) {
            x.id = t.entries[it->second].id;
            t.entries[it->second] = std::move(x);
        } else {
            at.emplace(x.name, t.entries.size());
            t.entries.push_back(std::move(x));
        }
    }
    return t;
}

uint64_t variableTableDigest(const expr::VariableTable& t) {
    std::string bytes;
    for (const auto& e : t.entries) {
        bytes += e.name;
        bytes += '=';
        bytes += expr::varTypeName(e.type);
        bytes += ':';
        if (e.isString()) bytes += "S:" + e.text;
        else if (e.isFunction()) bytes += "F:" + e.text;
        else if (!e.value.ok()) bytes += "E:" + e.value.error().code;
        else
            bytes += canonicalNumber(e.value->value) + expr::dimDigest(e.value->dim);
        bytes += '\x1F';
    }
    return hash64(bytes);
}

}
