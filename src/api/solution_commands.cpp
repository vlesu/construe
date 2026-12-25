// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api/errors.h"
#include "api/model_lookup.h"
#include "base_util/files.h"
#include "api/feature_commands.h"
#include "api/owned_cuts.h"
#include "api/session_state.h"
#include "io_mesh/atomic_file.h"
#include "io_mesh/body_mesh.h"
#include "io_mesh/mesh_files.h"
#include "regen/tables.h"
#include "base_json/json.h"
#include "base_error/error.h"
#include "regen/names.h"
#include "kernel/history.h"
#include "kernel/shape.h"
#include "regen/connections.h"
#include "regen/part_queries.h"
#include "sketch/sketch.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_measure.h"

#include <algorithm>
#include <filesystem>
#include <set>

namespace construe::api {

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

std::string defaultConnectionName(const doc::Element& el, const std::string& title) {
    for (int n = 1;; ++n) {
        const std::string name = title + std::to_string(n);
        if (std::none_of(el.features().begin(), el.features().end(), [&](const doc::FeaturePtr& f) { return f->name() == name; })) return name;
    }
}

}

std::shared_ptr<const solutions::Catalog> SessionState::solutionCatalog() const {
    if (!solutionCatalog_) solutionCatalog_ = std::make_shared<const solutions::Catalog>(solutions::scan(libraryDirs_));
    return solutionCatalog_;
}

Result<std::string> SessionState::addPointsConnection(doc::Document& nd, const regen::PartState& state, const std::string& packageId,
                                                 const Json& inputs, const Json& choices) const {
    const solutions::CatalogItem* item = solutionCatalog()->find(packageId);
    if (!item) return notFound(packageId);
    solutions::Definition D = solutions::parseDefinition(item->solution.definition);
    if (D.framePoint.empty() || D.frameFace.empty() || !inputs.contains(D.framePoint) || !isPointList(inputs[D.framePoint]) ||
        !inputs.contains(D.frameFace) || !inputs[D.frameFace].is_string())
        return badArg("inputs");
    const doc::SolutionCopy copy = solutions::embed(item->solution);
    if (!nd.solution(copy.id)) nd.solutions().push_back(copy);
    const auto cat = libraryCatalog();
    auto used = std::make_shared<std::set<std::string>>();
    const auto provider = tracking(catalogTables(item->solution, cat), used);
    solutions::Definition def = D;
    expandWith(def, *cat, {});
    regen::PackCache cache;
    for (const auto& p : inputs[D.framePoint]) {
        Json in = inputs;
        in[D.framePoint] = p;
        const auto plan = regen::planConnection(k_, def, provider, in, choices, state, nullptr, &cache);
        if (plan.plan.error && isQueryChoiceError(D, *plan.plan.error)) return *plan.plan.error;
    }
    Json tables = Json::object();
    embedUsedTables(nd, copy.definition, *used, tables, *cat);
    auto sk = pointsSketch(nd, inputs[D.frameFace].get<std::string>(), inputs[D.framePoint], &state);
    if (!sk) return sk.error();
    Json in = inputs;
    in[D.framePoint] = Json{{"sketch", *sk}};
    const std::string id = doc::allocate(nd, doc::IdKind::Feature);
    Json fj = Json::object();
    fj["id"] = id;
    fj["type"] = "connection";
    fj["name"] = defaultConnectionName(nd.active(), libraryText(copy.title));
    fj["suppressed"] = false;
    fj["solution"] = copy.id;
    fj["inputs"] = in;
    fj["choices"] = choices;
    if (!tables.empty()) fj["tables"] = tables;
    auto r = applyFeatureJson(nd, id, fj, insertionIndex(nd.active()), false);
    if (!r) return r.error();
    nd = std::move(*r);
    if (nd.active().rollback().kind != doc::Rollback::Kind::End) nd.active().rollback() = {doc::Rollback::Kind::After, id};
    return id;
}

Result<Plane> SessionState::faceSketchFrame(const std::string& faceRef, const regen::PartState* state) const {
    const regen::PartState* v = state;
    regen::StatePtr held;
    if (!v) {
        auto st = stateOf(StateRef::final());
        if (!st || !*st) return apiError("API_STATE_UNAVAILABLE");
        held = *st;
        v = held.get();
    }
    std::vector<regen::Message> warnings;
    auto frame = regen::sketchPlaneOnFace(faceRef, *v, k_, warnings);
    if (!frame) return badArg("face");
    return *frame;
}

Result<std::string> SessionState::placeFacePoint(const std::optional<std::string>& sketchId, const std::string& faceRef,
                                            const std::array<double, 3>& at) {
    if (auto s = checkNoDrag(); !s) return s.error();
    const Json pt = Json::array({at[0], at[1], at[2]});
    if (!sketchId) {
        doc::Document nd = doc();
        auto sid = pointsSketch(nd, faceRef, Json::array({pt}));
        if (!sid) return sid.error();
        if (auto s = commit(std::move(nd), "undo.createSketch", {}, *sid); !s) return s.error();
        return sid;
    }
    const doc::Element& el = doc().active();
    const int i = el.indexOf(*sketchId);
    if (i < 0 || !el.features()[size_t(i)]->sketchData()) return notFound(*sketchId);
    const std::string face = el.features()[size_t(i)]->sketchData()->plane.face;
    Result<Plane> frame = Error("API_STATE_UNAVAILABLE");
    if (auto ss = sketchState(*sketchId)) frame = ss->frame;
    else if (!face.empty()) frame = faceSketchFrame(face);
    if (!frame) return frame.error();
    doc::Document nd = doc();
    Json fj = doc::featureToJsonValue(*el.features()[size_t(i)]);
    const Point2 q = frame->toLocal(Point3(at[0], at[1], at[2]));
    fj["entities"].push_back(Json{{"id", doc::allocate(nd, doc::IdKind::Entity)}, {"type", "point"}, {"x", q.x()}, {"y", q.y()}});
    auto r = applyFeatureJson(nd, *sketchId, fj, i, true);
    if (!r) return r.error();
    if (auto s = commit(std::move(*r), "undo.sketchAdd", {*sketchId}, *sketchId); !s) return s.error();
    return *sketchId;
}

Result<std::optional<std::vector<Point3>>> SessionState::documentSketchPoints(const doc::Element& el, const solutions::Definition& def,
                                                                         const Json& inputs) const {
    if (def.framePoint.empty() || !inputs.contains(def.framePoint) || !inputs[def.framePoint].is_object()) return std::optional<std::vector<Point3>>();
    const std::string id = inputs[def.framePoint].value("sketch", std::string());
    const auto f = el.find(id);
    if (!f || !f->sketchData() || f->sketchData()->plane.face.empty()) return Error("REGEN_INPUT_ERROR").with("id", id);
    auto frame = faceSketchFrame(f->sketchData()->plane.face);
    if (!frame) return frame.error();
    std::vector<Point3> out;
    for (const auto& e : f->sketchData()->entities)
        if (e.type == sketch::EntityType::Point) out.push_back(frame->toWorld(Point2(e.x, e.y)));
    if (out.empty()) return Error("SOL_NO_POINTS").with("name", def.framePoint).with("id", id);
    return std::optional(std::move(out));
}

Result<std::string> SessionState::pointsSketch(doc::Document& nd, const std::string& faceRef, const Json& points,
                                          const regen::PartState* state, int at) const {
    auto fr = faceSketchFrame(faceRef, state);
    if (!fr) return fr.error();
    const Plane frame = *fr;
    const std::string sid = doc::allocate(nd, doc::IdKind::Feature);
    Json sj = Json::object();
    sj["id"] = sid;
    sj["type"] = "sketch";
    sj["name"] = doc::defaultFeatureName(nd.active(), doc::FeatureType::Sketch, std::string());
    sj["suppressed"] = false;
    sj["plane"] = Json{{"face", faceRef}};
    sj["entities"] = Json::array();
    for (const auto& p : points) {
        const Point2 q = frame.toLocal(Point3(p[0].get<double>(), p[1].get<double>(), p[2].get<double>()));
        sj["entities"].push_back(Json{{"id", doc::allocate(nd, doc::IdKind::Entity)}, {"type", "point"}, {"x", q.x()}, {"y", q.y()}});
    }
    sj["constraints"] = Json::array();
    auto r = applyFeatureJson(nd, sid, sj, at < 0 ? insertionIndex(nd.active()) : at, false);
    if (!r) return r.error();
    nd = std::move(*r);
    if (at < 0 && nd.active().rollback().kind != doc::Rollback::Kind::End) nd.active().rollback() = {doc::Rollback::Kind::After, sid};
    return sid;
}

Status SessionState::addSketchPoints(doc::Document& nd, const std::string& sketch, const Json& points, const regen::PartState& state) const {
    const doc::Element& el = nd.active();
    const int i = el.indexOf(sketch);
    if (i < 0 || !el.features()[size_t(i)]->sketchData()) return notFound(sketch);
    Result<Plane> frame = Error("API_STATE_UNAVAILABLE");
    if (const auto it = state.sketches.find(sketch); it != state.sketches.end()) frame = it->second.frame;
    else if (const std::string face = el.features()[size_t(i)]->sketchData()->plane.face; !face.empty()) frame = faceSketchFrame(face, &state);
    if (!frame) return frame.error();
    Json fj = doc::featureToJsonValue(*el.features()[size_t(i)]);
    for (const auto& p : points) {
        const Point2 q = frame->toLocal(Point3(p[0].get<double>(), p[1].get<double>(), p[2].get<double>()));
        fj["entities"].push_back(Json{{"id", doc::allocate(nd, doc::IdKind::Entity)}, {"type", "point"}, {"x", q.x()}, {"y", q.y()}});
    }
    auto r = applyFeatureJson(nd, sketch, fj, i, true);
    if (!r) return r.error();
    nd = std::move(*r);
    return okStatus();
}

doc::Document SessionState::regenDocument() const {
    if (!connectionEditing_) return doc();
    const doc::Element& A = doc().active();
    const int i = A.indexOf(*connectionEditing_);
    if (i < 0) return doc();
    const int rollbackAt = A.rollback().kind == doc::Rollback::Kind::Start ? 0
                           : A.rollback().kind == doc::Rollback::Kind::After ? A.indexOf(A.rollback().feature) + 1
                                                                          : int(A.features().size());
    if (rollbackAt <= i) return doc();
    doc::Document nd = doc();
    doc::Element& E = nd.active();
    E.rollback() = i == 0 ? doc::Rollback{doc::Rollback::Kind::Start, {}} : doc::Rollback{doc::Rollback::Kind::After, E.features()[size_t(i - 1)]->id()};
    return nd;
}

namespace {

bool isPartsMode(const doc::Feature& f) {
    if (f.type() == doc::FeatureType::TabSlot) return true;
    const Json& d = f.pattern()->def();
    return d.contains("cut") && d["cut"] == "parts";
}

std::vector<std::pair<std::string, OwnedConnection>> publishedConnections(const doc::Element& el, const regen::PartResult& r) {
    std::vector<std::pair<std::string, OwnedConnection>> out;
    for (const auto& f : el.features()) {
        if (f->type() != doc::FeatureType::Connection && f->type() != doc::FeatureType::Hole && f->type() != doc::FeatureType::TabSlot) continue;
        OwnedConnection oc;
        oc.name = f->name();
        auto st = r.featureStatus.find(f->id());
        const Json* report = nullptr;
        if (r.final)
            if (auto it = r.final->connections.find(f->id()); it != r.final->connections.end()) report = &it->second;
        if (!isPartsMode(*f)) oc.kind = OwnedConnection::Kind::Remove;
        else if (st != r.featureStatus.end() &&
                 (st->second.status == regen::FeatureStatus::Suppressed || st->second.status == regen::FeatureStatus::RolledBack))
            oc.kind = OwnedConnection::Kind::Suppress;
        else if (report) {
            oc.kind = OwnedConnection::Kind::Report;
            oc.report = *report;
        } else oc.kind = OwnedConnection::Kind::Keep;
        out.emplace_back(f->id(), std::move(oc));
    }
    return out;
}

}

void SessionState::materializeConnections(doc::Document& nd, const std::vector<std::string>& connections) const {
    const doc::Element& A = nd.active();
    if (!A.isAssembly()) return;
    OwnedScope scope;
    scope.assembly = A.id();
    scope.title = [this](const std::string& t) { return libraryText(t); };
    scope.all = false;
    const std::string self = selfPath();
    const std::string aid = A.id();
    scope.owned = [aid, self](const doc::Feature& f) { return regen::ownedByAssembly(f, aid, true, self, self); };
    const int rollbackAt = A.rollback().kind == doc::Rollback::Kind::Start ? 0
                           : A.rollback().kind == doc::Rollback::Kind::After ? A.indexOf(A.rollback().feature) + 1
                                                                          : int(A.features().size());
    for (const auto& cid : connections) {
        OwnedConnection oc;
        const int i = A.indexOf(cid);
        const doc::FeaturePtr f = i >= 0 ? A.features()[size_t(i)] : nullptr;
        const bool owning =
            f && (f->type() == doc::FeatureType::Connection || f->type() == doc::FeatureType::Hole || f->type() == doc::FeatureType::TabSlot);
        if (!owning || !isPartsMode(*f)) {
            scope.connections.emplace_back(cid, oc);
            continue;
        }
        oc.name = f->name();
        if (f->suppressed() || i >= rollbackAt) {
            oc.kind = OwnedConnection::Kind::Suppress;
            scope.connections.emplace_back(cid, oc);
            continue;
        }
        if (f->type() == doc::FeatureType::Hole || f->type() == doc::FeatureType::TabSlot) {
            oc.kind = OwnedConnection::Kind::Keep;
            scope.connections.emplace_back(cid, oc);
            continue;
        }
        oc.kind = OwnedConnection::Kind::Keep;
        const Json& d = f->pattern()->def();
        const doc::SolutionCopy* copy = nd.solution(d["solution"].get<std::string>());
        int before = i - 1;
        auto st = stateOf(before < 0 ? StateRef::initial() : StateRef::after(A.features()[size_t(before)]->id()));
        while (!st && before >= 0 && A.features()[size_t(before)]->sketchData()) {
            --before;
            st = stateOf(before < 0 ? StateRef::initial() : StateRef::after(A.features()[size_t(before)]->id()));
        }
        if (copy && st && *st && solutions::checkDefinition(copy->definition)) {
            const Json tableMap = d.contains("tables") ? d["tables"] : Json::object();
            std::map<std::string, std::string> libraries;
            for (const auto& [k, v] : tableMap.items()) libraries[k] = v.get<std::string>();
            std::lock_guard<std::mutex> lock(packMu_);
            if (packState_ != *st) {
                packState_ = *st;
                packCache_ = regen::PackCache{};
            }
            packCache_.measure = true;
            const solutions::Definition def = solutions::parseDefinition(copy->definition);
            const auto tables = regen::connectionTables(nd, *copy, tableMap);
            std::vector<Json> perPoint;
            bool byAxes = false;
            bool sketchChanged = false;
            if (regen::isPointsSketch(def, d["inputs"])) {
                const std::string sid = d["inputs"][def.framePoint]["sketch"];
                const auto now = A.find(sid);
                const auto was = doc().active().find(sid);
                sketchChanged = now && was && doc::featureToJsonValue(*now) != doc::featureToJsonValue(*was);
            }
            if (auto pos = sketchChanged ? Result<std::vector<Json>>(Error("REGEN_INPUT_ERROR"))
                                         : regen::connectionPositions(A, **st, def, d["inputs"], &byAxes)) {
                perPoint = std::move(*pos);
            } else if (auto pts = documentSketchPoints(A, def, d["inputs"]); pts) {
                perPoint = regen::axisPositions(def, d["inputs"]);
                if (*pts)
                    for (const auto& p : **pts)
                        perPoint.push_back(regen::inputsAtPoint(def, perPoint.empty() ? d["inputs"] : regen::withoutAxis(def, d["inputs"]), p));
                else if (perPoint.empty())
                    perPoint.push_back(d["inputs"]);
            }
            regen::mergeCoincidentPositions(k_, **st, def, perPoint);
            std::vector<Json> reports;
            for (const auto& in : perPoint) {
                const regen::ConnectionPlan plan = regen::planConnection(k_, def, tables, in, d["choices"], **st, nullptr, &packCache_);
                if (plan.plan.error) break;
                reports.push_back(regen::connectionReport(plan, libraries, {}, st->get()));
                regen::mergeCoaxialOwned(k_, **st, reports.back());
            }
            if (!perPoint.empty() && reports.size() == perPoint.size()) {
                oc.kind = OwnedConnection::Kind::Report;
                oc.report = regen::mergePointReports(reports, byAxes ? "axes" : "points");
            }
        }
        scope.connections.emplace_back(cid, std::move(oc));
    }
    syncOwnedCuts(nd, scope);
}

void SessionState::syncOwnedCutsFromPublished() {
    if (!doc().active().isAssembly() || connectionEditing_) return;
    PartResultPtr r;
    {
        std::lock_guard lk(mu_);
        if (!published_ || published_->revision != revision_ || !published_->final) return;
        r = published_;
    }
    const doc::Element& A = doc().active();
    OwnedScope scope;
    scope.assembly = A.id();
    scope.title = [this](const std::string& t) { return libraryText(t); };
    const std::string self = selfPath();
    const std::string aid = A.id();
    scope.owned = [aid, self](const doc::Feature& f) { return regen::ownedByAssembly(f, aid, true, self, self); };
    scope.connections = publishedConnections(A, *r);
    doc::Document nd = doc();
    bool changed = syncOwnedCuts(nd, scope);
    if (r->assembly)
        changed = syncLibraryCuts(nd, A, *r->assembly, std::string(), std::string(), [](const Json& o) { return !o.contains("file"); }) || changed;
    if (!changed) return;
    undo_->replaceCurrentService(std::move(nd));
    documentChanged(ChangeReason::Service);
}

Status SessionState::writeLinkedOwnedCuts(const std::string& newPath, const std::optional<std::string>& oldPath) {
    namespace fs = std::filesystem;
    if (!doc().active().isAssembly()) return okStatus();
    PartResultPtr r;
    {
        std::lock_guard lk(mu_);
        if (!published_ || !published_->final) return okStatus();
        r = published_;
    }
    const std::string asmNew = absoluteU8(newPath), asmOld = oldPath ? absoluteU8(*oldPath) : std::string();
    const doc::Element& A = doc().active();
    const auto conns = publishedConnections(A, *r);
    std::set<std::string> files;
    for (const auto& [id, oc] : conns)
        if (oc.kind == OwnedConnection::Kind::Report)
            for (const auto& cut : oc.report["cuts"])
                if (cut.contains("owned"))
                    for (const auto& e : cut["owned"])
                        if (!e["file"].get<std::string>().empty()) files.insert(e["file"].get<std::string>());
    const std::string aid = A.id();
    auto ownedBy = [aid, asmNew, asmOld](const std::string& file) {
        return [aid, asmNew, asmOld, file](const doc::Feature& f) {
            return regen::ownedByAssembly(f, aid, false, file, asmNew) || (!asmOld.empty() && regen::ownedByAssembly(f, aid, false, file, asmOld));
        };
    };
    auto libraryOwned = [aid, asmNew, asmOld](const std::string& file) {
        return [aid, asmNew, asmOld, file](const Json& o) {
            if (!o.contains("file")) return false;
            const std::string p = regen::linkPath(regen::parentDir(file), o["file"].get<std::string>());
            return p == asmNew || (!asmOld.empty() && p == asmOld);
        };
    };
    if (r->assembly)
        for (const auto& e : r->assembly->instances)
            if (!e.file.empty() && !doc::isLibraryRef(e.file) && e.kind == "part") files.insert(e.file);
    for (const auto& [file, ld] : links_) {
        if (!ld.doc || doc::isLibraryRef(file) || isFolderLink(file)) continue;
        const auto owned = ownedBy(file);
        for (const auto& el : static_cast<const doc::Document*>(ld.doc)->elements())
            for (const auto& f : el.features())
                if (owned(*f)) files.insert(file);
    }
    std::optional<Error> failure;
    for (const auto& file : files) {
        auto it = links_.find(file);
        if (it == links_.end() || !it->second.doc) continue;
        doc::Document pd = *static_cast<const doc::Document*>(it->second.doc);
        OwnedScope scope;
        scope.assembly = aid;
        scope.title = [this](const std::string& t) { return libraryText(t); };
        scope.ownerFile = relativeU8(asmNew, regen::parentDir(file));
        scope.partKey = file;
        scope.owned = ownedBy(file);
        scope.connections = conns;
        bool changed = syncOwnedCuts(pd, scope);
        if (r->assembly) changed = syncLibraryCuts(pd, A, *r->assembly, file, scope.ownerFile, libraryOwned(file)) || changed;
        if (!changed) continue;
        if (auto s = exchange::writeFileAtomic(file, doc::serialize(pd)); !s) {
            if (!failure) failure = s.error();
            continue;
        }
        auto keep = std::make_shared<const doc::Document>(std::move(pd));
        it->second.doc = keep.get();
        it->second.keep = keep;
        it->second.error.reset();
        linkStats_[file] = statOf(file);
    }
    if (failure) return *failure;
    return okStatus();
}

Status SessionState::checkOwnedFeature(const std::string& id, bool deleting) const {
    const doc::FeaturePtr f = doc().active().find(id);
    if (!f || f->type() != doc::FeatureType::ConnectionCut || !f->pattern()) return okStatus();
    const Json& o = f->pattern()->def()["owner"];
    if (o.contains("detached")) return okStatus();
    if (deleting && !ownedCutAlive(doc(), *f)) return okStatus();
    if (o.contains("library")) return Error("API_OWNED_LIBRARY_CUT").with("id", id).with("name", o["name"].get<std::string>());
    return Error("API_OWNED_FEATURE").with("id", id).with("name", o["name"].get<std::string>());
}

}
