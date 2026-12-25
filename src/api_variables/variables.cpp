// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_variables/variables.h"

#include "api_variables/variable_edit.h"
#include "api/sketch_groups.h"

#include "api/core.h"
#include "api/errors.h"
#include "api/model_lookup.h"
#include "api/theme_host.h"
#include "doc/document_io.h"
#include "doc/library_standard.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/table_text.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "library/catalog.h"
#include "regen/part_queries.h"

#include <algorithm>
#include <regex>
#include <set>
#include <utility>

namespace construe::api_variables {

namespace {

Status commitWith(ThemeHost& h, doc::Document nd, const std::string& labelKey, const std::string& subject = {},
                  bool changed = false) {
    CommitOptions o;
    o.subject = subject;
    o.changed = changed;
    return h.commit(std::move(nd), labelKey, o);
}

doc::Variable* findVariable(doc::Document& d, const std::string& id) {
    auto it = std::find_if(d.variables().begin(), d.variables().end(), [&](const doc::Variable& v) { return v.id == id; });
    return it == d.variables().end() ? nullptr : &*it;
}

doc::VariantTable* findTable(doc::Document& d, const std::string& id) {
    auto it = std::find_if(d.variantTables().begin(), d.variantTables().end(), [&](const doc::VariantTable& t) { return t.id == id; });
    return it == d.variantTables().end() ? nullptr : &*it;
}

Status checkTable(const doc::Document& d, const doc::VariantTable& t) {
    if (t.name.empty()) return badArg("name");
    if (t.columns.empty()) return badArg("columns");
    std::set<std::string> cols;
    for (const auto& c : t.columns) {
        if (!d.variable(c)) return notFound(c);
        if (!cols.insert(c).second) return Error("DOC_BAD_REF_KIND").with("id", c).with("expected", std::string("distinct"));
        for (const auto& o : d.variantTables())
            if (o.id != t.id && std::find(o.columns.begin(), o.columns.end(), c) != o.columns.end())
                return Error("DOC_BAD_REF_KIND").with("id", c).with("expected", std::string("distinct"));
    }
    if (t.variants.empty()) return badArg("variants");
    std::set<std::string> names;
    for (const auto& r : t.variants) {
        if (r.name.empty() || r.values.size() != t.columns.size()) return badArg("variants");
        if (!names.insert(r.name).second) return Error("DOC_DUPLICATE_NAME").with("name", r.name);
    }
    if (!t.row(t.active)) return badArg("active");
    return okStatus();
}

void applyDef(doc::VariantTable& t, const VariantTableDef& def) {
    if (def.name) t.name = *def.name;
    if (def.columns) t.columns = *def.columns;
    if (def.variants) t.variants = *def.variants;
    if (def.active) t.active = *def.active;
    else if (!t.row(t.active) && !t.variants.empty()) t.active = t.variants[0].name;
}

Status requireAssembly(const doc::Document& d) {
    if (!d.active().isAssembly()) return notAssembly(d.active().id());
    return okStatus();
}

expr::VariableTable fieldVariables(const ThemeHost& h, const doc::Document& d, const expr::DocumentUnits& units) {
    const auto ctx = h.editContext().sketch;
    const PartResultPtr last = h.result();
    auto vars = regen::variablesBefore(d, ctx ? *ctx : std::string(), regen::documentVariables(d, &h.links(), h.selfPath()),
                                       last.get());
    if (ctx)
        if (const auto f = d.active().find(*ctx); f && f->sketchData())
            regen::appendDimensionNames(vars, regen::evaluateDimensions(*f->sketchData(), vars, units, "").named);
    return vars;
}

}

Variables::Variables(Session& s) : s_(&s) {}

Variables of(Session& s) {
    return Variables(s);
}

const Variables of(const Session& s) {
    return Variables(const_cast<Session&>(s));
}

Status Variables::setUnits(const std::string& lengthUnit, const std::string& angleUnit) {
    ThemeHost h(*s_);
    if (auto s = h.checkNoDrag(); !s) return s;
    if (!expr::parseLengthUnit(lengthUnit)) return badArg("units.length");
    if (!expr::parseAngleUnit(angleUnit)) return badArg("units.angle");
    doc::Document nd = *h.document();
    const std::string fromLength = nd.lengthUnit(), fromAngle = nd.angleUnit();
    doc::visitExpressions(nd, [&](std::string& text, doc::ExprDim dim) {
        convertUnitless(text, dim, fromLength, fromAngle, lengthUnit, angleUnit);
    });
    nd.lengthUnit() = lengthUnit;
    nd.angleUnit() = angleUnit;
    return commitWith(h, std::move(nd), "undo.setUnits");
}

Result<std::string> Variables::addVariable(const std::string& name, const std::string& expression,
                                           const std::optional<std::string>& comment, const std::string& type,
                                           const std::vector<std::string>& values) {
    ThemeHost h(*s_);
    if (auto s = h.checkNoDrag(); !s) return s.error();
    if (auto s = checkVariableType(type, values); !s) return s.error();
    const auto cur = h.document();
    if (auto s = checkVariableName(*cur, name); !s) return s.error();
    doc::Document nd = *cur;
    doc::Variable v;
    v.id = doc::allocate(nd, doc::IdKind::Variable);
    v.name = name;
    v.expr = expression;
    v.comment = comment;
    v.type = type;
    v.values = values;
    if (type == "list" && std::find(values.begin(), values.end(), expression) == values.end()) v.expr = values[0];
    const std::string id = v.id;
    nd.variables().push_back(std::move(v));
    nd = api::rebuildVariableGroups(std::move(nd));
    if (auto s = commitWith(h, std::move(nd), "undo.addVariable", id); !s) return s.error();
    return id;
}

Status Variables::updateVariable(const std::string& id, const std::optional<std::string>& name,
                                 const std::optional<std::string>& expression,
                                 const std::optional<std::optional<std::string>>& comment) {
    ThemeHost h(*s_);
    if (auto s = h.checkNoDrag(); !s) return s;
    doc::Document nd = *h.document();
    doc::Variable* v = findVariable(nd, id);
    if (!v) return notFound(id);
    if (name && *name != v->name) {
        if (auto s = checkVariableName(nd, *name, id); !s) return s;
        renameVariableReferences(nd, id, *name);
        v = findVariable(nd, id);
    }
    if (expression && !setVariantCell(nd, id, *expression)) v->expr = *expression;
    if (comment) v->comment = *comment;
    nd = api::rebuildVariableGroups(std::move(nd));
    return commitWith(h, std::move(nd), "undo.updateVariable", id);
}

Status Variables::renameVariableEverywhere(const std::string& id, const std::string& name) {
    ThemeHost h(*s_);
    if (auto s = h.checkNoDrag(); !s) return s;
    const auto cur = h.document();
    const doc::Variable* v = cur->variable(id);
    if (!v) return notFound(id);
    if (name == v->name) return okStatus();
    if (auto s = checkVariableName(*cur, name, id); !s) return s;
    doc::Document nd = *cur;
    renameVariableReferences(nd, id, name);
    nd = api::rebuildVariableGroups(std::move(nd));
    return commitWith(h, std::move(nd), "undo.updateVariable", id);
}

namespace {

void removeInstanceOverrides(doc::Document& nd, const std::string& id) {
    for (auto& el : nd.elements())
        for (auto& in : el.instances())
            if (in.refFile().empty()) std::erase_if(in.overrides(), [&](const doc::Instance::Override& o) { return o.variable == id; });
}

}

Status Variables::deleteVariable(const std::string& id) {
    ThemeHost h(*s_);
    if (auto s = h.checkNoDrag(); !s) return s;
    doc::Document nd = *h.document();
    auto it = std::find_if(nd.variables().begin(), nd.variables().end(), [&](const doc::Variable& v) { return v.id == id; });
    if (it == nd.variables().end()) return notFound(id);
    nd.variables().erase(it);
    removeVariantColumn(nd, id);
    removeInstanceOverrides(nd, id);
    nd = api::rebuildVariableGroups(std::move(nd));
    return commitWith(h, std::move(nd), "undo.deleteVariable", id);
}

Status Variables::deleteVariables(const std::vector<std::string>& ids) {
    if (ids.size() == 1) return deleteVariable(ids.front());
    ThemeHost h(*s_);
    if (auto s = h.checkNoDrag(); !s) return s;
    if (ids.empty()) return badArg("ids");
    doc::Document nd = *h.document();
    for (const auto& id : ids)
        if (!nd.variable(id)) return notFound(id);
    for (const auto& id : ids) {
        auto it = std::find_if(nd.variables().begin(), nd.variables().end(), [&](const doc::Variable& v) { return v.id == id; });
        if (it == nd.variables().end()) continue;
        nd.variables().erase(it);
        removeVariantColumn(nd, id);
        removeInstanceOverrides(nd, id);
    }
    nd = api::rebuildVariableGroups(std::move(nd));
    return commitWith(h, std::move(nd), "undo.deleteVariables");
}

Status Variables::setVariableType(const std::string& id, const std::string& type, const std::vector<std::string>& values,
                                  bool textValues) {
    ThemeHost h(*s_);
    if (auto s = h.checkNoDrag(); !s) return s;
    doc::Document nd = *h.document();
    doc::Variable* v = findVariable(nd, id);
    if (!v) return notFound(id);
    if (auto s = checkVariableType(type, values); !s) return s;
    if (textValues && type != "list") return badArg("textValues");
    if (type != "float" && !v->params.empty()) return badArg("type");
    v->type = type;
    v->values = values;
    v->textValues = textValues;
    if (type == "list" && std::find(values.begin(), values.end(), v->expr) == values.end()) v->expr = values[0];
    return commitWith(h, std::move(nd), "undo.updateVariable", id);
}

Status Variables::setVariableParams(const std::string& id, const std::vector<std::string>& params) {
    ThemeHost h(*s_);
    if (auto s = h.checkNoDrag(); !s) return s;
    doc::Document nd = *h.document();
    doc::Variable* v = findVariable(nd, id);
    if (!v) return notFound(id);
    if (!params.empty() && v->type != "float") return badArg("params");
    static const std::regex re("[A-Za-z_][A-Za-z0-9_]*");
    std::set<std::string> seen;
    for (const auto& p : params) {
        if (!std::regex_match(p, re) || p == v->name || !seen.insert(p).second) return Error("API_INVALID_NAME").with("name", p);
        if (expr::isReservedName(p)) return Error("EXPR_RESERVED_NAME").with("name", p);
    }
    if (v->params == params) return okStatus();
    v->params = params;
    return commitWith(h, std::move(nd), "undo.updateVariable", id);
}

Result<std::string> Variables::addVariantTable(const VariantTableDef& def) {
    ThemeHost h(*s_);
    if (auto s = h.checkNoDrag(); !s) return s.error();
    doc::Document nd = *h.document();
    doc::VariantTable t;
    t.id = doc::allocate(nd, doc::IdKind::Table);
    t.name = doc::defaultTableName(nd);
    applyDef(t, def);
    if (auto s = checkTable(nd, t); !s) return s.error();
    const std::string id = t.id;
    nd.variantTables().push_back(std::move(t));
    if (auto s = doc::validate(nd); !s) return s.error();
    if (auto s = commitWith(h, std::move(nd), "undo.addVariantTable", id); !s) return s.error();
    return id;
}

Status Variables::updateVariantTable(const std::string& id, const VariantTableDef& def) {
    ThemeHost h(*s_);
    if (auto s = h.checkNoDrag(); !s) return s;
    doc::Document nd = *h.document();
    doc::VariantTable* t = findTable(nd, id);
    if (!t) return notFound(id);
    applyDef(*t, def);
    if (auto s = checkTable(nd, *t); !s) return s;
    if (auto s = doc::validate(nd); !s) return s;
    return commitWith(h, std::move(nd), "undo.updateVariantTable", id);
}

Status Variables::setActiveVariant(const std::string& id, const std::string& row) {
    ThemeHost h(*s_);
    if (auto s = h.checkNoDrag(); !s) return s;
    doc::Document nd = *h.document();
    doc::VariantTable* t = findTable(nd, id);
    if (!t) return notFound(id);
    if (!t->row(row)) return notFound(row);
    t->active = row;
    return commitWith(h, std::move(nd), "undo.setActiveVariant", id);
}

Status Variables::renameVariantRow(const std::string& id, const std::string& row, const std::string& name) {
    ThemeHost h(*s_);
    if (auto s = h.checkNoDrag(); !s) return s;
    const auto cur = h.document();
    const doc::VariantTable* ct = cur->variantTable(id);
    if (!ct) return notFound(id);
    if (!ct->row(row)) return notFound(row);
    if (name.empty()) return badArg("name");
    if (name == row) return okStatus();
    if (ct->row(name)) return Error("DOC_DUPLICATE_NAME").with("name", name);
    doc::Document nd = *cur;
    doc::VariantTable& t = *findTable(nd, id);
    for (auto& r : t.variants)
        if (r.name == row) r.name = name;
    if (t.active == row) t.active = name;
    for (auto& el : nd.elements())
        for (auto& in : el.instances()) {
            if (!in.refFile().empty()) continue;
            for (auto& vr : in.variantRows())
                if (vr.table == id && vr.row == row) vr.row = name;
        }
    if (auto s = doc::validate(nd); !s) return s;
    return commitWith(h, std::move(nd), "undo.updateVariantTable", id);
}

Status Variables::deleteVariantTable(const std::string& id) {
    ThemeHost h(*s_);
    if (auto s = h.checkNoDrag(); !s) return s;
    doc::Document nd = *h.document();
    const size_t before = nd.variantTables().size();
    std::erase_if(nd.variantTables(), [&](const doc::VariantTable& t) { return t.id == id; });
    if (nd.variantTables().size() == before) return notFound(id);
    for (auto& el : nd.elements())
        for (auto& in : el.instances())
            if (in.refFile().empty()) std::erase_if(in.variantRows(), [&](const doc::Instance::VariantRow& r) { return r.table == id; });
    return commitWith(h, std::move(nd), "undo.deleteVariantTable", id);
}

Result<std::string> Variables::variantTableText(const std::string& id, char delimiter) const {
    const auto d = ThemeHost(*s_).document();
    const doc::VariantTable* t = d->variantTable(id);
    if (!t) return notFound(id);
    doc::TableText tt;
    for (const auto& c : t->columns) tt.header.push_back(d->variable(c) ? d->variable(c)->name : c);
    tt.rows = t->variants;
    return doc::writeTableText(tt, delimiter);
}

Result<ParsedVariantTable> Variables::parseVariantTableText(const std::string& text) const {
    const auto d = ThemeHost(*s_).document();
    auto t = doc::parseTableText(text);
    if (!t) return t.error();
    ParsedVariantTable out;
    for (size_t k = 0; k < t->header.size(); ++k) {
        const auto it = std::find_if(d->variables().begin(), d->variables().end(),
                                     [&](const doc::Variable& v) { return v.name == t->header[k]; });
        if (it == d->variables().end())
            return Error("API_NOT_FOUND").with("name", t->header[k]).with("line", 1.0).with("column", double(k) + 2);
        out.columns.push_back(it->id);
    }
    out.variants = std::move(t->rows);
    return out;
}

Status Variables::setInstanceVariables(const std::string& id, const std::optional<std::vector<doc::InstanceVariantRow>>& variantRows,
                                       const std::optional<std::vector<doc::InstanceOverride>>& overrides) {
    ThemeHost h(*s_);
    if (auto s = h.checkNoDrag(); !s) return s;
    const auto cur = h.document();
    if (auto s = requireAssembly(*cur); !s) return s;
    doc::Document nd = *cur;
    doc::Instance* in = findInstance(nd.active(), id);
    if (!in) return notFound(id);
    const doc::Document* T = regen::instanceTarget(*cur, *in, &h.links(), h.selfPath());
    if (!T) return notFound(in->refElement());
    if (variantRows) {
        std::set<std::string> seen;
        std::vector<doc::Instance::VariantRow> rows = *variantRows;
        for (auto& r : rows) {
            const doc::VariantTable* t = T->variantTable(r.table);
            if (!t) return notFound(r.table);
            if (!t->row(r.row) && doc::isLibraryRef(in->refFile()))
                if (const doc::LibraryPart* lp = nd.libraryPart(doc::libraryRefId(in->refFile())); lp && r.table == lp->sizesTable) {
                    std::vector<std::string> names;
                    for (const auto& v : t->variants) names.push_back(v.name);
                    const auto m = library::resolveRowName(names, r.row);
                    if (!m.row) return library::rowMatchError(m, r.row);
                    r.row = *m.row;
                }
            if (!t->row(r.row)) return notFound(r.row);
            if (!seen.insert(r.table).second) return badArg("variantRows");
            if (doc::isLibraryRef(in->refFile()))
                if (const doc::LibraryPart* lp = nd.libraryPart(doc::libraryRefId(in->refFile())); lp && r.table == lp->sizesTable) {
                    std::vector<std::string> all;
                    for (const auto& v : t->variants) all.push_back(v.name);
                    const auto allowed = lp->rowsFor(in->libraryStandard(), all);
                    if (std::find(allowed.begin(), allowed.end(), r.row) == allowed.end()) return badArg("row");
                }
        }
        in->variantRows() = rows;
        if (doc::isLibraryRef(in->refFile()))
            if (const doc::LibraryPart* lp = nd.libraryPart(doc::libraryRefId(in->refFile())))
                if (!doc::libraryStandardFits(*lp, in->libraryStandard(), doc::libraryInstanceRow(*lp, *in))) in->libraryStandard().clear();
    }
    if (overrides) {
        std::set<std::string> seen;
        const auto locked = standardVariables(*in);
        for (const auto& o : *overrides) {
            if (!T->variable(o.variable)) return notFound(o.variable);
            const bool kept = std::find(in->overrides().begin(), in->overrides().end(), o) != in->overrides().end();
            if (locked.count(o.variable) && !kept) return Error("API_LIBRARY_STANDARD_VARIABLE").with("name", T->variable(o.variable)->name);
            if (o.expr.empty() || !seen.insert(o.variable).second) return badArg("overrides");
        }
        in->overrides() = *overrides;
    }
    const doc::Instance* was = findInstance(cur->active(), id);
    const bool changed = was && (was->variantRows() != in->variantRows() || was->overrides() != in->overrides() ||
                                 was->libraryStandard() != in->libraryStandard());
    return commitWith(h, std::move(nd), "undo.instanceVariables", id, changed);
}

Result<InstanceVariables> Variables::instanceVariables(const std::string& id) const {
    const ThemeHost h(*s_);
    const auto d = h.document();
    if (auto s = requireAssembly(*d); !s) return s.error();
    const doc::Instance* in = findInstance(d->active(), id);
    if (!in) return notFound(id);
    const doc::Document* T = regen::instanceTarget(*d, *in, &h.links(), h.selfPath());
    if (!T) return notFound(in->refElement());
    InstanceVariables out;
    out.qualifier = regen::instanceQualifiers(*d).at(id);
    out.variables = T->variables();
    out.tables = T->variantTables();
    out.variantRows = in->variantRows();
    out.overrides = in->overrides();
    out.standard = standardVariables(*in);
    return out;
}

std::set<std::string> Variables::standardVariables(const doc::Instance& in) const {
    std::set<std::string> out;
    if (!doc::isLibraryRef(in.refFile())) return out;
    const auto d = ThemeHost(*s_).document();
    const doc::LibraryPart* lp = d->libraryPart(doc::libraryRefId(in.refFile()));
    if (!lp || !lp->document) return out;
    if (const doc::VariantTable* t = lp->document->variantTable(lp->sizesTable))
        for (const auto& c : t->columns) out.insert(c);
    return out;
}

Result<ExpressionCheck> Variables::checkExpression(const std::string& text, std::optional<expr::Dim> expected) const {
    const ThemeHost h(*s_);
    const auto d = h.document();
    const auto units = regen::documentUnits(*d);
    const auto vars = fieldVariables(h, *d, units);
    auto q = expr::evaluateField(text, expected, vars.env(), units);
    if (!q) {
        Error e = q.error();
        if (e.code == "EXPR_UNKNOWN_NAME")
            if (const auto* n = e.stringParam("name")) e.with("similar", expr::similarNames(*n, vars));
        return e;
    }
    ExpressionCheck out;
    out.value = q->value;
    out.dim = q->dim;
    double f = 1;
    if (q->dim == expr::LENGTH) f = expr::lengthFactor(units.length);
    else if (q->dim == expr::ANGLE) f = expr::angleFactor(units.angle);
    out.valueInDocUnits = q->value / f;
    return out;
}

std::vector<ExpressionName> Variables::expressionNames() const {
    const ThemeHost h(*s_);
    const auto d = h.document();
    const auto vars = fieldVariables(h, *d, regen::documentUnits(*d));
    std::vector<ExpressionName> own, fns;
    std::set<std::string> seen;
    for (const auto& e : vars.entries) {
        if (e.name.empty() || !seen.insert(e.name).second) continue;
        if (e.isFunction()) fns.push_back({e.name, ExpressionName::Kind::Function, e.function ? e.function->params : std::vector<std::string>{}});
        else own.push_back({e.name, ExpressionName::Kind::Variable, {}});
    }
    auto byName = [](const ExpressionName& a, const ExpressionName& b) { return a.name < b.name; };
    std::sort(own.begin(), own.end(), byName);
    std::sort(fns.begin(), fns.end(), byName);
    std::vector<ExpressionName> out = std::move(own);
    out.insert(out.end(), fns.begin(), fns.end());
    std::vector<ExpressionName> builtin;
    for (const auto& n : expr::builtinFunctionNames())
        if (seen.insert(n).second) builtin.push_back({n, ExpressionName::Kind::Builtin, {}});
    std::sort(builtin.begin(), builtin.end(), byName);
    out.insert(out.end(), builtin.begin(), builtin.end());
    return out;
}

expr::DocumentUnits Variables::units() const {
    return regen::documentUnits(*ThemeHost(*s_).document());
}

expr::VariableTable Variables::variableValues() const {
    const ThemeHost h(*s_);
    return regen::documentVariables(*h.document(), &h.links(), h.selfPath());
}

int Variables::variableReferenceCount(const std::string& variableId) const {
    return api_variables::variableReferenceCount(*ThemeHost(*s_).document(), variableId);
}

int Variables::variantTableReferenceCount(const std::string& tableId) const {
    const auto d = ThemeHost(*s_).document();
    int n = 0;
    for (const auto& el : d->elements())
        for (const auto& in : el.instances())
            if (in.refFile().empty())
                n += int(std::count_if(in.variantRows().begin(), in.variantRows().end(), [&](const auto& r) { return r.table == tableId; }));
    return n;
}

}
