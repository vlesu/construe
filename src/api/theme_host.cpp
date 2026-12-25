// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api/theme_host.h"

#include "api/session.h"
#include "api/session_state.h"

#include "api/body_mesh.h"
#include "api/element_record.h"
#include "api/feature_commands.h"
#include "api/sections.h"
#include "api/output_path.h"
#include "solutions/solutions.h"

#include <algorithm>
#include <mutex>
#include <utility>

namespace construe::api {

namespace {

std::mutex& hooksMutex() {
    static std::mutex mu;
    return mu;
}

std::vector<ThemeHooks>& hooksList() {
    static std::vector<ThemeHooks> list;
    return list;
}

struct AreaHooks {
    MateUpdateHook mateUpdate;
};

AreaHooks& areaHooks() {
    static AreaHooks hooks;
    return hooks;
}

template <class F>
F areaHook(F AreaHooks::*member) {
    std::lock_guard lk(hooksMutex());
    return areaHooks().*member;
}

}

ThemeData::~ThemeData() = default;

void ThemeData::sessionClosing() {}

void registerThemeHooks(ThemeHooks hooks) {
    std::lock_guard lk(hooksMutex());
    auto& list = hooksList();
    for (auto& h : list)
        if (h.theme == hooks.theme) {
            h = std::move(hooks);
            return;
        }
    list.push_back(std::move(hooks));
}

void unregisterThemeHooks(const std::string& theme) {
    std::lock_guard lk(hooksMutex());
    auto& list = hooksList();
    std::erase_if(list, [&](const ThemeHooks& h) { return h.theme == theme; });
}

namespace {

std::mutex& weldMutex() {
    static std::mutex mu;
    return mu;
}

WeldHooks& weldHooksStore() {
    static WeldHooks hooks;
    return hooks;
}

WeldHooks weldHooks() {
    std::lock_guard lk(weldMutex());
    return weldHooksStore();
}

}

void registerWeldHooks(WeldHooks hooks) {
    std::lock_guard lk(weldMutex());
    weldHooksStore() = std::move(hooks);
}

void unregisterWeldHooks() {
    std::lock_guard lk(weldMutex());
    weldHooksStore() = {};
}

std::vector<ThemeHooks> themeHooks() {
    std::lock_guard lk(hooksMutex());
    return hooksList();
}

void registerMateUpdateHook(MateUpdateHook hook) {
    std::lock_guard lk(hooksMutex());
    areaHooks().mateUpdate = std::move(hook);
}

Status SessionState::mateUpdateHook(const std::string& id, const Json& def) {
    const auto hook = areaHook(&AreaHooks::mateUpdate);
    if (!hook || !owner_) return Error("API_STATE_UNAVAILABLE");
    return hook(*owner_, id, def);
}

void SessionState::runSyncHooks(SyncPoint at) {
    if (!owner_) return;
    for (const auto& h : themeHooks())
        if (h.sync) h.sync(*owner_, at);
}

bool SessionState::runBeforePublishHooks(const doc::Document& d, const regen::PartResult& r, const std::string& self,
                                         const Cancel* c) {
    if (!owner_) return true;
    for (const auto& h : themeHooks())
        if (h.beforePublish && !h.beforePublish(*owner_, d, r, self, c)) return false;
    return true;
}

namespace {

std::vector<ThemeSessionHooks>& sessionHooksList() {
    static std::vector<ThemeSessionHooks> list;
    return list;
}

std::vector<ThemeSessionHooks> themeSessionHooks() {
    std::lock_guard lk(hooksMutex());
    return sessionHooksList();
}

}

void registerThemeSessionHooks(ThemeSessionHooks hooks) {
    std::lock_guard lk(hooksMutex());
    auto& list = sessionHooksList();
    for (auto& h : list)
        if (h.theme == hooks.theme) {
            h = std::move(hooks);
            return;
        }
    list.push_back(std::move(hooks));
}

void unregisterThemeSessionHooks(const std::string& theme) {
    std::lock_guard lk(hooksMutex());
    std::erase_if(sessionHooksList(), [&](const ThemeSessionHooks& h) { return h.theme == theme; });
}

void SessionState::runDocumentReplacedHooks() {
    if (!owner_) return;
    for (const auto& h : themeSessionHooks())
        if (h.documentReplaced) h.documentReplaced(*owner_);
}

void SessionState::runMirroredHooks(const SessionState& src) {
    if (!owner_ || !src.owner_) return;
    for (const auto& h : themeSessionHooks())
        if (h.mirrored) h.mirrored(*src.owner_, *owner_);
}

void SessionState::runPublishedHooks(const PartResultPtr& r) {
    if (!owner_) return;
    for (const auto& h : themeHooks())
        if (h.published) h.published(*owner_, r);
}

ThemeHost::ThemeHost(Session& s) : s_(&s) {}

const kernel::Kernel& ThemeHost::kernel() const {
    return stateOf(*s_).kernel();
}

std::shared_ptr<const doc::Document> ThemeHost::document() const {
    return stateOf(*s_).docPtr();
}

uint64_t ThemeHost::revision() const {
    return stateOf(*s_).revision();
}

std::string ThemeHost::activeElement() const {
    return stateOf(*s_).activeElement();
}

EditContext ThemeHost::editContext() const {
    return stateOf(*s_).editContext();
}

PartResultPtr ThemeHost::result() const {
    return stateOf(*s_).regenResult();
}

Result<std::shared_ptr<const regen::PartState>> ThemeHost::state(const StateRef& ref) const {
    auto st = stateOf(*s_).stateOf(ref);
    if (!st) return st.error();
    return std::shared_ptr<const regen::PartState>(*st);
}

Status ThemeHost::commit(doc::Document nd, const std::string& labelKey, const CommitOptions& options) {
    return stateOf(*s_).commit(std::move(nd), labelKey, options.touchedSketches, options.subject, options.changed,
                               options.labelName);
}

bool ThemeHost::groupOpen() const {
    return stateOf(*s_).groupOpen();
}

Result<exchange::BodyMesh> ThemeHost::tessellation(const std::string& bodyId, const StateRef& ref,
                                                   const kernel::TessParams& params, double acceptChordTol) {
    return stateOf(*s_).tessellation(bodyId, ref, params, acceptChordTol);
}

int ThemeHost::tessellationCount() const {
    return stateOf(*s_).tessellationCount();
}

Result<exchange::BodyMesh> ThemeHost::bodyMesh(const regen::PartState& st, int bodyIndex,
                                               const kernel::TessParams& params) const {
    if (auto c = checkChordTol(params.chordTol); !c) return c.error();
    return api::bodyMesh(stateOf(*s_).kernel(), st, bodyIndex, params);
}

ThemeData* ThemeHost::themeData(const std::string& theme) const {
    SessionState& st = stateOf(*s_);
    std::lock_guard lk(st.themeMu_);
    const auto it = st.themeData_.find(theme);
    return it == st.themeData_.end() ? nullptr : it->second.get();
}

ThemeData& ThemeHost::themeData(const std::string& theme, const std::function<std::unique_ptr<ThemeData>()>& make) {
    SessionState& st = stateOf(*s_);
    std::lock_guard lk(st.themeMu_);
    auto& slot = st.themeData_[theme];
    if (!slot) slot = make();
    return *slot;
}

Status ThemeHost::checkNoDrag() const {
    return stateOf(*s_).checkNoDrag();
}

long long ThemeHost::drawingModelBuilds() const {
    return stateOf(*s_).drawingModelBuilds();
}

bool ThemeHost::dragging() const {
    return stateOf(*s_).dragging();
}

void ThemeHost::writeService(doc::Document nd) {
    SessionState& st = stateOf(*s_);
    st.undo_->replaceCurrentService(std::move(nd));
    st.documentChanged(SessionState::ChangeReason::Service);
}

void ThemeHost::writeVisible(doc::Document nd) {
    SessionState& st = stateOf(*s_);
    st.undo_->replaceCurrentService(std::move(nd));
    st.undo_->markUnsaved();
    st.documentChanged(SessionState::ChangeReason::Service);
}

void ThemeHost::navigate(const std::string& element) {
    SessionState& st = stateOf(*s_);
    if (st.followLibraryDiameters()) st.runner_.waitIdle(solutions::SOL_SYNC_WAIT_MS);
    st.runSyncHooks(SyncPoint::LeaveElement);
    st.syncAssemblyPositions();
    st.syncOwnedCutsFromPublished();
    st.undo_->setCurrentActiveElement(element);
    st.documentChanged(SessionState::ChangeReason::Edit, false, !st.cacheDir_.empty() && st.path_.has_value());
    st.runSyncHooks(SyncPoint::EnterElement);
}

void ThemeHost::replaceDocument(doc::Document d) {
    SessionState& st = stateOf(*s_);
    st.path_.reset();
    st.linksFrom_.reset();
    st.reset(std::move(d));
    st.undo_->markUnsaved();
}

std::optional<std::string> ThemeHost::path() const {
    return stateOf(*s_).path();
}

std::string ThemeHost::selfPath() const {
    return stateOf(*s_).selfPath();
}

Result<std::string> ThemeHost::outputPath(const std::string& p) const {
    return api::outputPath(stateOf(*s_), p);
}

const regen::LinkMap& ThemeHost::links() const {
    return stateOf(*s_).links_;
}

uint64_t ThemeHost::linksEpoch() const {
    return stateOf(*s_).linksEpoch_;
}

Result<std::vector<std::string>> ThemeHost::refreshLinks() {
    return stateOf(*s_).refreshLinks();
}

std::vector<std::string> ThemeHost::linkChanges() const {
    return std::as_const(stateOf(*s_)).linkChanges();
}

Result<doc::Document> ThemeHost::exportDocument(const std::string& element) const {
    return stateOf(*s_).exportDocument(element);
}

Result<PartResultPtr> ThemeHost::elementResult(const doc::Document& d) {
    return stateOf(*s_).elementResult(d);
}

ExportId ThemeHost::enqueueExport(doc::Document d, ExportWrite write, const std::string& path) {
    return stateOf(*s_).enqueueExport(std::move(d), std::move(write), path);
}

ExportId ThemeHost::enqueueExportJob(ExportJob run, const std::string& path) {
    return stateOf(*s_).enqueueExportJob(std::move(run), path);
}

std::shared_ptr<Cancel> ThemeHost::runInBackground(std::function<void(const Cancel* cancel)> job) {
    auto cancel = std::make_shared<Cancel>();
    Job j;
    j.kind = Job::Kind::Background;
    j.cancel = cancel;
    j.run = [job = std::move(job)](const Cancel* c) {
        if (!cancelled(c)) job(c);
    };
    stateOf(*s_).backgroundRunner_.enqueue(std::move(j));
    return cancel;
}

Status ThemeHost::cancelExport(const ExportId& id) {
    return stateOf(*s_).cancelExport(id);
}

std::optional<exchange::Report> ThemeHost::exportReport(const ExportId& id) const {
    return stateOf(*s_).exportReport(id);
}

std::optional<Status> ThemeHost::exportStatus(const ExportId& id) const {
    return stateOf(*s_).exportStatus(id);
}

void ThemeHost::syncBeforeExport() {
    stateOf(*s_).syncBeforeExport();
}

void ThemeHost::setExportHoldForTest(bool hold) {
    stateOf(*s_).setExportHoldForTest(hold);
}

void ThemeHost::setExportAfterRunHookForTest(std::function<void(const ExportId&)> hook) {
    stateOf(*s_).setExportAfterRunHookForTest(std::move(hook));
}

std::string ThemeHost::exportFileName(const std::string& element, const std::string& sheet) const {
    return stateOf(*s_).exportFileName(element, sheet);
}

Status ThemeHost::openSketch(const std::string& featureId) {
    return stateOf(*s_).enterSketch(featureId);
}

Status ThemeHost::closeSketch() {
    return stateOf(*s_).exitSketch();
}

Status ThemeHost::cancelSketch() {
    return stateOf(*s_).sketchCancel();
}

bool ThemeHost::sketchChanged() const {
    return stateOf(*s_).sketchChanged();
}

Status ThemeHost::beginDrag(const std::string& entityId, const Point2& grabPoint) {
    return stateOf(*s_).sketchDragBegin(entityId, grabPoint);
}

Result<SketchState> ThemeHost::dragTo(const Point2& target) {
    return stateOf(*s_).sketchDragUpdate(target);
}

Status ThemeHost::endDrag(bool commit) {
    return stateOf(*s_).sketchDragEnd(commit);
}

Result<SketchState> ThemeHost::sketchState(const std::string& featureId) const {
    return stateOf(*s_).sketchState(featureId);
}

Result<sketch::SketchData> ThemeHost::sketchData(const std::string& featureId) const {
    const SessionState& st = stateOf(*s_);
    const doc::DocumentPtr d = st.docPtr();
    const int idx = d->active().indexOf(featureId);
    if (idx < 0) return notFound(featureId);
    const doc::Feature& f = *d->active().features()[size_t(idx)];
    if (!f.sketchData()) return Error("API_NOT_SKETCH").with("id", featureId);
    auto sd = st.withProjections(*d, f);
    if (!sd) return Error("API_STATE_UNAVAILABLE").with("id", featureId);
    return std::move(*sd);
}

Status ThemeHost::checkOwnedFeature(const std::string& id, bool deleting) const {
    return stateOf(*s_).checkOwnedFeature(id, deleting);
}

Status ThemeHost::checkAssemblyFeature(const Json& def) const { return stateOf(*s_).checkAssemblyFeature(def); }

void ThemeHost::leaveContextOf(const std::string& id) {
    SessionState& st = stateOf(*s_);
    if (st.ctx_ && *st.ctx_ == id) st.ctx_.reset();
}

Result<Plane> ThemeHost::sectionPlane(const regen::PartState& st, const doc::Section& s) const {
    return api::sectionPlane(stateOf(*s_).k_, st, stateOf(*s_).doc(), s);
}

Result<PreviewId> ThemeHost::previewFeature(const Json& definition, const std::optional<std::string>& editing,
                                            const std::vector<Json>& aux) {
    return stateOf(*s_).previewFeature(definition, editing, aux);
}

void ThemeHost::cancelPreview() { stateOf(*s_).cancelPreview(); }

Result<Sketch3dPreview> ThemeHost::sketch3dPreview(const PreviewId& id) const { return stateOf(*s_).sketch3dPreview(id); }

Result<FeatureStatusInfo> ThemeHost::featureStatus(const std::string& id) const { return stateOf(*s_).featureStatus(id); }

Result<std::vector<LostReference>> ThemeHost::lostReferences(const kernel::TessParams& params) const {
    return stateOf(*s_).lostReferences(params);
}

std::vector<RemappedReference> ThemeHost::remappedReferences(const std::string& id) const {
    return stateOf(*s_).remappedReferences(id);
}

Result<int> ThemeHost::updateReferences(const std::vector<std::string>& ids) { return stateOf(*s_).updateReferences(ids); }

Status ThemeHost::rebindReferences(const std::string& id, const std::vector<Rebind>& replacements) {
    return stateOf(*s_).rebindReferences(id, replacements);
}

std::vector<std::vector<Point3>> ThemeHost::errorPlace(const Error& e, const ErrorPlace& place) const {
    return stateOf(*s_).errorPlace(e, place);
}

ErrorPlace ThemeHost::errorPlaceOf(const std::string& featureId) const { return stateOf(*s_).errorPlaceOf(featureId); }

void ThemeHost::syncBeforeCommand() {
    SessionState& st = stateOf(*s_);
    st.syncAssemblyPositions();
    st.runSyncHooks(SyncPoint::Command);
}

void ThemeHost::setLibraryDirectories(std::vector<std::string> dirs) {
    stateOf(*s_).setLibraryDirectories(std::move(dirs));
}

std::vector<std::string> ThemeHost::libraryDirectories() const {
    return stateOf(*s_).libraryDirectories();
}

Result<std::string> ThemeHost::addPointsConnection(doc::Document& nd, const regen::PartState& state, const std::string& packageId,
                                                   const Json& inputs, const Json& choices) const {
    return stateOf(*s_).addPointsConnection(nd, state, packageId, inputs, choices);
}

void ThemeHost::materializeConnections(doc::Document& nd, const std::vector<std::string>& connections) const {
    stateOf(*s_).materializeConnections(nd, connections);
}

Status ThemeHost::updateWeld(const std::string& id, const Json& def) {
    if (const auto h = weldHooks(); h.updateWeld) return h.updateWeld(*s_, id, def);
    return Error("API_STATE_UNAVAILABLE").with("detail", std::string("welds"));
}

std::vector<std::pair<const doc::Element*, kernel::MassProperties>> ThemeHost::weldMasses(const regen::AssemblyState& a) const {
    if (const auto h = weldHooks(); h.weldMasses) return h.weldMasses(*s_, a);
    return {};
}

std::shared_ptr<const regen::PartState> ThemeHost::weldVirtualState() const {
    if (const auto h = weldHooks(); h.weldVirtual) return h.weldVirtual(*s_);
    return nullptr;
}

void ThemeHost::refreshLibrary() {
    stateOf(*s_).refreshLibrary();
}

std::shared_ptr<const library::Catalog> ThemeHost::libraryCatalog() const {
    return std::as_const(stateOf(*s_)).libraryCatalog();
}

std::shared_ptr<const solutions::Catalog> ThemeHost::solutionCatalog() const {
    return std::as_const(stateOf(*s_)).solutionCatalog();
}

void ThemeHost::setLibraryLanguage(const std::string& language) {
    stateOf(*s_).setLibraryLanguage(language);
}

const std::string& ThemeHost::libraryLanguage() const {
    return std::as_const(stateOf(*s_)).libraryLanguage();
}

const std::string& ThemeHost::libraryText(const std::string& text) const {
    return std::as_const(stateOf(*s_)).libraryText(text);
}

const library::Translations& ThemeHost::libraryTranslations() const {
    return stateOf(*s_).libraryTranslations_;
}

void ThemeHost::fillLibraryTitles(doc::LibraryPart& lp) const {
    std::as_const(stateOf(*s_)).fillLibraryTitles(lp);
}

bool ThemeHost::syncLibraryCuts(doc::Document& pd, const doc::Element& A, const regen::AssemblyState& st, const std::string& partFile,
                                const std::string& ownerFile, const std::function<bool(const Json&)>& ownedHere) const {
    return std::as_const(stateOf(*s_)).syncLibraryCuts(pd, A, st, partFile, ownerFile, ownedHere);
}

void ThemeHost::placeNewInstance(const doc::Element& el, doc::Instance& in, const std::string& base,
                                 const std::optional<std::array<double, 3>>& position) const {
    std::as_const(stateOf(*s_)).placeNewInstance(el, in, base, position);
}

std::optional<exchange::BodyMesh> SessionState::sectionCached(const std::string& key, double chordTol, double acceptChordTol) const {
    const auto slot = sectionCache_.find(key);
    if (slot == sectionCache_.end()) return std::nullopt;
    if (acceptChordTol <= 0) {
        if (auto c = slot->second.find(chordTol); c != slot->second.end()) return c->second;
        return std::nullopt;
    }
    const exchange::BodyMesh* best = nullptr;
    for (const auto& [ch, m] : slot->second)
        if (ch <= std::max(acceptChordTol, chordTol)) best = &m;
    if (best) return *best;
    return std::nullopt;
}

void SessionState::sectionPut(const std::string& key, double chordTol, const exchange::BodyMesh& m) {
    size_t n = 0;
    for (const auto& [k, v] : sectionCache_) n += v.size();
    if (n >= TESS_CACHE_MAX_ENTRIES) sectionCache_.clear();
    sectionCache_[key][chordTol] = m;
}

Result<doc::Document> ThemeHost::putElementRecord(const doc::Document& base, const std::string& collection, const Json& record,
                                                  bool replace) {
    std::string prefix;
    auto r = applyElementRecord(base, collection, record, replace, &prefix);
    if (!r) return recordError(r.error(), prefix, RecordErrors::Schema);
    return r;
}

Status ThemeHost::insertOwnedFeatures(doc::Document& nd, const std::vector<Json>& defs, const std::vector<std::string>& ids,
                                      const std::string& owner) {
    return stateOf(*s_).insertAux(nd, defs, ids, owner, insertionIndex(nd.active()));
}

Status ThemeHost::insertOwnedFeaturesAt(doc::Document& nd, const std::vector<Json>& defs, const std::vector<std::string>& ids,
                                        const std::string& owner, int pos) {
    return stateOf(*s_).insertAux(nd, defs, ids, owner, pos);
}

Result<std::string> ThemeHost::addFeature(const Json& definition, const std::vector<Json>& aux,
                                          std::map<std::string, std::string>* ids) {
    return stateOf(*s_).addFeature(definition, aux, ids);
}

void ThemeHost::dropUnusedOwned(doc::Document& nd, const std::string& owner) {
    api::dropUnusedOwned(nd, owner);
}

regen::AssemblyPtr ThemeHost::assembly() const {
    return stateOf(*s_).assembly();
}

std::shared_ptr<const regen::PartState> ThemeHost::assemblyVirtual() const {
    return stateOf(*s_).assemblyVirtual();
}

Result<exchange::BodyMesh> ThemeHost::sectionedBodyMesh(const regen::PartState& st, int bodyIndex,
                                                        const std::vector<kernel::Shape>& tools,
                                                        const kernel::TessParams& params) const {
    return api::sectionedBodyMesh(stateOf(*s_).kernel(), st, bodyIndex, tools, params);
}

std::optional<exchange::BodyMesh> ThemeHost::sectionMeshCached(const std::string& key, double chordTol,
                                                               double acceptChordTol) const {
    return stateOf(*s_).sectionCached(key, chordTol, acceptChordTol);
}

void ThemeHost::putSectionMesh(const std::string& key, double chordTol, const exchange::BodyMesh& m) {
    SessionState& st = stateOf(*s_);
    st.tessCache_.counted();
    st.sectionPut(key, chordTol, m);
}

Status ThemeHost::deleteFeature(const std::string& id) {
    return stateOf(*s_).deleteFeature(id);
}

std::optional<exchange::BodyMesh> ThemeHost::cachedMesh(const regen::StatePtr& state, const std::string& body, double chord,
                                                        double angle, double acceptChord) const {
    SessionState& st = stateOf(*s_);
    if (auto m = st.tessCache_.get({state, body, chord, angle}, acceptChord)) return m;
    return st.storedMesh(state, body, chord, angle);
}

void ThemeHost::putMesh(const regen::StatePtr& state, const std::string& body, double chord, double angle, exchange::BodyMesh mesh) {
    stateOf(*s_).tessCache_.put({state, body, chord, angle}, std::move(mesh));
}

void ThemeHost::countComputedMesh() {
    stateOf(*s_).tessCache_.counted();
}

Result<std::string> ThemeHost::pointsSketch(doc::Document& nd, const std::string& faceRef, const Json& points,
                                            const regen::PartState* state, int at) const {
    return std::as_const(stateOf(*s_)).pointsSketch(nd, faceRef, points, state, at);
}

Status ThemeHost::addSketchPoints(doc::Document& nd, const std::string& sketch, const Json& points,
                                  const regen::PartState& state) const {
    return std::as_const(stateOf(*s_)).addSketchPoints(nd, sketch, points, state);
}

void ThemeHost::setConnectionEditing(const std::optional<std::string>& featureId) {
    SessionState& st = stateOf(*s_);
    if (st.connectionEditing_ == featureId) return;
    st.connectionEditing_ = featureId;
    st.scheduleRegen();
}

std::optional<std::string> ThemeHost::connectionEditing() const {
    return stateOf(*s_).connectionEditing_;
}

}
