// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_sketch/host.h"

#include "api/errors.h"
#include "api_sketch/sketch_commands.h"
#include "api_sketch/sketch_feature.h"
#include "api/sketch_groups.h"
#include "api_sketch/sketch_ops.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/schema.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_measure.h"
#include "sketch/offset.h"
#include "regen/refs.h"
#include "regen/part_queries.h"
#include "regen/sheet_part.h"
#include "sketch/sketch.h"

#include <algorithm>
#include <mutex>

namespace construe::api_sketch {

namespace {

struct SketchThemeData : ThemeData {
    std::mutex mu;
    struct {
        regen::StatePtr state;
        Plane frame;
        std::shared_ptr<const std::vector<regen::BodyTarget>> targets;
    } bodyTargets;
    std::optional<sketch::SolvedState> drag;
};

SketchThemeData& themeData(Session& s) {
    return static_cast<SketchThemeData&>(ThemeHost(s).themeData("sketch", [] { return std::make_unique<SketchThemeData>(); }));
}

std::optional<sketch::SolvedState> dragState(Session& s) {
    if (!ThemeHost(s).dragging()) return std::nullopt;
    auto& d = themeData(s);
    std::lock_guard<std::mutex> lk(d.mu);
    return d.drag;
}

regen::StatePtr sketchRefsState(const kernel::Kernel& k, const doc::Feature& f, regen::StatePtr before) {
    const auto* s = f.sketchData();
    if (!before || !s || !s->plane.sheetFlat) return before;
    return regen::flatSketchInput(k, before);
}

constexpr size_t REGION_LIST_MAX = 20;

std::string measuredValueText(double v, bool angle, const expr::DocumentUnits& u) {
    expr::Quantity q{v, angle ? expr::ANGLE : expr::LENGTH};
    std::string t = expr::format(q, u, 6);
    const std::string deg = "°";
    if (t.size() >= deg.size() && t.compare(t.size() - deg.size(), deg.size(), deg) == 0) t = t.substr(0, t.size() - deg.size()) + " deg";
    return t;
}
Json weakItem(const sketch::Constraint& w, const SketchState& st, const std::function<std::string(double, bool)>& valueText) {
    Json item{{"type", w.type}, {"refs", w.refs}};
    if (w.branch && w.branch->kind == sketch::Branch::Kind::Angle)
        item["branch"] = Json{{"sign", w.branch->sign}, {"supplementary", w.branch->supplementary}};
    if (sketch::isDimensionType(w.type)) {
        const auto it = st.result.reference.find(w.id);
        item["value"] = valueText(it != st.result.reference.end() ? it->second : 0.0, sketch::isAngleDimension(w.type));
        item["driving"] = true;
    }
    return item;
}
Json weakItem(const sketch::Constraint& w, const SketchState& st, const expr::DocumentUnits& units) {
    return weakItem(w, st, [&](double v, bool angle) { return measuredValueText(v, angle, units); });
}
Json bindWeakBases(const Json& batch, const SketchState& st) {
    Json out = Json::array();
    std::map<std::string, std::string> temp;
    for (const auto& it : batch)
        for (const auto& r : it["refs"])
            if (const auto b = st.weakBases.find(r.get<std::string>()); b != st.weakBases.end() && !temp.count(b->first)) {
                const std::string tid = "t" + std::to_string(900001 + temp.size());
                temp[b->first] = tid;
                out.push_back(Json{{"id", tid}, {"type", "projected"}, {"source", b->second}, {"construction", true}});
            }
    for (Json it : batch) {
        for (auto& r : it["refs"])
            if (const auto m = temp.find(r.get<std::string>()); m != temp.end()) r = m->second;
        out.push_back(std::move(it));
    }
    return out;
}
bool sameConstraint(const sketch::Constraint& a, const sketch::Constraint& b) {
    if (a.type != b.type || a.refs.size() != b.refs.size()) return false;
    std::multiset<std::string> ra(a.refs.begin(), a.refs.end()), rb(b.refs.begin(), b.refs.end());
    return ra == rb;
}

Result<Plane> faceSketchFrame(const ThemeHost& host, const kernel::Kernel& k, const std::string& faceRef,
                              const regen::PartState* state) {
    const regen::PartState* v = state;
    std::shared_ptr<const regen::PartState> held;
    if (!v) {
        auto st = host.state(StateRef::final());
        if (!st || !*st) return apiError("API_STATE_UNAVAILABLE");
        held = *st;
        v = held.get();
    }
    std::vector<regen::Message> warnings;
    auto frame = regen::sketchPlaneOnFace(faceRef, *v, k, warnings);
    if (!frame) return badArg("face");
    return *frame;
}

}

SketchHost::SketchHost(Session& s) : ctx_(ThemeHost(s).editContext().sketch), k_(ThemeHost(s).kernel()), session_(s), host_(s) {}

const doc::Document& SketchHost::doc() const {
    held_.push_back(host_.document());
    return *held_.back();
}

Status SketchHost::checkNoDrag() const {
    return host_.checkNoDrag();
}

Status SketchHost::commit(doc::Document nd, const std::string& labelKey, std::vector<std::string> touchedSketches,
                          const std::string& subject, bool changed, const std::string& labelName) {
    CommitOptions o;
    o.subject = subject;
    o.labelName = labelName;
    o.touchedSketches = std::move(touchedSketches);
    o.changed = changed;
    return host_.commit(std::move(nd), labelKey, o);
}

PartResultPtr SketchHost::regenResult() const {
    return host_.result();
}

Result<SketchState> SketchHost::sketchState(const std::string& featureId) const {
    return host_.sketchState(featureId);
}

std::string SketchHost::selfPath() const {
    return host_.selfPath();
}

void SketchHost::setDragState(Session& s, std::optional<sketch::SolvedState> state) {
    auto& d = themeData(s);
    std::lock_guard<std::mutex> lk(d.mu);
    d.drag = std::move(state);
}

Result<std::string> SketchHost::createSketch(const Json& plane, const std::vector<Json>& aux) {
    if (auto s = checkNoDrag(); !s) return s.error();
    const doc::Element& a = doc().active();
    if (a.isBody() || a.isDrawing() || a.isSpecification()) return notPart(a.id());
    auto r = insertSketchFeature(doc(), plane, aux);
    if (!r) return r.error();
    const std::string id = r->second;
    doc::Document nd = std::move(r->first);
    auto made = inGroup<std::string>("undo.createSketch", [&]() -> Result<std::string> {
        if (auto s = commit(std::move(nd), "undo.createSketch", {id}, id); !s) return s.error();
        if (host_.editContext().sketch)
            if (auto s = host_.closeSketch(); !s) return s.error();
        if (auto s = host_.openSketch(id); !s) return s.error();
        if (auto s = commit(doc::Document(doc()), "undo.createSketch", {}, id, true); !s) return s.error();
        return id;
    });
    if (made) ctx_ = id;
    return made;
}

Result<std::map<std::string, std::string>> SketchHost::sketchAdd(const Json& items) {
    if (!ctx_) return apiError("API_NO_SKETCH_CONTEXT");
    if (auto s = checkNoDrag(); !s) return s.error();
    doc::Document nd = doc();
    auto added = sketchAddItems(nd, *ctx_, items, [this](const doc::Document& d, const doc::Feature& f, sketch::SketchData sd) {
        return withProjections(d, f, std::move(sd));
    });
    if (!added) return added.error();
    for (const auto& c : added->data.constraints)
        if (c.name && expr::isReservedName(*c.name)) return Error("EXPR_RESERVED_NAME").with("name", *c.name);
    auto r = withSketch(nd, *ctx_, added->data);
    if (!r) return r.error();
    if (auto s = applyDimensionNames(*r, *ctx_, *doc().active().find(*ctx_)->sketchData(), added->data); !s) return s.error();
    if (auto s = commit(std::move(*r), "undo.sketchAdd", {*ctx_}, *ctx_); !s) return s.error();
    return added->response;
}

Result<SketchState> SketchHost::sketchAddPreview(const Json& items) const {
    if (!ctx_) return apiError("API_NO_SKETCH_CONTEXT");
    if (auto s = checkNoDrag(); !s) return s.error();
    doc::Document nd = doc();
    auto added = sketchAddItems(nd, *ctx_, items, [this](const doc::Document& d, const doc::Feature& f, sketch::SketchData sd) {
        return withProjections(d, f, std::move(sd));
    });
    if (!added) return added.error();
    auto r = withSketch(nd, *ctx_, added->data);
    if (!r) return r.error();
    const int idx = r->active().indexOf(*ctx_);
    if (idx < 0) return notFound(*ctx_);
    const doc::Feature& f = *r->active().features()[size_t(idx)];
    auto frame = sketchFrame(f);
    if (!frame) return frame.error();
    SketchState st;
    st.revision = host_.revision();
    st.frame = *frame;
    const sketch::SketchData sd = withProjections(*r, f).value_or(*f.sketchData());
    const auto values = regen::dimensionValues(sd, sketchVariables(*r, f.id()), regen::documentUnits(*r),
                                               "/elements/" + std::to_string(r->activeIndex()) + "/features/" + std::to_string(idx));
    sketch::SketchData placed = sd;
    if (const sketch::SketchResult held = sketch::solveHeld(sd, values);
        held.status == sketch::SketchStatus::UnderConstrained || held.status == sketch::SketchStatus::FullyConstrained ||
        held.status == sketch::SketchStatus::OverConstrainedRedundant)
        placed = sketch::applySolution(sd, held.state);
    st.result = sketch::solveKeeping(placed, values);
    st.projections = sd.projections;
    return st;
}

Status SketchHost::sketchUpdate(const Json& changes) {
    if (!ctx_) return apiError("API_NO_SKETCH_CONTEXT");
    if (auto s = checkNoDrag(); !s) return s;
    const doc::Document& d = doc();
    const doc::FeaturePtr f = d.active().find(*ctx_);
    const auto base = withProjections(d, *f);
    auto sd = sketchApplyUpdate(d, *ctx_, changes, base ? &*base : nullptr);
    if (!sd) return sd.error();
    restoreYielded(d, *f, *f->sketchData(), *sd);
    auto r = withSketch(d, *ctx_, *sd);
    if (!r) return r.error();
    if (auto s = applyDimensionNames(*r, *ctx_, *f->sketchData(), *sd); !s) return s;
    return commit(std::move(*r), "undo.sketchUpdate", {*ctx_}, *ctx_);
}

Status SketchHost::applyDimensionNames(doc::Document& nd, const std::string& sketchId, const sketch::SketchData& before,
                                    const sketch::SketchData& after) const {
    std::map<std::string, std::string> renamed;
    for (const auto& c : after.constraints) {
        if (!c.name) continue;
        const sketch::Constraint* old = before.findConstraint(c.id);
        const bool changed = !old || old->name != c.name;
        if (!changed) continue;
        for (const auto& v : nd.variables())
            if (v.name == *c.name) return Error("DOC_DUPLICATE_NAME").with("name", *c.name);
        for (const auto& fp : nd.active().features())
            if (const auto* s = fp->sketchData())
                for (const auto& k : s->constraints)
                    if (k.name == c.name && !(fp->id() == sketchId && k.id == c.id)) return Error("DOC_DUPLICATE_NAME").with("name", *c.name);
        if (old && old->name) renamed[*old->name] = *c.name;
    }
    if (renamed.empty()) return okStatus();
    const auto fn = [&](const std::string& n) -> std::optional<std::string> {
        auto it = renamed.find(n);
        return it == renamed.end() ? std::nullopt : std::optional<std::string>(it->second);
    };
    for (auto& fp : nd.active().features()) {
        auto copy = std::make_shared<doc::Feature>(*fp);
        bool changed = false;
        doc::forEachExpression(*copy, [&](std::string& t, doc::ExprDim, bool) {
            std::string x = expr::renameReferences(t, fn);
            if (x != t) t = std::move(x), changed = true;
        });
        if (changed) fp = copy;
    }
    return okStatus();
}

Result<std::vector<std::string>> SketchHost::fullyDefineWith(const FullyDefineLayout& layout,
                                                          const std::function<std::string(double, bool)>& valueText, bool splines) {
    if (!ctx_) return apiError("API_NO_SKETCH_CONTEXT");
    if (auto s = checkNoDrag(); !s) return s.error();
    auto st = sketchState(*ctx_);
    if (!st) return st.error();
    if (st->weak.empty()) return std::vector<std::string>{};
    const doc::Document& d = doc();
    const auto f = d.active().find(*ctx_);
    sketch::SketchData base = withProjections(d, *f).value_or(*f->sketchData());
    sketchops::addWeakBaseEntities(base, *st);
    std::set<std::string> splineRefs;
    if (!splines)
        for (const auto& e : base.entities)
            if (sketch::isSplineType(e.type)) {
                splineRefs.insert(e.id);
                splineRefs.insert(e.poles.begin(), e.poles.end());
            }
    std::vector<Json> items;
    for (const auto& w : st->weak)
        if (!st->weakAuxiliary.count(w.id) && std::none_of(w.refs.begin(), w.refs.end(), [&](const std::string& r) { return splineRefs.count(r) > 0; }))
            items.push_back(weakItem(w, *st, valueText));
    if (items.empty()) return std::vector<std::string>{};
    std::vector<sketch::Constraint> dims;
    std::vector<size_t> dimItem;
    for (size_t i = 0; i < items.size(); ++i)
        if (items[i].contains("value")) {
            Json withId = items[i];
            withId["id"] = "c" + std::to_string(d.counters().constraint + 2000000 + i);
            dims.push_back(doc::constraintFromJson(withId));
            dimItem.push_back(i);
        }
    const auto labels = sketchops::layoutDimensionLabels(base, st->result.state, dims, layout);
    for (size_t k = 0; k < dims.size(); ++k)
        if (const auto off = sketchops::labelOffsetFor(base, st->result.state, dims[k], labels[k]))
            items[dimItem[k]]["labelOffset"] = Json::array({(*off)[0], (*off)[1]});
    Json batch = Json::array();
    for (size_t i = 0; i < items.size(); ++i) {
        items[i]["id"] = "t" + std::to_string(i + 1);
        batch.push_back(items[i]);
    }
    const Json bound = bindWeakBases(batch, *st);
    auto added = inGroup<std::map<std::string, std::string>>("undo.group.fullyDefine", [&] { return sketchAdd(bound); });
    if (!added) return added.error();
    std::vector<std::string> ids;
    for (const auto& [tmp, id] : *added)
        if (std::stoll(tmp.substr(1)) < 900001) ids.push_back(id);
    std::sort(ids.begin(), ids.end(), [](const std::string& a, const std::string& b) { return compareIds(a, b) < 0; });
    return ids;
}

void SketchHost::restoreYielded(const doc::Document& d, const doc::Feature& f, const sketch::SketchData& old,
                             sketch::SketchData& sd) const {
    std::vector<sketch::Constraint> back;
    for (const auto& c : old.constraints) {
        if (c.yielded.empty()) continue;
        sketch::Constraint* now = nullptr;
        for (auto& k : sd.constraints)
            if (k.id == c.id) now = &k;
        const bool stopped = now && sketch::isDimensionType(c.type) && c.driving.value_or(true) && !now->driving.value_or(true);
        if (now && !stopped) continue;
        back.insert(back.end(), c.yielded.begin(), c.yielded.end());
        if (now) now->yielded.clear();
    }
    if (back.empty()) return;
    const int idx = d.active().indexOf(f.id());
    const auto vars = sketchVariables(d, f.id());
    const auto units = regen::documentUnits(d);
    const std::string path = "/elements/" + std::to_string(d.activeIndex()) + "/features/" + std::to_string(idx);
    auto solveData = [&](const sketch::SketchData& x) {
        const sketch::SketchData full = withProjections(d, f, x).value_or(x);
        return sketch::solve(full, regen::dimensionValues(full, vars, units, path));
    };
    sketch::SketchStatus status = solveData(sd).status;
    for (sketch::Constraint y : back) {
        y.automatic = true;
        y.yielded.clear();
        if (sd.findConstraint(y.id)) continue;
        bool refsOk = true;
        for (const auto& r : y.refs) refsOk = refsOk && (r == "origin" || sd.findEntity(r));
        if (!refsOk) continue;
        if (std::any_of(sd.constraints.begin(), sd.constraints.end(), [&](const sketch::Constraint& c) { return sameConstraint(c, y); }))
            continue;
        sketch::SketchData trial = sd;
        trial.constraints.push_back(y);
        const sketch::SketchResult r = solveData(trial);
        bool troubled = std::find(r.redundant.begin(), r.redundant.end(), y.id) != r.redundant.end();
        for (const auto& g : r.conflicts) troubled = troubled || std::find(g.ids.begin(), g.ids.end(), y.id) != g.ids.end();
        if (r.status == sketch::SketchStatus::NotConverged && status != sketch::SketchStatus::NotConverged) troubled = true;
        if (r.status == sketch::SketchStatus::Error && status != sketch::SketchStatus::Error) troubled = true;
        if (troubled) continue;
        sd = std::move(trial);
        status = r.status;
    }
}

Status SketchHost::sketchDelete(const std::vector<std::string>& ids) {
    if (!ctx_) return apiError("API_NO_SKETCH_CONTEXT");
    if (auto s = checkNoDrag(); !s) return s;
    const doc::Document& d = doc();
    const int idx = d.active().indexOf(*ctx_);
    const doc::Feature& f = *d.active().features()[idx];
    const sketch::SketchData& old = *f.sketchData();
    for (const auto& id : ids)
        if (id != "origin" && !old.findEntity(id) && !old.findConstraint(id) && !old.findGroup(id)) return notFound(id);
    auto [withoutGroups, restIds] = deleteGroupsOf(old, ids);
    std::vector<std::string> rest;
    for (const auto& id : restIds)
        if (id == "origin" || withoutGroups.findEntity(id) || withoutGroups.findConstraint(id)) rest.push_back(id);
    doc::Document nd = d;
    auto sd = sketchApplyDelete(withoutGroups, rest);
    if (!sd) return sd.error();
    if (auto wp = withProjections(d, f, *sd)) *sd = std::move(*wp);
    *sd = reconcileGroups(std::move(*sd), regen::documentUnits(d), regen::documentVariables(d).env(),
                          [&](bool entity) { return doc::allocate(nd, entity ? doc::IdKind::Entity : doc::IdKind::Constraint); });
    restoreYielded(d, f, old, *sd);
    auto r = withSketch(nd, *ctx_, *sd);
    if (!r) return r.error();
    return commit(std::move(*r), "undo.sketchDelete", {*ctx_}, *ctx_);
}

Result<std::vector<Point2>> SketchHost::sketchPointMotions(const std::string& pointId) const {
    if (!ctx_) return apiError("API_NO_SKETCH_CONTEXT");
    const doc::Document& d = doc();
    const auto* sd = d.active().find(*ctx_)->sketchData();
    if (pointId != "origin" && !sd->findEntity(pointId)) return notFound(pointId);
    auto st = sketchState(*ctx_);
    if (!st) return st.error();
    const int idx = d.active().indexOf(*ctx_);
    const auto values = regen::dimensionValues(*sd, sketchVariables(d, *ctx_), regen::documentUnits(d),
                                               "/elements/" + std::to_string(d.activeIndex()) + "/features/" + std::to_string(idx));
    sketch::SketchData data = *sd;
    data.projections = st->projections;
    return sketch::pointMotions(data, values, dragState(session_) ? *dragState(session_) : st->result.state, pointId);
}

Status SketchHost::setSketchGridStep(double stepMm) {
    if (auto s = checkNoDrag(); !s) return s;
    if (!(stepMm > 0) || !std::isfinite(stepMm)) return badArg("sketchGrid.step");
    doc::Document nd = doc();
    if (nd.sketchGridStep().value_or(doc::SKETCH_GRID_DEFAULT_MM) == stepMm) return okStatus();
    nd.sketchGridStep() = stepMm;
    return commit(std::move(nd), "undo.setSketchGrid");
}

expr::VariableTable SketchHost::sketchVariables(const doc::Document& d, const std::string& featureId) const {
    const PartResultPtr last = regenResult();
    return regen::variablesBefore(d, featureId, regen::documentVariables(d), last.get());
}

std::optional<sketch::SketchData> SketchHost::withProjections(const doc::Document& d, const doc::Feature& f) const {
    return withProjections(d, f, *f.sketchData());
}

std::optional<sketch::SketchData> SketchHost::withProjections(const doc::Document& d, const doc::Feature& f,
                                                           sketch::SketchData sd) const {
    if (sketch::hasFormulaCurves(sd)) {
        int64_t next = d.counters().entity + 1000000;
        refreshFormulas(d, f, sd, sketchVariables(d, f.id()), [&next] { return "e" + std::to_string(next++); });
    }
    const bool needed = std::any_of(sd.entities.begin(), sd.entities.end(),
                                    [](const sketch::Entity& e) { return e.type == sketch::EntityType::Projected; });
    if (!needed) return sd;
    PartResultPtr pr = regenResult();
    const int idx = d.active().indexOf(f.id());
    regen::StatePtr before;
    if (pr && idx == 0) before = pr->initial;
    else if (pr && idx > 0) {
        auto a = pr->after.find(d.active().features()[idx - 1]->id());
        if (a != pr->after.end()) before = a->second;
    }
    before = sketchRefsState(k_, f, before);
    auto frame = sketchFrame(f);
    if (!frame) return std::nullopt;
    if (!before) {
        const bool axesOnly = std::all_of(sd.entities.begin(), sd.entities.end(), [](const sketch::Entity& e) {
            return e.type != sketch::EntityType::Projected || e.source == "sketch:x" || e.source == "sketch:y";
        });
        if (!axesOnly) return std::nullopt;
        before = std::make_shared<regen::PartState>();
    }
    sd.projections = regen::resolveProjections(sd, *frame, *before, k_).projections;
    return sd;
}

regen::StatePtr SketchHost::sketchBeforeState(int idx) const {
    const doc::Document& d = doc();
    PartResultPtr pr = regenResult();
    if (!pr || idx < 0) return nullptr;
    const doc::Feature& f = *d.active().features()[size_t(idx)];
    if (idx == 0) return sketchRefsState(k_, f, pr->initial);
    auto a = pr->after.find(d.active().features()[idx - 1]->id());
    return a != pr->after.end() ? sketchRefsState(k_, f, a->second) : nullptr;
}

Result<std::shared_ptr<const std::vector<regen::BodyTarget>>> SketchHost::sketchBodyTargets(const std::string& sketchId) const {
    const doc::Document& d = doc();
    const int idx = d.active().indexOf(sketchId);
    if (idx < 0) return notFound(sketchId);
    const doc::Feature& f = *d.active().features()[idx];
    if (!f.sketchData()) return Error("API_NOT_SKETCH").with("id", sketchId);
    const regen::StatePtr before = sketchBeforeState(idx);
    auto frame = sketchFrame(f);
    if (!frame) return frame.error();
    if (!before) return std::make_shared<const std::vector<regen::BodyTarget>>();
    auto& data = themeData(session_);
    std::lock_guard<std::mutex> lk(data.mu);
    auto& c = data.bodyTargets;
    if (c.targets && c.state == before && c.frame.origin == frame->origin && c.frame.x == frame->x && c.frame.y == frame->y)
        return c.targets;
    c.state = before;
    c.frame = *frame;
    c.targets = std::make_shared<const std::vector<regen::BodyTarget>>(regen::bodyTargets(*frame, *before, k_));
    return c.targets;
}

Result<std::vector<std::optional<sketch::Projection>>> SketchHost::projectionPreview(const std::string& sketchId,
                                                                                  const std::vector<std::string>& sources) const {
    const doc::Document& d = doc();
    const int idx = d.active().indexOf(sketchId);
    if (idx < 0) return notFound(sketchId);
    const doc::Feature& f = *d.active().features()[idx];
    if (!f.sketchData()) return Error("API_NOT_SKETCH").with("id", sketchId);
    sketch::SketchData sd = *f.sketchData();
    for (size_t i = 0; i < sources.size(); ++i) {
        sketch::Entity e;
        e.id = "~preview" + std::to_string(i + 1);
        e.type = sketch::EntityType::Projected;
        e.source = sources[i];
        e.construction = true;
        sd.entities.push_back(e);
    }
    auto withP = withProjections(d, f, sd);
    if (!withP) return Error("API_STATE_UNAVAILABLE");
    std::vector<std::optional<sketch::Projection>> out;
    for (size_t i = 0; i < sources.size(); ++i) {
        const auto it = withP->projections.find("~preview" + std::to_string(i + 1));
        out.push_back(it != withP->projections.end() ? std::optional<sketch::Projection>(it->second) : std::nullopt);
    }
    return out;
}

Result<std::vector<std::string>> SketchHost::sketchEdgeContour(const std::string& sketchId, const std::string& edge) const {
    const doc::Document& d = doc();
    const int idx = d.active().indexOf(sketchId);
    if (idx < 0) return notFound(sketchId);
    const doc::Feature& f = *d.active().features()[idx];
    if (!f.sketchData()) return Error("API_NOT_SKETCH").with("id", sketchId);
    PartResultPtr pr = regenResult();
    regen::StatePtr before;
    if (pr && idx == 0) before = pr->initial;
    else if (pr && idx > 0) {
        auto a = pr->after.find(d.active().features()[idx - 1]->id());
        if (a != pr->after.end()) before = a->second;
    }
    before = sketchRefsState(k_, f, before);
    if (!before) return Error("API_STATE_UNAVAILABLE");
    std::vector<std::string> names;
    for (const auto& ee : before->names.edges)
        if (!ee.full.empty() && std::find(names.begin(), names.end(), ee.full) == names.end()) names.push_back(ee.full);
    if (std::find(names.begin(), names.end(), edge) == names.end()) names.push_back(edge);
    sketch::SketchData sd = *f.sketchData();
    for (size_t i = 0; i < names.size(); ++i) {
        sketch::Entity e;
        e.id = "~edge" + std::to_string(i + 1);
        e.type = sketch::EntityType::Projected;
        e.source = names[i];
        e.construction = true;
        sd.entities.push_back(e);
    }
    auto withP = withProjections(d, f, sd);
    if (!withP) return Error("API_STATE_UNAVAILABLE");
    std::vector<std::pair<std::string, sketch::Projection>> curves;
    for (size_t i = 0; i < names.size(); ++i)
        if (const auto it = withP->projections.find("~edge" + std::to_string(i + 1)); it != withP->projections.end())
            curves.push_back({names[i], it->second});
    return sketch::edgeContour(curves, edge);
}

Result<std::vector<std::string>> SketchHost::sketchFaceEdges(const std::string& sketchId, const std::string& face) const {
    const doc::Document& d = doc();
    const int idx = d.active().indexOf(sketchId);
    if (idx < 0) return notFound(sketchId);
    if (!d.active().features()[idx]->sketchData()) return Error("API_NOT_SKETCH").with("id", sketchId);
    const regen::StatePtr before = sketchBeforeState(idx);
    if (!before) return Error("API_STATE_UNAVAILABLE");
    const auto rr = naming::resolve(face, naming::EntityKind::Face, before->names);
    if (rr.status == naming::ResolveStatus::Lost || rr.entities.size() != 1) return notFound(face);
    const int fi = rr.entities.front().index;
    const auto& fe = before->names.faces.at(size_t(fi));
    if (kernel::geometry(k_).faceSurface(before->bodies.at(size_t(fe.body)).shape, fe.face).kind != kernel::SurfaceInfo::Kind::Plane) return badArg("face");
    std::vector<std::string> out;
    for (const auto& ee : before->names.edges)
        if ((ee.f1 == fi || ee.f2 == fi) && !ee.full.empty() && std::find(out.begin(), out.end(), ee.full) == out.end())
            out.push_back(ee.full);
    return out;
}

Result<RegionMesh> SketchHost::regionMesh(const std::string& sketchFeatureId, const std::string& regionId,
                                       double chordTol) const {
    auto st = sketchState(sketchFeatureId);
    if (!st) return st.error();
    if (!(chordTol >= sketch::REGION_MIN_CHORD && chordTol <= sketch::REGION_MAX_CHORD))
        return badArg("chordTol").with("actual", chordTol);
    const sketch::Region* r = st->result.profiles.find(regionId);
    if (!r) {
        std::vector<std::string> ids;
        for (const auto& x : st->result.profiles.regions)
            if (ids.size() < REGION_LIST_MAX) ids.push_back(x.regionId);
        return notFound(regionId).with("kind", std::string("region")).with("ids", ids).with("total", double(st->result.profiles.regions.size()));
    }
    const sketch::RegionTriangles t = sketch::triangulateRegion(*r, chordTol);
    return RegionMesh{regionId, t.vertices, t.triangles, r->interiorPoint};
}

Result<sketch::TrimPlan> SketchHost::sketchTrimPreview(const std::string& curve, const Point2& pick) const {
    if (!ctx_) return apiError("API_NO_SKETCH_CONTEXT");
    const doc::Feature& cf = *doc().active().find(*ctx_);
    const sketch::SketchData sd = withProjections(doc(), cf).value_or(*cf.sketchData());
    const auto* e = sd.findEntity(curve);
    if (!e) return notFound(curve);
    if (e->type != sketch::EntityType::Line && e->type != sketch::EntityType::Circle && e->type != sketch::EntityType::Arc &&
        !sketch::isEllipseType(e->type) && !sketch::isSplineType(e->type))
        return invalidItems(curve, "not a curve");
    return sketch::trimPlan(sd, curve, pick);
}

Result<Plane> SketchHost::sketchFrame(const doc::Feature& f) const {
    const auto* s = f.sketchData();
    if (s->plane.frame && !s->plane.sheetFlat) {
        if (auto p = regen::planeFromFrame(*s->plane.frame)) return *p;
        return Error("API_STATE_UNAVAILABLE").with("detail", std::string("plane"));
    }
    if (!s->plane.onFace() && !s->plane.onFeature() && !s->plane.onCsys() && !s->plane.sheetFlat) {
        if (auto p = sketch::datumPlane(s->plane.datum)) return *p;
        return Error("API_STATE_UNAVAILABLE").with("detail", std::string("plane"));
    }
    PartResultPtr pr = regenResult();
    if (pr) {
        const auto& el = doc().active();
        const int idx = el.indexOf(f.id());
        regen::StatePtr before;
        if (idx == 0) before = pr->initial;
        else if (idx > 0) {
            auto a = pr->after.find(el.features()[idx - 1]->id());
            if (a != pr->after.end()) before = a->second;
        }
        if (before) {
            if (s->plane.sheetFlat) {
                if (before->sheet && before->sheet->model && !before->sheet->body.empty())
                    if (auto p = regen::flatSketchFrame(*before->sheet->model, s->plane.frame)) return *p;
            } else if (s->plane.onCsys()) {
                auto it = before->csys.find(s->plane.csys);
                if (it != before->csys.end()) return regen::csysPlane(it->second, s->plane.csysPlane);
            } else if (s->plane.onFeature()) {
                auto it = before->planes.find(s->plane.feature);
                if (it != before->planes.end()) return it->second;
            } else {
                std::vector<regen::Message> warnings;
                if (auto pl = regen::sketchPlaneOnFace(s->plane.face, *before, k_, warnings)) return *pl;
            }
        }
    }
    if (pr && pr->final) {
        auto it = pr->final->sketches.find(f.id());
        if (it != pr->final->sketches.end()) return it->second.frame;
        auto a = pr->after.find(f.id());
        if (a != pr->after.end() && a->second) {
            auto jt = a->second->sketches.find(f.id());
            if (jt != a->second->sketches.end()) return jt->second.frame;
        }
    }
    return Error("API_STATE_UNAVAILABLE").with("detail", std::string("sketch frame not computed"));
}

std::map<std::string, std::string> SketchHost::addWeakBases(const doc::Document& d, const doc::Feature& f, sketch::SketchData& sd,
                                                         sketch::SolvedState& st) const {
    std::map<std::string, std::string> out;
    std::set<std::string> have;
    for (const auto& e : sd.entities)
        if (e.type == sketch::EntityType::Projected) have.insert(e.source);
    int64_t next = d.counters().entity + 3000000;
    for (const char* src : {"sketch:x", "sketch:y"}) {
        if (have.count(src)) continue;
        const bool x = std::string(src) == "sketch:x";
        sketch::Entity e;
        e.id = "e" + std::to_string(next++);
        e.type = sketch::EntityType::Projected;
        e.source = src;
        e.construction = true;
        sketch::Projection g;
        g.kind = sketch::Projection::Kind::Line;
        g.x1 = x ? -sketch::SKETCH_AXIS_HALF : 0, g.y1 = x ? 0 : -sketch::SKETCH_AXIS_HALF;
        g.x2 = x ? sketch::SKETCH_AXIS_HALF : 0, g.y2 = x ? 0 : sketch::SKETCH_AXIS_HALF;
        sd.projections[e.id] = g;
        out[e.id] = src;
        sd.entities.push_back(std::move(e));
    }
    const regen::StatePtr before = sketchBeforeState(d.active().indexOf(f.id()));
    if (!before || before->bodies.empty()) return out;
    const auto frame = sketchFrame(f);
    if (!frame) return out;
    for (const auto& t : regen::inPlaneVertexTargets(*frame, *before, k_)) {
        if (have.count(t.source) || t.geometry.kind != sketch::Projection::Kind::Point) continue;
        sketch::Entity e;
        e.id = "e" + std::to_string(next++);
        e.type = sketch::EntityType::Projected;
        e.source = t.source;
        e.construction = true;
        sd.projections[e.id] = t.geometry;
        st.points[e.id] = Point2(t.geometry.px, t.geometry.py);
        out[e.id] = t.source;
        sd.entities.push_back(std::move(e));
    }
    return out;
}

bool SketchHost::refreshFormulas(const doc::Document& d, const doc::Feature& f, sketch::SketchData& sd, const expr::VariableTable& vars,
                              std::function<std::string()> newId, std::function<bool(const std::string&)> issued) const {
    if (!sketch::hasFormulaCurves(sd)) return false;
    regen::StatePtr before;
    if (PartResultPtr pr = regenResult()) {
        const int idx = d.active().indexOf(f.id());
        if (idx == 0) before = pr->initial;
        else if (idx > 0)
            if (auto a = pr->after.find(d.active().features()[size_t(idx) - 1]->id()); a != pr->after.end()) before = a->second;
    }
    if (!before) before = std::make_shared<regen::PartState>();
    Plane frame;
    if (auto fr = sketchFrame(f)) frame = *fr;
    sketch::FormulaContext ctx = regen::formulaContext(*before, frame, vars, regen::documentUnits(d));
    ctx.newId = std::move(newId);
    ctx.issued = std::move(issued);
    return sketch::refreshFormulaCurves(sd, ctx).changed;
}

Result<ExpressionCheck> SketchHost::checkExpression(const std::string& text, std::optional<expr::Dim> expected) const {
    const auto units = regen::documentUnits(doc());
    const PartResultPtr last = regenResult();
    auto vars = regen::variablesBefore(doc(), ctx_ ? *ctx_ : std::string(), regen::documentVariables(doc(), &host_.links(), selfPath()), last.get());
    if (ctx_)
        if (const auto f = doc().active().find(*ctx_); f && f->sketchData())
            regen::appendDimensionNames(vars, regen::evaluateDimensions(*f->sketchData(), vars, units, "").named);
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

expr::DocumentUnits SketchHost::units() const { return regen::documentUnits(doc()); }

Result<std::string> SketchHost::placeFacePoint(const std::optional<std::string>& sketchId, const std::string& faceRef,
                                            const std::array<double, 3>& at) {
    if (auto s = checkNoDrag(); !s) return s.error();
    const Json pt = Json::array({at[0], at[1], at[2]});
    if (!sketchId) {
        doc::Document nd = doc();
        auto fr = faceSketchFrame(host_, k_, faceRef, nullptr);
        if (!fr) return fr.error();
        const std::string sid0 = doc::allocate(nd, doc::IdKind::Feature);
        Json sj = Json::object();
        sj["id"] = sid0;
        sj["type"] = "sketch";
        sj["name"] = doc::defaultFeatureName(nd.active(), doc::FeatureType::Sketch, std::string());
        sj["suppressed"] = false;
        sj["plane"] = Json{{"face", faceRef}};
        const Point2 q0 = fr->toLocal(Point3(at[0], at[1], at[2]));
        sj["entities"] = Json::array({Json{{"id", doc::allocate(nd, doc::IdKind::Entity)}, {"type", "point"}, {"x", q0.x()}, {"y", q0.y()}}});
        sj["constraints"] = Json::array();
        auto put = applyFeatureJson(nd, sid0, sj, insertionIndex(nd.active()), false);
        if (!put) return put.error();
        nd = std::move(*put);
        if (nd.active().rollback().kind != doc::Rollback::Kind::End) nd.active().rollback() = {doc::Rollback::Kind::After, sid0};
        Result<std::string> sid = sid0;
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
    else if (!face.empty()) frame = faceSketchFrame(host_, k_, face, nullptr);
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

}
