// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_solutions/commands.h"

#include "api/core.h"
#include "api/theme_host.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "library/catalog.h"
#include "library/package.h"
#include "regen/connections.h"
#include "regen/part_model.h"
#include "regen/tables.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "kernel/kernel.h"

#include <algorithm>
#include <map>
#include <memory>
#include <mutex>
#include <set>

namespace construe::api_solutions {

namespace {

solutions::TableData packageTable(const library::Package& p) {
    solutions::TableData out;
    out.kind = p.description.kind;
    out.columns = p.sizes.columns;
    for (const auto& r : p.sizes.rows) {
        const expr::VariableTable vars = library::rowVariables(p, r.name);
        solutions::TableRow row;
        row.name = r.name;
        row.texts = r.values;
        for (const auto& c : out.columns) {
            const auto* e = vars.find(c);
            row.values.push_back(e ? e->value : Result<expr::Quantity>(Error("EXPR_UNKNOWN_NAME")));
        }
        row.designation = library::rowDesignation(p, r.name);
        for (const auto& e : vars.entries)
            if (e.isString()) row.strings.emplace(e.name, e.text);
        out.rows.push_back(std::move(row));
    }
    return out;
}

solutions::TableProvider catalogTables(const solutions::Solution& s, std::shared_ptr<const library::Catalog> cat) {
    auto def = std::make_shared<solutions::Definition>(solutions::parseDefinition(s.definition));
    auto files = std::make_shared<std::map<std::string, solutions::DataTable>>(s.files);
    auto cache = std::make_shared<std::map<std::string, std::optional<solutions::TableData>>>();
    return [def, files, cat, cache](const std::string& id) -> std::optional<solutions::TableData> {
        if (auto it = cache->find(id); it != cache->end()) return it->second;
        std::optional<solutions::TableData> out;
        if (const solutions::TableDef* t = def->table(id)) {
            if (!t->builtin.empty())
                out = t->builtin == "tapDrills" ? solutions::tapDrillsTable(regen::holeTables(), regen::threadCoarsePitch)
                                                : solutions::holesTable(regen::holeTables());
            else if (!t->file.empty()) {
                if (auto it = files->find(id); it != files->end()) out = solutions::fileTable(it->second);
            } else if (const library::CatalogItem* item = cat->find(t->library)) {
                out = packageTable(item->package);
            }
        }
        (*cache)[id] = out;
        return out;
    };
}

solutions::TableProvider cached(solutions::TableProvider p) {
    auto cache = std::make_shared<std::map<std::string, std::optional<solutions::TableData>>>();
    return [p, cache](const std::string& id) -> std::optional<solutions::TableData> {
        if (auto it = cache->find(id); it != cache->end()) return it->second;
        return (*cache)[id] = p(id);
    };
}

solutions::TableProvider withCatalogFallback(solutions::TableProvider p, const Json& definition, std::shared_ptr<const library::Catalog> cat) {
    auto def = std::make_shared<solutions::Definition>(solutions::parseDefinition(definition));
    return [p, def, cat](const std::string& id) -> std::optional<solutions::TableData> {
        if (auto t = p(id)) return t;
        if (const solutions::TableDef* t = def->table(id); t && !t->library.empty())
            if (const library::CatalogItem* item = cat->find(t->library)) return packageTable(item->package);
        return std::nullopt;
    };
}

solutions::TableProvider tracking(solutions::TableProvider p, std::shared_ptr<std::set<std::string>> used) {
    return [p, used](const std::string& id) {
        used->insert(id);
        return p(id);
    };
}

void embedUsedTables(doc::Document& nd, const Json& definition, const std::set<std::string>& used, Json& tableMap,
                     const library::Catalog& cat) {
    const solutions::Definition def = solutions::parseDefinition(definition);
    std::vector<solutions::TableDef> list = def.tables;
    for (const auto& id : used)
        if (solutions::isLibraryTableId(id))
            if (const solutions::TableDef* t = def.table(id)) list.push_back(*t);
    for (const auto& t : list) {
        if (t.library.empty() || !used.count(t.id) || tableMap.contains(t.id)) continue;
        const library::CatalogItem* li = cat.find(t.library);
        if (!li) continue;
        doc::LibraryPart lp = library::embed(li->package);
        if (!nd.libraryPart(lp.id)) nd.libraryParts().push_back(lp);
        tableMap[t.id] = lp.id;
    }
}

void expandWith(solutions::Definition& def, const library::Catalog& cat, const std::map<std::string, std::string>& libraries) {
    if (std::none_of(def.choices.begin(), def.choices.end(), [](const solutions::ChoiceDef& c) { return !c.query.empty(); })) return;
    std::vector<solutions::LibraryEntry> entries;
    for (const auto& item : cat.items) {
        const auto& d = item.package.description;
        if (!item.shadowedBy.empty() || d.kind.empty()) continue;
        solutions::LibraryEntry e;
        e.id = d.id;
        e.title = d.title;
        e.standard = d.standards.empty() ? std::string() : d.standards.front().code;
        e.kind = d.kind;
        e.columns = item.package.sizes.columns;
        entries.push_back(std::move(e));
    }
    solutions::expandQueries(def, entries);
    for (auto& c : def.choices) {
        if (c.query.empty()) continue;
        for (const auto& [id, copy] : libraries)
            if (solutions::isLibraryTableId(id) && std::find(c.options.begin(), c.options.end(), id) == c.options.end()) {
                c.options.push_back(id);
                c.optionQueries.emplace_back();
            }
    }
}

bool isQueryChoiceError(const solutions::Definition& def, const Error& e) {
    if (e.code != "SOL_CHOICE_VALUE") return false;
    const std::string* n = e.stringParam("name");
    const solutions::ChoiceDef* c = n ? def.choice(*n) : nullptr;
    return c && !c->query.empty();
}

bool isPointList(const Json& v) {
    if (!v.is_array() || v.empty()) return false;
    for (const auto& p : v)
        if (!p.is_array() || p.size() != 3 || !p[0].is_number() || !p[1].is_number() || !p[2].is_number()) return false;
    return true;
}

Json firstPointInputs(const solutions::Definition& def, const Json& inputs, const doc::Element& el, const regen::PartState& v) {
    if (auto ax = regen::axisPositions(def, inputs); !ax.empty()) return ax.front();
    if (def.framePoint.empty() || !inputs.contains(def.framePoint)) return inputs;
    const Json& p = inputs[def.framePoint];
    Json out = inputs;
    if (isPointList(p)) out[def.framePoint] = p[0];
    else if (auto pts = regen::connectionSketchPoints(el, v, def, inputs); pts && *pts) out = regen::inputsAtPoint(def, inputs, (**pts)[0]);
    return out;
}

std::string defaultConnectionName(const doc::Element& el, const std::string& title) {
    for (int n = 1;; ++n) {
        const std::string name = title + std::to_string(n);
        if (std::none_of(el.features().begin(), el.features().end(), [&](const doc::FeaturePtr& f) { return f->name() == name; })) return name;
    }
}

Error notFound(const std::string& id) { return Error("API_NOT_FOUND").with("id", id); }
Error badArg(const std::string& name) { return Error("API_INVALID_ARGUMENT").with("name", name); }
Error notAssembly(const std::string& id) { return Error("API_NOT_ASSEMBLY").with("id", id); }
Error stateUnavailable() { return Error("API_STATE_UNAVAILABLE"); }

Status requireAssembly(const doc::Document& d) {
    if (!d.active().isAssembly()) return notAssembly(d.active().id());
    return okStatus();
}

StateRef stateBefore(const doc::Element& el, int i) {
    return i == 0 ? StateRef::initial() : StateRef::after(el.features()[size_t(i - 1)]->id());
}

Result<std::shared_ptr<const regen::PartState>> availableState(const ThemeHost& host, const StateRef& ref) {
    auto st = host.state(ref);
    if (!st) return st.error();
    if (!*st) return stateUnavailable();
    return *st;
}

struct PackSlot : ThemeData {
    std::mutex mu;
    std::weak_ptr<const regen::PartState> state;
    regen::PackCache cache;
};

PackSlot& packSlot(const Session& s) {
    ThemeHost host(const_cast<Session&>(s));
    return static_cast<PackSlot&>(host.themeData("api_solutions", [] { return std::make_unique<PackSlot>(); }));
}

Status solutionSource(const Session& s, const doc::Document& d, const std::string& source, Json& definition,
                      solutions::TableProvider& tables, std::map<std::string, std::string>& libraries, StateRef& ref) {
    const ThemeHost host(const_cast<Session&>(s));
    const doc::Element& el = d.active();
    if (const doc::FeaturePtr f = el.find(source); f && f->type() == doc::FeatureType::Connection) {
        const Json& fd = f->pattern()->def();
        const doc::SolutionCopy* copy = d.solution(fd["solution"].get<std::string>());
        if (!copy) return notFound(fd["solution"].get<std::string>());
        definition = copy->definition;
        const Json tableMap = fd.contains("tables") ? fd["tables"] : Json::object();
        tables = cached(withCatalogFallback(regen::connectionTables(d, *copy, tableMap), copy->definition, host.libraryCatalog()));
        for (const auto& [k, v] : tableMap.items()) libraries[k] = v.get<std::string>();
        ref = stateBefore(el, el.indexOf(source));
    } else {
        const solutions::CatalogItem* item = host.solutionCatalog()->find(source);
        if (!item) return notFound(source);
        definition = item->solution.definition;
        tables = catalogTables(item->solution, host.libraryCatalog());
    }
    return okStatus();
}

Result<SolutionPlan> planOf(const Session& s, const Json& definition, const solutions::TableProvider& tables,
                            const std::map<std::string, std::string>& libraries, const StateRef& ref, const Json& inputsIn,
                            const Json& choices, bool withOptions, bool lazy = false) {
    const ThemeHost host(const_cast<Session&>(s));
    auto st = host.state(ref);
    if (!st) return st.error();
    solutions::Definition def = solutions::parseDefinition(definition);
    expandWith(def, *host.libraryCatalog(), libraries);
    SolutionPlan out;
    const auto d = host.document();
    const Json inputs = firstPointInputs(def, inputsIn, d->active(), **st);
    PackSlot& slot = packSlot(s);
    std::lock_guard<std::mutex> lock(slot.mu);
    if (slot.state.lock() != *st) {
        slot.state = *st;
        slot.cache = regen::PackCache{};
    }
    slot.cache.measure = true;
    const kernel::Kernel& k = host.kernel();
    const regen::ConnectionPlan plan = regen::planConnection(k, def, tables, inputs, choices, **st, nullptr, &slot.cache);
    out.error = plan.plan.error;
    out.warnings = plan.plan.warnings;
    out.report = regen::connectionReport(plan, libraries);
    out.fits = plan.plan.fits;
    out.packEndRequired = solutions::packEndRequired(def, choices, tables);
    const auto values = solutions::choiceValues(def, choices);
    for (const auto& c : def.choices) {
        out.values[c.id] = values.at(c.id);
        if (auto a = plan.plan.autoValues.find(c.id); a != plan.plan.autoValues.end()) out.values[c.id] = a->second;
        if (out.values[c.id].is_null() && c.type == "value") {
            const auto opts = solutions::choiceOptions(def, c, values, tables);
            if (!opts.empty()) out.values[c.id] = opts.front().first;
        }
    }
    if (!withOptions) return out;
    slot.cache.measure = !lazy;
    std::map<std::string, Json> current = out.values;
    for (const auto& c : def.choices) {
        if (c.type == "length" || c.type == "number") continue;
        auto opts = solutions::choiceOptions(def, c, current, tables);
        out.options[c.id] = opts;
        auto& ok = out.suitable[c.id];
        if (solutions::isTypeChoice(def, c)) {
            for (const auto& [value, label] : opts) ok.push_back(value);
            continue;
        }
        for (const auto& [value, label] : opts) {
            Json trial = choices;
            for (const auto& [key, v] : current) trial[key] = v;
            trial[c.id] = c.type == "bool" ? Json(value == "true") : Json(value);
            if (!c.autoChoice.empty()) trial[c.autoChoice] = false;
            const auto p = regen::planConnection(k, def, tables, inputs, trial, **st, nullptr, &slot.cache);
            if (!p.plan.error && solutions::nearestFree(p.plan)) ok.push_back(value);
            else if (p.plan.error && p.plan.error->code == "SOL_PACK_UNMEASURED") ok.push_back(value), out.unchecked[c.id].push_back(value);
            else if (p.plan.error) out.reasons[c.id].insert_or_assign(value, *p.plan.error);
            else
                for (const auto& w : p.plan.warnings)
                    if (w.code == "SOL_NEAREST_ROW" || w.code == "SOL_WRENCH_SIZE") {
                        out.reasons[c.id].insert_or_assign(value, w);
                        break;
                    }
        }
    }
    return out;
}

void writeFits(doc::Document& nd, const std::vector<solutions::FitPlan>& fits, const Json& inputs) {
    auto& list = nd.active().annotations();
    for (const auto& f : fits) {
        if (!inputs.contains(f.input) || !inputs[f.input].is_string()) continue;
        const std::string face = inputs[f.input].get<std::string>();
        auto same = std::find_if(list.begin(), list.end(), [&](const Json& a) {
            return a.value("type", std::string()) == "fit" && a.value("face", std::string()) == face;
        });
        Json a = {{"id", same != list.end() ? (*same)["id"].get<std::string>() : doc::allocate(nd, doc::IdKind::Annotation)},
                  {"type", "fit"}, {"face", face}, {"field", f.field}};
        if (same != list.end()) {
            for (const char* k : {"at", "labelOffset", "showDeviations"})
                if (same->contains(k)) a[k] = (*same)[k];
            *same = std::move(a);
        } else {
            list.push_back(std::move(a));
        }
    }
}

Result<doc::Document> updatedSolution(Session& s, const std::string& featureId, const Json& inputs, const Json& choices,
                                      const std::optional<std::string>& cut, const Json& points = Json()) {
    const ThemeHost host(s);
    {
        const auto d0 = host.document();
        const doc::Element& el0 = d0->active();
        const int i0 = el0.indexOf(featureId);
        if (i0 < 0 || el0.features()[size_t(i0)]->type() != doc::FeatureType::Connection) return notFound(featureId);
    }
    if (!inputs.is_null() && !inputs.is_object()) return badArg("inputs");
    if (!choices.is_null() && !choices.is_object()) return badArg("choices");
    if (cut && !cut->empty() && *cut != "assembly" && *cut != "parts") return badArg("cut");
    ThemeHost(s).syncBeforeCommand();
    if (!points.is_null() && !(points.is_array() && (points.empty() || isPointList(points)))) return badArg("points");
    const auto d = host.document();
    const doc::Element& el = d->active();
    int i = el.indexOf(featureId);
    Json fj = doc::featureToJsonValue(*el.features()[size_t(i)]);
    auto merged = [](const Json& stored, const Json& patch) {
        Json out = stored.is_object() ? stored : Json::object();
        if (patch.is_object())
            for (auto it = patch.begin(); it != patch.end(); ++it) {
                if (it.value().is_null()) out.erase(it.key());
                else out[it.key()] = it.value();
            }
        return out;
    };
    fj["inputs"] = merged(fj.value("inputs", Json::object()), inputs);
    fj["choices"] = merged(fj.value("choices", Json::object()), choices);
    const Json newInputs = fj["inputs"], newChoices = fj["choices"];
    doc::Document base = *d;
    if (points.is_array() && !points.empty()) {
        const doc::SolutionCopy* copy = base.solution(fj["solution"].get<std::string>());
        if (!copy) return notFound(fj["solution"].get<std::string>());
        const solutions::Definition D = solutions::parseDefinition(copy->definition);
        if (D.framePoint.empty()) return badArg("points");
        auto st = availableState(host, stateBefore(el, i));
        if (!st) return st.error();
        if (regen::isPointsSketch(D, newInputs)) {
            if (auto r = host.addSketchPoints(base, newInputs[D.framePoint]["sketch"].get<std::string>(), points, **st); !r)
                return r.error();
        } else {
            if (!newInputs.contains(D.frameFace) || !newInputs[D.frameFace].is_string()) return badArg("inputs");
            auto sk = host.pointsSketch(base, newInputs[D.frameFace].get<std::string>(), points, st->get(), i);
            if (!sk) return sk.error();
            fj["inputs"][D.framePoint] = Json{{"sketch", *sk}};
            i = base.active().indexOf(featureId);
        }
    }
    if (const doc::SolutionCopy* copy = base.solution(fj["solution"].get<std::string>())) {
        Json tableMap = fj.contains("tables") ? fj["tables"] : Json::object();
        auto used = std::make_shared<std::set<std::string>>();
        const auto provider =
            tracking(withCatalogFallback(regen::connectionTables(base, *copy, tableMap), copy->definition, host.libraryCatalog()), used);
        std::map<std::string, std::string> libs;
        for (const auto& [k, v] : tableMap.items()) libs[k] = v.get<std::string>();
        auto p = planOf(s, copy->definition, provider, libs, stateBefore(el, el.indexOf(featureId)), newInputs, newChoices, false);
        if (p && p->error && isQueryChoiceError(solutions::parseDefinition(copy->definition), *p->error)) return *p->error;
        if (p && !p->error) writeFits(base, p->fits, newInputs);
        const Json definition = copy->definition;
        embedUsedTables(base, definition, *used, tableMap, *host.libraryCatalog());
        if (!tableMap.empty()) fj["tables"] = tableMap;
    }
    if (cut) {
        if (*cut == "parts") fj["cut"] = "parts";
        else fj.erase("cut");
    }
    return api::applyFeatureJson(base, featureId, fj, i, true);
}

Status commitConnections(Session& s, doc::Document nd, const std::vector<std::string>& ids, const std::string& labelKey) {
    CommitOptions options;
    options.subject = ids.front();
    ThemeHost host(s);
    host.materializeConnections(nd, ids);
    return host.commit(std::move(nd), labelKey, options);
}

}

Solutions::Solutions(Session& s) : s_(&s) {}

Solutions of(Session& s) {
    return Solutions(s);
}

const Solutions of(const Session& s) {
    return Solutions(const_cast<Session&>(s));
}

Result<SolutionPlan> Solutions::solutionPlan(const std::string& source, const Json& inputs, const Json& choices,
                                             bool withOptions, bool lazy) const {
    const auto d = ThemeHost(*s_).document();
    if (auto r = requireAssembly(*d); !r) return r.error();
    if (!inputs.is_object()) return badArg("inputs");
    if (!choices.is_object()) return badArg("choices");
    Json definition;
    solutions::TableProvider tables;
    std::map<std::string, std::string> libraries;
    StateRef ref = StateRef::final();
    if (auto r = solutionSource(*s_, *d, source, definition, tables, libraries, ref); !r) return r.error();
    return planOf(*s_, definition, tables, libraries, ref, inputs, choices, withOptions, lazy);
}

Result<std::vector<Json>> Solutions::solutionPositions(const std::string& source, const Json& inputs,
                                                       const Json& points) const {
    const ThemeHost host(*s_);
    const auto d = host.document();
    const doc::Element& el = d->active();
    if (auto r = requireAssembly(*d); !r) return r.error();
    if (!inputs.is_object()) return badArg("inputs");
    if (!points.is_null() && !(points.is_array() && (points.empty() || isPointList(points)))) return badArg("points");
    Json definition;
    solutions::TableProvider tables;
    std::map<std::string, std::string> libraries;
    StateRef ref = StateRef::final();
    if (auto r = solutionSource(*s_, *d, source, definition, tables, libraries, ref); !r) return r.error();
    auto st = availableState(host, ref);
    if (!st) return st.error();
    const solutions::Definition def = solutions::parseDefinition(definition);
    Json in = inputs;
    std::vector<Json> clicks;
    if (!def.framePoint.empty() && in.contains(def.framePoint) && isPointList(in[def.framePoint])) {
        for (const auto& p : in[def.framePoint]) clicks.push_back(p);
        in[def.framePoint] = in[def.framePoint][0];
    }
    if (points.is_array())
        for (const auto& p : points) clicks.push_back(p);
    const bool sketch = regen::isPointsSketch(def, in);
    std::vector<Json> out;
    if (!def.frameAxis.empty() && in.contains(def.frameAxis)) {
        const Json& ax = in[def.frameAxis];
        for (const auto& a : ax.is_array() ? ax : Json::array({ax})) {
            Json one = in;
            one[def.frameAxis] = a;
            if (sketch || !clicks.empty()) one.erase(def.framePoint);
            out.push_back(std::move(one));
        }
    }
    if (sketch) {
        auto pts = regen::connectionSketchPoints(el, **st, def, in);
        if (!pts) return pts.error();
        for (const auto& p : **pts) out.push_back(regen::inputsAtPoint(def, regen::withoutAxis(def, in), p));
    }
    for (const auto& p : clicks)
        out.push_back(regen::inputsAtPoint(def, regen::withoutAxis(def, in),
                                           Point3(p[0].get<double>(), p[1].get<double>(), p[2].get<double>())));
    if (out.empty()) out.push_back(in);
    regen::mergeCoincidentPositions(host.kernel(), **st, def, out);
    return out;
}

Result<Json> Solutions::solutionChoicesAfter(const std::string& source, const Json& choices,
                                             const std::string& changed) const {
    const auto d = ThemeHost(*s_).document();
    if (auto r = requireAssembly(*d); !r) return r.error();
    if (!choices.is_object()) return badArg("choices");
    Json definition;
    solutions::TableProvider tables;
    std::map<std::string, std::string> libraries;
    StateRef ref = StateRef::final();
    if (auto r = solutionSource(*s_, *d, source, definition, tables, libraries, ref); !r) return r.error();
    solutions::Definition def = solutions::parseDefinition(definition);
    expandWith(def, *ThemeHost(*s_).libraryCatalog(), libraries);
    if (!def.choice(changed)) return badArg("changed");
    return solutions::resetDependentChoices(def, choices, changed, tables);
}

Result<SolutionPlan> Solutions::solutionDraftPlan(const Json& definition, const Json& inputs, const Json& choices,
                                                  const std::map<std::string, solutions::DataTable>& tables) const {
    if (auto r = requireAssembly(*ThemeHost(*s_).document()); !r) return r.error();
    if (!definition.is_object()) return badArg("definition");
    if (!inputs.is_object()) return badArg("inputs");
    if (!choices.is_object()) return badArg("choices");
    if (auto r = solutions::checkDefinition(definition); !r) return r.error();
    solutions::Solution draft;
    draft.definition = definition;
    draft.files = tables;
    return planOf(*s_, definition, catalogTables(draft, ThemeHost(*s_).libraryCatalog()), {}, StateRef::final(), inputs, choices,
                  false);
}

Result<std::string> Solutions::saveSolution(const std::string& parent0, const std::string& folder, const Json& definition,
                                            const std::map<std::string, std::string>& files, bool replace) {
    if (parent0.empty()) return badArg("parent");
    auto parent = ThemeHost(*s_).outputPath(parent0);
    if (!parent) return parent.error();
    if (!definition.is_object()) return badArg("definition");
    auto dir = solutions::saveSolution(*parent, folder, definition, files, replace);
    if (!dir) return dir.error();
    ThemeHost(*s_).refreshLibrary();
    return *dir;
}

Result<SolutionRecordingOf> Solutions::solutionRecording(const std::string& packageId) const {
    const solutions::CatalogItem* item = ThemeHost(*s_).solutionCatalog()->find(packageId);
    if (!item) return notFound(packageId);
    auto r = solutions::recordingOf(item->solution);
    if (!r) return r.error();
    return SolutionRecordingOf{std::move(*r), item->solution.dir};
}

Result<std::string> Solutions::applySolution(const std::string& packageId, const Json& inputs, const Json& choices,
                                             const std::string& cut) {
    auto ids = applySolutionAxes(packageId, inputs, {}, choices, cut);
    if (!ids) return ids.error();
    return ids->front();
}

Result<std::vector<std::string>> Solutions::applySolutionAxes(const std::string& packageId, const Json& inputs,
                                                              const std::vector<std::string>& axes, const Json& choices,
                                                              const std::string& cut, bool withPoints,
                                                              const Json& points) {
    if (auto r = ThemeHost(*s_).checkNoDrag(); !r) return r.error();
    const ThemeHost host(*s_);
    if (auto r = requireAssembly(*host.document()); !r) return r.error();
    if (!inputs.is_object()) return badArg("inputs");
    if (!choices.is_object()) return badArg("choices");
    if (!cut.empty() && cut != "assembly" && cut != "parts") return badArg("cut");
    if (!points.is_null() && !(points.is_array() && (points.empty() || isPointList(points)))) return badArg("points");
    ThemeHost(*s_).syncBeforeCommand();
    const auto cat = ThemeHost(*s_).solutionCatalog();
    const solutions::CatalogItem* item = cat->find(packageId);
    if (!item) return notFound(packageId);
    const solutions::Definition D = solutions::parseDefinition(item->solution.definition);
    const std::string axisInput = D.frameAxis;
    if (!axes.empty() && axisInput.empty()) return badArg("axes");
    const bool toSketch = points.is_array() && !points.empty() && regen::isPointsSketch(D, inputs);
    if (points.is_array() && !points.empty() && !toSketch) {
        Json in = inputs;
        in[D.framePoint] = points;
        return applySolutionAxes(packageId, in, axes, choices, cut, true);
    }
    const bool byAxis = !axes.empty() || (!D.frameAxis.empty() && inputs.contains(D.frameAxis));
    const bool mixed = withPoints && byAxis && !D.framePoint.empty() && inputs.contains(D.framePoint) &&
                       isPointList(inputs[D.framePoint]);
    std::vector<Json> perConnection;
    if (axes.empty()) perConnection.push_back(inputs);
    for (const auto& a : axes) {
        Json in = inputs;
        in[axisInput] = a;
        perConnection.push_back(std::move(in));
    }
    std::vector<Json> perPlan = perConnection;
    if (mixed) {
        for (auto& in : perPlan) in[D.framePoint] = inputs[D.framePoint][0];
        for (const auto& p : inputs[D.framePoint]) {
            Json in = regen::withoutAxis(D, inputs);
            in[D.framePoint] = p;
            perPlan.push_back(std::move(in));
        }
    }
    doc::Document nd = *host.document();
    if (toSketch) {
        auto st = availableState(host, StateRef::final());
        if (!st) return st.error();
        if (auto r = ThemeHost(*s_).addSketchPoints(nd, inputs[D.framePoint]["sketch"].get<std::string>(), points, **st); !r)
            return r.error();
    }
    const doc::SolutionCopy copy = solutions::embed(item->solution);
    if (!nd.solution(copy.id)) nd.solutions().push_back(copy);
    Json tables = Json::object();
    const auto lib = ThemeHost(*s_).libraryCatalog();
    std::vector<std::pair<std::vector<solutions::FitPlan>, Json>> fitsOf;
    {
        auto used = std::make_shared<std::set<std::string>>();
        const auto provider = tracking(catalogTables(item->solution, lib), used);
        for (size_t k = 0; k < perPlan.size(); ++k) {
            auto p = planOf(*s_, item->solution.definition, provider, {}, StateRef::final(), perPlan[k], choices, false);
            if (p && p->error && isQueryChoiceError(D, *p->error)) return *p->error;
            if (p && !p->error) fitsOf.emplace_back(p->fits, perPlan[k]);
        }
        embedUsedTables(nd, copy.definition, *used, tables, *lib);
    }
    const bool pointList = !D.framePoint.empty() && inputs.contains(D.framePoint) && isPointList(inputs[D.framePoint]);
    if (mixed || (pointList && !byAxis)) {
        if (!inputs.contains(D.frameFace) || !inputs[D.frameFace].is_string()) return badArg("inputs");
        auto sk = ThemeHost(*s_).pointsSketch(nd, inputs[D.frameFace].get<std::string>(), inputs[D.framePoint]);
        if (!sk) return sk.error();
        for (auto& in : perConnection) in[D.framePoint] = Json{{"sketch", *sk}};
    } else if (pointList) {
        for (auto& in : perConnection) in[D.framePoint] = inputs[D.framePoint][0];
    }
    if (axes.size() > 1) {
        Json in = perConnection.front();
        in[axisInput] = axes;
        perConnection = {std::move(in)};
    }
    std::vector<std::string> ids;
    for (const Json& in : perConnection) {
        const std::string id = doc::allocate(nd, doc::IdKind::Feature);
        Json fj = Json::object();
        fj["id"] = id;
        fj["type"] = "connection";
        fj["name"] = defaultConnectionName(nd.active(), ThemeHost(*s_).libraryText(copy.title));
        fj["suppressed"] = false;
        fj["solution"] = copy.id;
        fj["inputs"] = in;
        fj["choices"] = choices;
        if (!tables.empty()) fj["tables"] = tables;
        if (cut == "parts") fj["cut"] = "parts";
        auto r = api::applyFeatureJson(nd, id, fj, api::insertionIndex(nd.active()), false);
        if (!r) return r.error();
        nd = std::move(*r);
        if (nd.active().rollback().kind != doc::Rollback::Kind::End) nd.active().rollback() = {doc::Rollback::Kind::After, id};
        ids.push_back(id);
    }
    for (const auto& [fits, in] : fitsOf) writeFits(nd, fits, in);
    if (auto r = commitConnections(*s_, std::move(nd), ids, "undo.applySolution"); !r) return r.error();
    return ids;
}

Status Solutions::updateSolution(const std::string& featureId, const Json& inputs, const Json& choices,
                                 const std::optional<std::string>& cut) {
    if (auto r = ThemeHost(*s_).checkNoDrag(); !r) return r;
    auto r = updatedSolution(*s_, featureId, inputs, choices, cut);
    if (!r) return r.error();
    return commitConnections(*s_, std::move(*r), {featureId}, "undo.updateSolution");
}

Result<std::vector<std::string>> Solutions::updateSolutionAxes(const std::string& featureId, const Json& inputs,
                                                               const std::vector<std::string>& axes,
                                                               const Json& choices,
                                                               const std::optional<std::string>& cut,
                                                               const Json& points) {
    Json in = inputs.is_null() && !axes.empty() ? Json::object() : inputs;
    {
        const auto d = ThemeHost(*s_).document();
        if (!axes.empty() && d->active().indexOf(featureId) >= 0)
            if (const auto f = d->active().find(featureId); f && f->pattern())
                if (const doc::SolutionCopy* c = d->solution(f->pattern()->def()["solution"].get<std::string>())) {
                    const std::string ai = solutions::parseDefinition(c->definition).frameAxis;
                    if (ai.empty()) return badArg("axes");
                    if (in.is_object()) in[ai] = axes.size() == 1 ? Json(axes.front()) : Json(axes);
                }
    }
    if (auto r = ThemeHost(*s_).checkNoDrag(); !r) return r.error();
    auto r = updatedSolution(*s_, featureId, in, choices, cut, points);
    if (!r) return r.error();
    if (auto c = commitConnections(*s_, std::move(*r), {featureId}, "undo.updateSolution"); !c) return c.error();
    return std::vector<std::string>{featureId};
}

Status Solutions::setConnectionEditing(const std::optional<std::string>& featureId) {
    if (featureId) {
        const auto d = ThemeHost(*s_).document();
        const doc::FeaturePtr f = d->active().find(*featureId);
        if (!d->active().isAssembly() || !f || f->type() != doc::FeatureType::Connection) return notFound(*featureId);
    }
    ThemeHost(*s_).setConnectionEditing(featureId);
    return okStatus();
}

std::optional<std::string> Solutions::connectionEditing() const {
    return ThemeHost(*s_).connectionEditing();
}

std::optional<Json> Solutions::connectionReport(const std::string& featureId) const {
    auto st = ThemeHost(*s_).state(StateRef::final());
    if (!st || !*st) return std::nullopt;
    auto it = (*st)->connections.find(featureId);
    if (it == (*st)->connections.end()) return std::nullopt;
    std::optional<Json> out;
    out.emplace(it->second);
    return out;
}

}
