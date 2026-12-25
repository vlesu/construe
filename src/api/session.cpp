// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api/freeform_keep.h"
#include "sketch/hole_points.h"
#include "api/session_state.h"
#include "base_util/long_path.h"
#include "api/regen_disk_cache_internal.h"
#include "api/output_path.h"
#include "appearance/library.h"
#include <fstream>
#include <mutex>
#include <map>

#include "expr/expression.h"

#include "base_util/charconv.h"
#include "sketch/offset.h"
#include "regen/sheet_part.h"
#include "base_error/error.h"
#include "kernel/shape.h"
#include "base_geom/math.h"
#include "regen/assembly_model.h"
#include "base_geom/approx.h"
#include "base_json/json.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "kernel/operation_params.h"
#include "kernel/projection.h"
#include "regen/names.h"
#include "kernel/history.h"
#include "kernel/kernel_faults.h"
#include "sheet/sheet_fwd.h"
#include "sketch/projection.h"
#include "sketch/result.h"
#include "regen/part_model.h"
#include "sheet/bodies.h"
#include "sheet/features.h"
#include "sheet/layouts.h"
#include "sheet/model.h"
#include "doc/types.h"
#include "regen/refs.h"
#include "regen/tables.h"
#include <Eigen/Eigenvalues>

#include "sketch/sketch3d.h"
#include "sketch/trim.h"

#include "api/body_mesh.h"
#include "api/errors.h"
#include "api/seam_migration.h"
#include "api/export_common.h"
#include "api/rename_refs.h"
#include "api/feature_commands.h"
#include "api/owned_cuts.h"
#include "api/sections.h"
#include "regen_assembly/assembly_solve.h"
#include "font/font.h"
#include "api/sketch_core.h"
#include "api/sketch_groups.h"
#include "api/units.h"
#include "base_error/cancel.h"
#include "base_geom/spline.h"
#include "kernel/develop.h"
#include "kernel/profile.h"
#include "kernel/queries.h"

#include "base_ids/ids.h"
#include "version/version.h"
#include "base_error/log.h"
#include "base_util/files.h"
#include "base_util/strings.h"
#include "base_util/number_format.h"
#include "api/document_read.h"
#include "api/model_lookup.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/unknown_fields.h"
#include "doc/schema.h"
#include "doc/traverse.h"
#include "kernel/algorithms.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_mass.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_tessellation.h"

#include <algorithm>
#include <cctype>
#include <array>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <numbers>
#include <regex>
#include <set>
#include <thread>

namespace construe::api {

namespace {

std::map<std::string, std::string> valueSignature(const sketch::Values& v) {
    std::map<std::string, std::string> out;
    for (const auto& [id, r] : v) out[id] = r.ok() ? canonicalNumber(*r) : "E:" + r.error().code;
    return out;
}

regen::StatePtr sketchRefsState(const kernel::Kernel& k, const doc::Feature& f, regen::StatePtr before) {
    const auto* s = f.sketchData();
    if (!before || !s || !s->plane.sheetFlat) return before;
    return regen::flatSketchInput(k, before);
}

inline constexpr double SKETCH_UNMOVED_TOL = 1e-9;

bool unmovedState(const sketch::SolvedState& a, const sketch::SolvedState& b) {
    constexpr double tol = SKETCH_UNMOVED_TOL;
    if (a.points.size() != b.points.size() || a.radii.size() != b.radii.size() || a.ellipses.size() != b.ellipses.size() ||
        a.weights.size() != b.weights.size())
        return false;
    for (const auto& [id, p] : a.points)
        if (auto it = b.points.find(id); it == b.points.end() || (it->second - p).norm() > tol) return false;
    for (const auto& [id, r] : a.radii)
        if (auto it = b.radii.find(id); it == b.radii.end() || std::abs(it->second - r) > tol) return false;
    for (const auto& [id, e] : a.ellipses) {
        auto it = b.ellipses.find(id);
        if (it == b.ellipses.end() || std::abs(it->second.rx - e.rx) > tol || std::abs(it->second.ry - e.ry) > tol ||
            std::abs(it->second.angle - e.angle) > tol)
            return false;
    }
    for (const auto& [id, w] : a.weights) {
        auto it = b.weights.find(id);
        if (it == b.weights.end() || it->second.size() != w.size()) return false;
        for (size_t k = 0; k < w.size(); ++k)
            if (std::abs(it->second[k] - w[k]) > tol) return false;
    }
    return true;
}

bool writesCoordinates(sketch::SketchStatus s) {
    return s == sketch::SketchStatus::UnderConstrained || s == sketch::SketchStatus::FullyConstrained ||
           s == sketch::SketchStatus::OverConstrainedRedundant;
}

}

Result<StateRef> StateRef::fromJson(const Json& j) {
    if (j.is_string()) {
        if (j == "initial") return StateRef::initial();
        if (j == "final") return StateRef::final();
        if (j == "flat") return StateRef::flat();
    } else if (j.is_object() && j.size() == 1) {
        const auto it = j.begin();
        const std::string& k = it.key();
        const Json& v = it.value();
        if (v.is_string()) {
            if (k == "after") return StateRef{Kind::After, v.get<std::string>()};
            if (k == "preview") return StateRef{Kind::Preview, v.get<std::string>()};
            if (k == "previewTool") return StateRef{Kind::PreviewTool, v.get<std::string>()};
            if (k == "flat") return StateRef{Kind::Flat, v.get<std::string>()};
        }
    }
    return badArg("stateRef");
}

namespace {

struct SharedKernel {
    int borrowers = 0;
    std::unique_ptr<kernel::Kernel> orphan;
};
std::mutex sharedKernelsMu;
std::map<const kernel::Kernel*, SharedKernel>& sharedKernels() {
    static std::map<const kernel::Kernel*, SharedKernel> m;
    return m;
}

}

SessionState::SessionState(Session* owner, const kernel::Kernel& k, Callbacks callbacks)
    : k_(k), cb_(std::move(callbacks)), regen_(k) {
    {
        std::lock_guard lk(sharedKernelsMu);
        auto it = sharedKernels().find(&k);
        if (it != sharedKernels().end()) ++it->second.borrowers;
    }
    owner_ = owner;
    undo_ = std::make_unique<doc::UndoStack>(doc::Snapshot{doc::createNew(), "", std::nullopt});
    undo_->markSaved();
    revision_ = 1;
    currentRevision_ = 1;
    if (const char* e = std::getenv("CONSTRUE_TEST_REGEN_DELAY_MS")) regenDelayMs_.store(std::atoi(e));
    scheduleRegen();
}

SessionState::SessionState(Session* owner, std::unique_ptr<kernel::Kernel>&& owned, Callbacks callbacks)
    : SessionState(owner, *owned, std::move(callbacks)) {
    ownedKernel_ = std::move(owned);
    std::lock_guard lk(sharedKernelsMu);
    sharedKernels()[&k_];
}

SessionState::~SessionState() {
    std::vector<ThemeData*> themes;
    {
        std::lock_guard lk(themeMu_);
        for (auto& [theme, data] : themeData_)
            if (data) themes.push_back(data.get());
    }
    for (ThemeData* t : themes) t->sessionClosing();
    {
        std::lock_guard lk(mu_);
        if (regenCancel_) regenCancel_->requested = true;
        if (previewCancel_) previewCancel_->requested = true;
    }
    {
        std::unique_lock lk(saveMu_);
        saveCv_.wait(lk, [&] { return savesPending_ == 0; });
    }
    backgroundRunner_.stop();
    runner_.stop();
    std::lock_guard lk(sharedKernelsMu);
    auto it = sharedKernels().find(&k_);
    if (it == sharedKernels().end()) return;
    if (ownedKernel_) {
        if (it->second.borrowers > 0)
            it->second.orphan = std::move(ownedKernel_);
        else
            sharedKernels().erase(it);
    } else if (--it->second.borrowers == 0 && it->second.orphan) {
        ownedKernel_ = std::move(it->second.orphan);
        sharedKernels().erase(it);
    }
}

void SessionState::reset(doc::Document d, bool fromFile) {
    undo_ = std::make_unique<doc::UndoStack>(doc::Snapshot{std::move(d), "", std::nullopt});
    undo_->markSaved();
    savedMark_ = 0;
    ctx_.reset();
    drag_.reset();
    openSketch_.reset();
    groupDepth_ = 0;
    groupPushed_ = false;
    {
        std::lock_guard lk(mu_);
        preview_.reset();
        if (previewCancel_) previewCancel_->requested = true;
    }
    tessCache_.clear();
    clearStoredMeshes();
    projCache_.memo().clear();
    {
        std::lock_guard lk(mu_);
        ghostStates_.clear();
        elementEntries_.clear();
        elementCostS_.clear();
        embeddedLoaded_ = false;
    }
    links_.clear();
    folderScanned_ = false;
    linkStats_.clear();
    ++linksEpoch_;
    runDocumentReplacedHooks();
    documentChanged(ChangeReason::Edit,  true, fromFile && !cacheDir_.empty() && path_.has_value());
}

std::string SessionState::selfPath() const {
    if (linksFrom_) return absoluteU8(*linksFrom_);
    return path_ ? absoluteU8(*path_) : std::string();
}

SessionState::LinkStat SessionState::statOf(const std::string& abs) {
    namespace fs = std::filesystem;
    LinkStat st;
    std::error_code ec;
    const fs::path p = fs::u8path(abs);
    st.exists = fs::is_regular_file(p, ec);
    if (st.exists) {
        st.size = fs::file_size(p, ec);
        st.mtime = fs::last_write_time(p, ec).time_since_epoch().count();
    }
    return st;
}

void SessionState::loadLinks(const doc::Document* root) {
    std::vector<std::pair<const doc::Document*, std::string>> queue{{root ? root : &doc(), selfPath()}};
    for (size_t qi = 0; qi < queue.size(); ++qi) {
        const auto [D, file] = queue[qi];
        const std::string dir = regen::parentDir(file);
        std::vector<std::string> refs;
        doc::forEachFileRef(*D, [&](const std::string& f) { refs.push_back(f); });
        for (const auto& refFile : refs) {
            const bool own = doc::isLibraryRef(refFile) && file != selfPath();
            const std::string abs = own ? regen::libraryLinkKey(file, refFile) : regen::linkPath(dir, refFile);
            if (links_.count(abs)) continue;
            regen::LinkedDoc ld;
            if (doc::isLibraryRef(refFile)) {
                const doc::LibraryPart* lp = D->libraryPart(refFile.substr(std::char_traits<char>::length(doc::LIBRARY_REF_PREFIX)));
                if (!lp) continue;
                ld.keep = lp->document;
                ld.doc = lp->document.get();
                links_[abs] = ld;
                if (!lp->document->libraryParts().empty()) queue.push_back({lp->document.get(), abs});
                continue;
            }
            linkStats_[abs] = statOf(abs);
            auto pd = readDocument(abs);
            if (pd) pd->geometryCache().reset();
            if (!pd && doc::isCannotOpen(pd.error())) {
                ld.error = Error("ASM_FILE_NOT_FOUND");
            } else if (!pd) {
                ld.error = Error("ASM_FILE_INVALID").with("detail", pd.error().code);
            } else {
                auto keep = std::make_shared<const doc::Document>(std::move(*pd));
                ld.doc = keep.get();
                ld.keep = keep;
            }
            links_[abs] = ld;
            if (ld.doc) queue.push_back({static_cast<const doc::Document*>(ld.doc), abs});
        }
    }
    if (!root) loadFolderDrawings();
}

void SessionState::loadFolderDrawings() {
    if (folderScanned_) return;
    const std::string self = selfPath();
    if (self.empty() || std::none_of(doc().elements().begin(), doc().elements().end(), [](const doc::Element& e) { return e.isAssembly(); }))
        return;
    folderScanned_ = true;
    namespace fs = std::filesystem;
    std::error_code ec;
    const std::string dir = regen::parentDir(self);
    for (fs::directory_iterator it(fs::u8path(dir), ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file(ec) || it->path().extension() != ".construe") continue;
        const std::string abs = regen::linkPath(dir, u8str(it->path().filename()));
        const std::string key = std::string(FOLDER_LINK_PREFIX) + abs;
        if (abs == regen::linkPath(dir, fileNameU8(self)) || links_.count(abs) || links_.count(key)) continue;
        auto pd = readDocument(abs);
        if (!pd || std::none_of(pd->elements().begin(), pd->elements().end(), [](const doc::Element& e) { return e.isDrawing(); })) continue;
        pd->geometryCache().reset();
        auto keep = std::make_shared<const doc::Document>(std::move(*pd));
        regen::LinkedDoc ld;
        ld.doc = keep.get();
        ld.keep = keep;
        links_[key] = ld;
    }
}

std::vector<std::string> SessionState::linkChanges() const {
    std::vector<std::string> out;
    for (const auto& [abs, st] : linkStats_) {
        const LinkStat now = statOf(abs);
        if (now.exists != st.exists || now.size != st.size || now.mtime != st.mtime) out.push_back(abs);
    }
    return out;
}

Result<std::vector<std::string>> SessionState::refreshLinks() {
    if (auto s = checkNoDrag(); !s) return s.error();
    const auto changed = linkChanges();
    for (const auto& abs : changed) links_.erase(abs), linkStats_.erase(abs);
    std::erase_if(links_, [](const auto& e) { return isFolderLink(e.first); });
    folderScanned_ = false;
    if (!changed.empty()) ++linksEpoch_;
    tessCache_.clear();
    scheduleRegen(false);
    return changed;
}

bool SessionState::waitIdle(int timeoutMs) {
    const auto t0 = std::chrono::steady_clock::now();
    if (!runner_.waitIdle(timeoutMs)) return false;
    const auto spent = int(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count());
    return backgroundRunner_.waitIdle(std::max(0, timeoutMs - spent));
}

void SessionState::publish(PartResultPtr r, std::shared_ptr<const regen::CacheEntries> entries,
                      std::map<std::string, regen::StatePtr> ghosts, std::shared_ptr<const doc::Document> d) {
    {
        std::lock_guard lk(mu_);
        if (r->revision != currentRevision_) return;
        published_ = r;
        publishedDoc_ = std::move(d);
        for (auto& [id, st] : ghosts) ghostStates_[id] = std::move(st);
        if (entries && publishedDoc_) elementEntries_[publishedDoc_->active().id()] = entries;
        publishedEntries_ = std::move(entries);
        stats_ = regen_.stats();
        timings_ = regen_.timings();
        drawingModelBuilds_ = regen_.drawingModelBuilds();
    }
    runPublishedHooks(r);
    if (cb_.onRegenerated) cb_.onRegenerated(r);
}

void SessionState::scheduleRegen(bool clearCache, bool diskCache) {
    loadLinks();
    auto links = std::make_shared<const regen::LinkMap>(links_);
    const std::string self = selfPath();
    const std::string cacheDir = diskCache ? cacheDir_ : std::string();
    const uint64_t cacheMax = cacheMaxBytes_;
    auto d = std::make_shared<const doc::Document>(regenDocument());
    std::shared_ptr<const std::string> embedded = std::exchange(embeddedCache_, nullptr);
    const uint64_t cacheKey = diskCache || embedded ? documentCacheKey(k_, *d, links_, self) : 0;
    const uint64_t rev = revision_;
    auto cancel = std::make_shared<Cancel>();
    {
        std::lock_guard lk(mu_);
        currentRevision_ = rev;
        if (regenCancel_) regenCancel_->requested = true;
        regenCancel_ = cancel;
    }
    Job job;
    job.kind = Job::Kind::Regen;
    job.cancel = cancel;
    job.run = [this, d, rev, clearCache, links, self, cacheDir, cacheMax, cacheKey, embedded](const Cancel* c) {
        if (cancelled(c)) return;
        const auto t0 = std::chrono::steady_clock::now();
        for (int left = regenDelayMs_.load(); left > 0 && !cancelled(c); left -= 10)
            std::this_thread::sleep_for(std::chrono::milliseconds(std::min(left, 10)));
        if (cancelled(c)) return;
        if (clearCache) {
            regen_.clearCache();
            clearStoredMeshes();
            diskReadKey_ = 0;
            diskReadValid_ = false;
            std::lock_guard lk(mu_);
            faultedEntries_ = false;
        }
        bool loaded = false;
        if (embedded) {
            if (auto content = decodeEmbeddedCache(k_, *embedded, cacheKey)) {
                regen_.preload(content->entries);
                readCacheSections(content->sections);
                loaded = true;
                std::lock_guard lk(mu_);
                embeddedLoaded_ = true;
            } else {
                const std::string* why = content.error().stringParam("detail");
                log::warn("geometry cache ignored: " + content.error().code + (why ? ": " + *why : std::string()));
            }
        }
        if (!loaded && !cacheDir.empty()) {
            if (diskReadKey_ != cacheKey) {
                diskReadKey_ = cacheKey;
                diskReadValid_ = false;
                if (auto content = loadCacheFile(k_, cacheDir, cacheKey)) {
                    regen_.preload(content->entries);
                    readCacheSections(content->sections);
                    diskReadValid_ = true;
                }
            }
            loaded = diskReadValid_;
        }
        if (cb_.onRegenStarted) cb_.onRegenStarted(rev);
        const long long evals0 = regen_.evaluations();
        const unsigned faults0 = kernel::hardwareFaultCount();
        regen_.startRecording();
        auto r = regen_.regenerate(*d, rev, c, true, links.get(), self);
        bool faulted = false;
        {
            std::lock_guard lk(mu_);
            if (kernel::hardwareFaultCount() != faults0) faultedEntries_ = true;
            faulted = faultedEntries_;
        }
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        auto entries = std::make_shared<const regen::CacheEntries>(regen_.stopRecording());
        if (!r) return;
        if (!runBeforePublishHooks(*d, *r, self, c)) return;
        const bool missed = regen_.evaluations() != evals0;
        if (missed) {
            std::lock_guard lk(mu_);
            elementCostS_[d->active().id()] = seconds;
        }
        auto ghosts = referenceStates(*d, *r);
        publish(std::make_shared<const regen::PartResult>(std::move(*r)), entries, std::move(ghosts), d);
        if (!cacheDir.empty() && !faulted && (!loaded || missed)) {
            std::shared_ptr<const regen::CacheEntries> all;
            {
                std::lock_guard lk(mu_);
                all = allEntries(*d);
            }
            storeCacheFile(k_, cacheDir, cacheKey, *all, cacheSections(), cacheMax);
            diskReadKey_ = cacheKey;
            diskReadValid_ = true;
        }
    };
    runner_.enqueue(std::move(job));
}

void SessionState::documentChanged(ChangeReason reason, bool clearCache, bool diskCache) {
    ++revision_;
    if (reason == ChangeReason::Edit) {
        connectionEditing_.reset();
        openSketch_.reset();
        cancelPreview();
    }
    if (cb_.onDocumentChanged) cb_.onDocumentChanged(revision_);
    scheduleRegen(clearCache, diskCache);
}

Status SessionState::checkNoDrag() const {
    if (drag_) return apiError("API_DRAG_ACTIVE");
    return okStatus();
}

Status SessionState::requireFeatureHost() const {
    const doc::Element& a = doc().active();
    if (a.isBody() || a.isDrawing() || a.isSpecification()) return notPart(a.id());
    return okStatus();
}

Status SessionState::requireModel() const {
    const doc::Element& a = doc().active();
    if (a.isDrawing() || a.isSpecification()) return notPart(a.id());
    return okStatus();
}

BBox3 SessionState::partBox(const std::string& element, const std::string& body) const {
    BBox3 box;
    auto st = viewModelStateNow("", element, false);
    if (!st || !*st) return box;
    for (const auto& b : (*st)->bodies)
        if (body.empty() || b.id == body) box.extend(kernel::measure(k_).bbox(b.shape));
    return box;
}

Status SessionState::requirePartOrBody() const {
    const doc::Element& a = doc().active();
    if (a.kind() != "part" && !a.isBody()) return notPart(a.id());
    return okStatus();
}

Status SessionState::requireAssembly() const {
    if (!doc().active().isAssembly()) return notAssembly(doc().active().id());
    return okStatus();
}

Status SessionState::requireDrawing() const {
    if (!doc().active().isDrawing()) return notDrawing(doc().active().id());
    return okStatus();
}

void SessionState::resolveSketches(doc::Document& nd, const doc::Document& before, const std::vector<std::string>& touched) {
    const auto unitsAfter = regen::documentUnits(nd), unitsBefore = regen::documentUnits(before);
    const auto varsAfter = regen::documentVariables(nd), varsBefore = regen::documentVariables(before);
    for (size_t i = 0; i < nd.active().features().size(); ++i) {
        const doc::FeaturePtr f = nd.active().features()[i];
        const auto* s = f->sketchData();
        if (!s) continue;
        const std::string path = "/elements/" + std::to_string(nd.activeIndex()) + "/features/" + std::to_string(i);
        const auto values = regen::dimensionValues(*s, regen::variablesBefore(nd, f->id(), varsAfter, nullptr), unitsAfter, path);
        bool affected = std::find(touched.begin(), touched.end(), f->id()) != touched.end();
        if (sketch::hasFormulaCurves(*s)) {
            sketch::SketchData fd = *s;
            const int64_t counter = nd.counters().entity;
            auto issued = [counter](const std::string& id) {
                return !(id.size() > 1 && id[0] == 'e' && std::all_of(id.begin() + 1, id.end(), [](char ch) { return ch >= '0' && ch <= '9'; }) &&
                         std::stoll(id.substr(1)) >= counter);
            };
            if (refreshFormulas(nd, *f, fd, regen::variablesBefore(nd, f->id(), varsAfter, nullptr),
                                [&nd] { return doc::allocate(nd, doc::IdKind::Entity); }, issued)) {
                doc::Feature nf = *f;
                nf.data() = fd;
                nd.active().features()[i] = std::make_shared<doc::Feature>(std::move(nf));
                affected = true;
            }
            s = nd.active().features()[i]->sketchData();
        }
        if (!affected) {
            const doc::FeaturePtr old = before.active().find(f->id());
            if (old && old->sketchData()) {
                const auto oldValues =
                    regen::dimensionValues(*old->sketchData(), regen::variablesBefore(before, f->id(), varsBefore, nullptr), unitsBefore, path);
                affected = valueSignature(oldValues) != valueSignature(values);
            }
        }
        if (!affected) continue;
        const auto sd = withProjections(nd, *nd.active().features()[i]);
        if (!sd) continue;
        if (const sketch::SketchResult r0 = sketch::solve(*sd, values);
            writesCoordinates(r0.status) && r0.unsatisfied.empty() && unmovedState(sketch::stateOf(*sd), r0.state)) {
            doc::Feature nf = *f;
            nf.data() = sketch::applySolution(*s, r0.state);
            nd.active().features()[i] = std::make_shared<doc::Feature>(std::move(nf));
            continue;
        }
        const sketch::SketchResult r = sketch::solveHeld(*sd, values);
        if (!writesCoordinates(r.status)) continue;
        doc::Feature nf = *f;
        nf.data() = sketch::applySolution(*s, r.state);
        nd.active().features()[i] = std::make_shared<doc::Feature>(std::move(nf));
    }
}

Status SessionState::commit(doc::Document nd, const std::string& labelKey, std::vector<std::string> touched,
                       const std::string& subject, bool changed, const std::string& labelName) {
    resolveSketches(nd, doc(), touched);
    captureRefHints(nd);
    keepFreeformNodes(nd, doc(), regenResult());
    doc::normalizeElementGroups(nd);
    doc::normalizeTreeFolders(nd);
    if (auto before = regen::instanceQualifiers(doc()); before != regen::instanceQualifiers(nd)) rewriteInstanceQualifiers(nd, before);
    std::string text = changed ? std::string() : doc::serialize(nd);
    if (!changed && text == currentDocumentText()) return okStatus();
    for (const auto& el : nd.elements()) {
        if (el.isAssembly() || !el.context() || el.context()->frozen()) continue;
        const int oi = doc().elementIndex(el.id());
        const bool changed = oi < 0 || !(doc().elements()[size_t(oi)].context() == el.context()) ||
                             regen::contextRefs(doc().elements()[size_t(oi)]) != regen::contextRefs(el);
        if (changed && regen::contextDependsOn(nd, el.id(), el.id())) return Error("API_CONTEXT_CYCLE").with("id", el.id());
    }
    std::string name = labelName;
    for (const doc::Document* d : std::array<const doc::Document*, 2>{&nd, &doc()}) {
        if (subject.empty() || !name.empty()) break;
        if (const auto f = d->active().find(subject)) name = f->name();
        for (const auto& el : d->elements())
            if (el.id() == subject) name = el.name();
        for (const auto& v : d->variables())
            if (v.id == subject) name = v.name;
        for (const auto& t : d->variantTables())
            if (t.id == subject) name = t.name;
        for (const auto& sec : d->active().sections())
            if (sec.id == subject) name = sec.name;
        for (const auto& in : d->active().instances())
            if (in.id() == subject) name = in.name();
        for (const auto& m : d->active().mates())
            if (m.id() == subject) name = m.name();
        for (const auto& w : d->active().welds())
            if (w.value("id", std::string()) == subject) name = w.value("name", std::string());
        for (const auto& p : d->active().patterns())
            if (p.id() == subject) name = p.name();
        for (const auto& sh : d->active().sheets()) {
            if (sh.id() == subject) name = sh.name();
            for (const auto& v : sh.views())
                if (v.id() == subject) name = v.name();
        }
    }
    doc::Snapshot s{std::move(nd), groupDepth_ > 0 ? groupLabel_ : labelKey, ctx_, name};
    if (groupDepth_ > 0 && groupPushed_) {
        undo_->replaceCurrent(std::move(s));
    } else {
        undo_->push(std::move(s));
        if (groupDepth_ > 0) groupPushed_ = true;
    }
    if (changed) {
        serializedDoc_.reset();
        serializedText_.clear();
    } else {
        serializedDoc_ = undo_->currentDocument();
        serializedText_ = std::move(text);
    }
    documentChanged(ChangeReason::Edit);
    return okStatus();
}

const std::string& SessionState::currentDocumentText() {
    const doc::DocumentPtr current = undo_->currentDocument();
    if (serializedDoc_.lock() != current) {
        serializedText_ = doc::serialize(*current);
        serializedDoc_ = current;
    }
    return serializedText_;
}

Status SessionState::newDocument(const std::string& lengthUnit, const std::string& angleUnit) {
    if (groupDepth_ > 0) return apiError("API_GROUP_OPEN");
    if (!expr::parseLengthUnit(lengthUnit)) return badArg("units.length");
    if (!expr::parseAngleUnit(angleUnit)) return badArg("units.angle");
    reset(doc::createNew(lengthUnit, angleUnit));
    path_.reset();
    linksFrom_.reset();
    renamedOnOpen_.clear();
    return okStatus();
}

Status SessionState::openDocument(const std::string& p, const std::optional<std::string>& linksFrom) { return openFrom(p, p, linksFrom); }

Status SessionState::openFrom(const std::string& p, const std::optional<std::string>& sessionPath,
                         const std::optional<std::string>& linksFrom) {
    if (groupDepth_ > 0) return apiError("API_GROUP_OPEN");
    std::vector<VariableRename> renamed;
    auto d = readDocument(p, &renamed);
    if (!d) return d.error();
    if (const int v = fileSchemaVersion(p); v >= 0 && v < SEAM_NAMES_SCHEMA_VERSION) migrateSeamNames(k_, *d);
    renamedOnOpen_.clear();
    for (const auto& r : renamed) renamedOnOpen_.emplace_back(r.from, r.to);
    path_ = sessionPath;
    linksFrom_ = linksFrom;
    embeddedCache_ = d->geometryCache() ? std::make_shared<const std::string>(std::move(*d->geometryCache())) : nullptr;
    d->geometryCache().reset();
    reset(std::move(*d),  true);
    embeddedCache_.reset();
    return okStatus();
}

Status SessionState::openRecovery(const std::string& copyPath, const std::optional<std::string>& originalPath,
                             const std::optional<std::string>& linksFrom) {
    if (auto s = openFrom(copyPath, originalPath, linksFrom); !s) return s;
    undo_->markUnsaved();
    return okStatus();
}

struct SessionState::SavePlan {
    std::string target;
    doc::Document out;
    std::function<bool(doc::Document&)> rewrite;
    bool inPlace = false;
    std::optional<std::string> oldPath;
    bool ownedCuts = false;
    bool ready = false;
    uint64_t revision = 0;
    std::shared_ptr<const regen::LinkMap> links;
    bool embed = false;
    std::string cacheDir;
    uint64_t cacheMax = 0;
    std::string cacheSelf;
    uint64_t seq = 0;
};

Status SessionState::planSave(const std::optional<std::string>& p0, bool waitResult, SavePlan& plan) {
    std::optional<std::string> p = p0;
    if (p) {
        auto out = outputPath(*this, *p);
        if (!out) return out.error();
        p = *out;
    }
    const std::optional<std::string> target = p ? p : path_;
    if (!target) return apiError("API_NO_PATH");
    if (auto tooLong = pathTooLong(*target, std::string_view(".construe-tmp").size())) return *tooLong;
    auto ready = [this] {
        std::lock_guard lk(mu_);
        return published_ && published_->revision == revision_;
    };
    plan.ownedCuts = doc().active().isAssembly();
    if (waitResult && plan.ownedCuts) runner_.waitIdle(solutions::SOL_SYNC_WAIT_MS);
    if (plan.ownedCuts && followLibraryDiameters() && waitResult) runner_.waitIdle(solutions::SOL_SYNC_WAIT_MS);
    if (waitResult && embedGeometry_ && !ready()) runner_.waitIdle(GEOMETRY_CACHE_SAVE_WAIT_MS);
    plan.ready = ready();
    runSyncHooks(SyncPoint::Save);
    syncAssemblyPositions();
    if (plan.ownedCuts) syncOwnedCutsFromPublished();
    plan.revision = revision_;
    const bool hasBase = path_ || linksFrom_;
    plan.oldPath = hasBase ? std::optional<std::string>(selfPath()) : std::nullopt;
    plan.inPlace = path_ && absoluteU8(*target) == absoluteU8(*path_);
    if (hasBase && !(plan.inPlace && linksFrom_)) {
        const std::string oldDir = regen::parentDir(selfPath()), newDir = regen::parentDir(absoluteU8(*target));
        if (absoluteU8(oldDir) != absoluteU8(newDir))
            plan.rewrite = [oldDir, newDir](doc::Document& d) {
                bool changed = false;
                doc::forEachFileRef(d, [&](std::string& refFile) {
                    if (doc::isLibraryRef(refFile)) return;
                    const std::string r = relativeU8(regen::linkPath(oldDir, refFile), newDir);
                    if (!r.empty() && r != refFile) refFile = r, changed = true;
                });
                return changed;
            };
    }
    plan.target = *target;
    plan.out = doc();
    if (plan.rewrite) plan.rewrite(plan.out);
    plan.out.savedBy() = doc::SavedBy{"construe", construe::version::number()};
    plan.embed = embedGeometry_;
    plan.cacheDir = cacheDir_;
    plan.cacheMax = cacheMaxBytes_;
    plan.cacheSelf = plan.inPlace && linksFrom_ ? absoluteU8(*linksFrom_) : absoluteU8(*target);
    if (plan.embed || !plan.cacheDir.empty()) {
        loadLinks();
        plan.links = std::make_shared<const regen::LinkMap>(links_);
    }
    return okStatus();
}

void SessionState::commitSave(const SavePlan& plan) {
    if (plan.rewrite) undo_->rewriteAll(plan.rewrite);
    path_ = plan.target;
    if (!plan.inPlace) linksFrom_.reset();
    undo_->markSaved();
}

std::shared_ptr<const regen::CacheEntries> SessionState::allEntries(const doc::Document& d) const {
    auto out = std::make_shared<regen::CacheEntries>();
    std::set<uint64_t> seen;
    auto add = [&](const regen::CacheEntries& es) {
        for (const auto& e : es)
            if (seen.insert(e.first).second) out->push_back(e);
    };
    for (const auto& el : d.elements())
        if (const auto it = elementEntries_.find(el.id()); it != elementEntries_.end() && it->second) add(*it->second);
    return out;
}

bool SessionState::longDocument() const {
    double s = 0;
    for (const auto& [id, t] : elementCostS_) s += t;
    return embeddedLoaded_ || s >= GEOMETRY_CACHE_AUTO_S;
}

void SessionState::enqueueSave(std::shared_ptr<SavePlan> plan, std::function<void(const Status&)> done) {
    {
        std::lock_guard lk(saveMu_);
        ++savesPending_;
    }
    Job job;
    job.kind = Job::Kind::Export;
    job.cancel = std::make_shared<Cancel>();
    job.run = [this, plan = std::move(plan), done = std::move(done)](const Cancel*) {
        std::shared_ptr<const regen::CacheEntries> entries;
        bool keep = false, longDoc = false;
        {
            std::lock_guard lk(mu_);
            keep = !faultedEntries_;
            longDoc = longDocument();
            if (keep && published_ && published_->revision == plan->revision && publishedDoc_) entries = allEntries(*publishedDoc_);
        }
        CacheSections sections;
        bool sectionsTaken = false;
        if (plan->embed && longDoc && keep && entries) sectionsTaken = true;
        if (plan->embed && longDoc && keep) {
            if (!entries) {
                log::warn("geometry cache not embedded: the result of the revision is not ready");
            } else {
                doc::Document keyed = plan->out;
                keyed.geometryCache().reset();
                sections = cacheSections();
                auto text = encodeEmbeddedCache(k_, documentCacheKey(k_, keyed, *plan->links, absoluteU8(plan->target)), *entries, sections);
                if (text) plan->out.geometryCache() = std::move(*text);
                else log::warn("geometry cache not embedded: " + text.error().code);
            }
        }
        const Status written = exchange::writeFileAtomic(plan->target, doc::serialize(plan->out));
        if (written && entries && !plan->cacheDir.empty()) {
            plan->out.geometryCache().reset();
            if (!sectionsTaken) sections = cacheSections();
            storeCacheFile(k_, plan->cacheDir, documentCacheKey(k_, plan->out, *plan->links, plan->cacheSelf), *entries, sections, plan->cacheMax);
        }
        if (!written && plan->seq != 0) {
            std::lock_guard lk(mu_);
            failedSave_ = plan->seq;
        }
        if (done) done(written);
        {
            std::lock_guard lk(saveMu_);
            --savesPending_;
        }
        saveCv_.notify_all();
    };
    runner_.enqueue(std::move(job));
}

Status SessionState::saveDocument(const std::optional<std::string>& p0) {
    auto plan = std::make_shared<SavePlan>();
    if (auto s = planSave(p0, true, *plan); !s) return s;
    struct Done {
        std::mutex mu;
        std::condition_variable cv;
        bool done = false;
        Status status = okStatus();
    };
    auto w = std::make_shared<Done>();
    enqueueSave(plan, [w](const Status& st) {
        {
            std::lock_guard lk(w->mu);
            w->status = st;
            w->done = true;
        }
        w->cv.notify_all();
    });
    {
        std::unique_lock lk(w->mu);
        w->cv.wait(lk, [&] { return w->done; });
    }
    if (!w->status) return w->status;
    commitSave(*plan);
    savedMark_ = 0;
    if (plan->ownedCuts) return writeLinkedOwnedCuts(selfPath(), plan->oldPath);
    return okStatus();
}

Status SessionState::saveDocumentInBackground(const std::optional<std::string>& p0, std::function<void(const Status&)> done) {
    auto plan = std::make_shared<SavePlan>();
    if (auto s = planSave(p0, false, *plan); !s) return s;
    plan->seq = ++saveSeq_;
    commitSave(*plan);
    savedMark_ = plan->seq;
    const Status linked = plan->ownedCuts && plan->ready ? writeLinkedOwnedCuts(selfPath(), plan->oldPath) : okStatus();
    enqueueSave(std::move(plan), [linked, done = std::move(done)](const Status& written) {
        if (done) done(written ? linked : written);
    });
    return okStatus();
}

bool SessionState::modified() const {
    if (undo_->modified()) return true;
    std::lock_guard lk(mu_);
    return savedMark_ != 0 && failedSave_ == savedMark_;
}

Status SessionState::rebuild() {
    if (auto s = checkNoDrag(); !s) return s;
    scheduleRegen(true);
    return okStatus();
}

Status SessionState::setSketchGridStep(double stepMm) {
    if (auto s = checkNoDrag(); !s) return s;
    if (!(stepMm > 0) || !std::isfinite(stepMm)) return badArg("sketchGrid.step");
    doc::Document nd = doc();
    if (nd.sketchGridStep().value_or(doc::SKETCH_GRID_DEFAULT_MM) == stepMm) return okStatus();
    nd.sketchGridStep() = stepMm;
    return commit(std::move(nd), "undo.setSketchGrid");
}

namespace {
std::optional<std::string> contextAfterHistoryStep(const std::optional<std::string>& open, const doc::Snapshot& s) {
    if (open)
        if (const auto f = s.document->active().find(*open); f && f->sketchData()) return open;
    return s.editSketch;
}
}

Status SessionState::undo() {
    if (groupDepth_ > 0) return apiError("API_GROUP_OPEN");
    if (auto s = checkNoDrag(); !s) return s;
    if (!undo_->undo()) return apiError("UNDO_EMPTY");
    ctx_ = contextAfterHistoryStep(ctx_, undo_->current());
    documentChanged(ChangeReason::Edit);
    return okStatus();
}

Status SessionState::redo() {
    if (groupDepth_ > 0) return apiError("API_GROUP_OPEN");
    if (auto s = checkNoDrag(); !s) return s;
    if (!undo_->redo()) return apiError("REDO_EMPTY");
    ctx_ = contextAfterHistoryStep(ctx_, undo_->current());
    documentChanged(ChangeReason::Edit);
    return okStatus();
}

Status SessionState::mergeLastUndo(const std::string& labelKey, const std::string& labelName) {
    if (groupDepth_ > 0) return apiError("API_GROUP_OPEN");
    if (!undo_->mergeLast(labelKey, labelName)) return apiError("UNDO_EMPTY");
    return okStatus();
}

void SessionState::copyDocumentOf(const SessionState& src) {
    path_ = src.path_;
    linksFrom_ = src.linksFrom_;
    libraryDirs_ = src.libraryDirs_;
    catalog_ = src.catalog_;
    solutionCatalog_ = src.solutionCatalog_;
    libraryTranslations_ = src.libraryTranslations_;
    cacheDir_ = src.cacheDir_;
    cacheMaxBytes_ = src.cacheMaxBytes_;
    reset(doc::Document(src.doc()),  true);
    ctx_ = src.ctx_;
    sketchEntry_ = src.sketchEntry_;
    runMirroredHooks(src);
}

Status SessionState::adoptDocumentOf(const SessionState& src, const std::string& labelKey) {
    if (groupDepth_ > 0) return apiError("API_GROUP_OPEN");
    if (drag_) return apiError("API_DRAG_ACTIVE");
    ctx_ = src.ctx_;
    sketchEntry_ = src.sketchEntry_;
    openSketch_.reset();
    return commit(doc::Document(src.doc()), labelKey);
}

void SessionState::mirrorOf(const SessionState& src) {
    {
        std::lock_guard lk(mu_);
        if (regenCancel_) regenCancel_->requested = true;
        regenCancel_.reset();
        if (previewCancel_) previewCancel_->requested = true;
        previewCancel_.reset();
    }
    runner_.waitIdle(MIRROR_IDLE_WAIT_MS);
    path_ = src.path_;
    linksFrom_ = src.linksFrom_;
    libraryDirs_ = src.libraryDirs_;
    catalog_ = src.catalog_;
    solutionCatalog_ = src.solutionCatalog_;
    libraryTranslations_ = src.libraryTranslations_;
    cacheDir_ = src.cacheDir_;
    cacheMaxBytes_ = src.cacheMaxBytes_;
    embedGeometry_ = src.embedGeometry_;
    if (links_.size() != src.links_.size() || linksEpoch_ != src.linksEpoch_) ++linksEpoch_;
    links_ = src.links_;
    linkStats_ = src.linkStats_;
    folderScanned_ = src.folderScanned_;
    undo_ = std::make_unique<doc::UndoStack>(doc::Snapshot{src.docPtr(), "", src.ctx_});
    if (src.modified()) undo_->markUnsaved();
    else undo_->markSaved();
    savedMark_ = 0;
    ctx_ = src.ctx_;
    sketchEntry_ = src.sketchEntry_;
    connectionEditing_ = src.connectionEditing_;
    openSketch_.reset();
    drag_.reset();
    groupDepth_ = 0;
    groupPushed_ = false;
    revision_ = src.revision_;
    {
        std::scoped_lock lk(mu_, src.mu_);
        currentRevision_ = src.currentRevision_;
        published_ = src.published_;
        publishedDoc_ = src.publishedDoc_;
        publishedEntries_ = src.publishedEntries_;
        ghostStates_ = src.ghostStates_;
        tessCache_.shareWith(src.tessCache_);
        nextPreview_ = src.nextPreview_;
        previewId_ = src.previewId_;
        preview_ = src.preview_;
    }
    runMirroredHooks(src);
}

Status SessionState::adoptStepOf(const SessionState& src, const std::string& labelKey) {
    if (groupDepth_ > 0) return apiError("API_GROUP_OPEN");
    if (drag_) return apiError("API_DRAG_ACTIVE");
    const doc::DocumentPtr theirs = src.docPtr();
    const bool step = src.undo_->canUndo();
    ctx_ = src.ctx_;
    sketchEntry_ = src.sketchEntry_;
    if (theirs == docPtr()) return okStatus();
    openSketch_.reset();
    if (!step) {
        undo_->replaceCurrentService(*theirs);
        documentChanged(ChangeReason::Service);
        return okStatus();
    }
    const bool one = src.undo_->index() == 1;
    return commit(doc::Document(*theirs), one ? src.undo_->undoLabel() : labelKey, {}, {}, false, one ? src.undo_->undoLabelName() : std::string());
}

Result<regen::StatePtr> SessionState::shownState() const {
    if (!doc().active().isAssembly()) return stateOf(StateRef::final());
    const regen::AssemblyPtr a = assembly();
    if (!a) return Error("API_STATE_UNAVAILABLE");
    std::lock_guard lk(shownMu_);
    if (shownCache_.first == a && shownCache_.second) return shownCache_.second;
    auto st = std::make_shared<regen::PartState>();
    for (const auto& e : a->instances) {
        if (!e.state || e.hidden || e.suppressed || e.error) continue;
        regen::appendInstanceState(k_, *st, e.path, *e.state, e.world);
    }
    shownCache_ = {a, st};
    return shownCache_.second;
}

std::optional<UndoLabel> SessionState::undoLabel() const {
    if (!undo_->canUndo()) return std::nullopt;
    const std::string n = undo_->undoLabelName();
    return UndoLabel{undo_->undoLabel(), n.empty() ? std::map<std::string, std::string>{} : std::map<std::string, std::string>{{"name", n}}};
}

std::optional<UndoLabel> SessionState::redoLabel() const {
    if (!undo_->canRedo()) return std::nullopt;
    const std::string n = undo_->redoLabelName();
    return UndoLabel{undo_->redoLabel(), n.empty() ? std::map<std::string, std::string>{} : std::map<std::string, std::string>{{"name", n}}};
}

void SessionState::beginGroup(const std::string& labelKey) {
    if (groupDepth_++ == 0) {
        groupLabel_ = labelKey;
        groupPushed_ = false;
    }
}

Status SessionState::endGroup() {
    if (groupDepth_ == 0) return apiError("API_NO_GROUP");
    if (--groupDepth_ == 0) groupPushed_ = false;
    return okStatus();
}

SessionState::UndoGroup::UndoGroup(SessionState& s, const std::string& labelKey)
    : s_(s), pushedBefore_(s.groupDepth_ > 0 && s.groupPushed_), revisionBefore_(s.revision_), ctx_(s.ctx_) {
    if (pushedBefore_) before_ = s.undo_->current();
    s.beginGroup(labelKey);
}

SessionState::UndoGroup::~UndoGroup() {
    if (open_) close(false);
}

void SessionState::UndoGroup::close(bool ok) {
    if (!open_) return;
    open_ = false;
    if (!ok && s_.revision_ != revisionBefore_) {
        bool changed = false;
        if (s_.groupPushed_ && !pushedBefore_) {
            changed = s_.undo_->dropCurrent();
            s_.groupPushed_ = false;
        } else if (before_) {
            s_.undo_->replaceCurrent(*before_);
            changed = true;
        }
        s_.ctx_ = ctx_;
        if (changed) s_.documentChanged(ChangeReason::Edit);
    }
    s_.endGroup();
}

namespace {
std::string definitionOperation(const Json& definition) { return doc::definitionNameOperation(definition); }

std::string ownerOf(const doc::Feature& f) {
    const auto* g = f.refGeom();
    return g && g->def().contains("owner") && g->def()["owner"].is_string() ? g->def()["owner"].get<std::string>() : std::string();
}

bool substituteAux(Json& j, const std::vector<std::string>& ids) {
    if (j.is_object()) {
        if (j.size() == 1 && j.contains("aux")) {
            if (!j["aux"].is_number_integer() || j["aux"].get<long long>() < 0 || j["aux"].get<size_t>() >= ids.size()) return false;
            j = Json{{"feature", ids[j["aux"].get<size_t>()]}};
            return true;
        }
        for (auto it = j.begin(); it != j.end(); ++it)
            if (!substituteAux(it.value(), ids)) return false;
    } else if (j.is_array()) {
        for (auto& x : j)
            if (!substituteAux(x, ids)) return false;
    }
    return true;
}

}

void dropUnusedOwned(doc::Document& nd, const std::string& owner) {
    auto& feats = nd.active().features();
    for (bool changed = true; changed;) {
        changed = false;
        for (size_t i = 0; i < feats.size(); ++i) {
            if (ownerOf(*feats[i]) != owner) continue;
            const std::string id = feats[i]->id();
            bool used = false;
            for (const auto& f : feats)
                if (f->id() != id && doc::featureDependencies(*f).count(id)) used = true;
            for (const auto& s : nd.active().sections())
                if (s.plane && s.plane->is_object() && s.plane->contains("feature") && (*s.plane)["feature"] == id) used = true;
            auto& rb = nd.active().rollback();
            if (used) continue;
            if (rb.kind == doc::Rollback::Kind::After && rb.feature == id)
                rb = i == 0 ? doc::Rollback{doc::Rollback::Kind::Start, {}} : doc::Rollback{doc::Rollback::Kind::After, feats[i - 1]->id()};
            feats.erase(feats.begin() + long(i));
            changed = true;
            break;
        }
    }
}

Status SessionState::insertAux(doc::Document& nd, const std::vector<Json>& aux, const std::vector<std::string>& ids, const std::string& owner,
                          int pos) {
    for (size_t i = 0; i < aux.size(); ++i) {
        Json ad = aux[i];
        if (!ad.is_object() || !ad.contains("type") || (ad["type"] != "plane" && ad["type"] != "axis"))
            return invalidDefinition("aux type", "/aux/" + std::to_string(i) + "/type");
        if (!substituteAux(ad, ids)) return invalidDefinition("aux index", "/aux/" + std::to_string(i));
        ad["owner"] = owner;
        if (auto st = checkAssemblyFeature(ad); !st) return st;
        const std::string name = doc::defaultFeatureName(nd.active(), featureTypeFromName(ad["type"]), std::string());
        auto fj = featureJsonFromDefinition(ad, ids[i], name, false);
        if (!fj) return fj.error();
        if (auto st = checkDefinitionRefs(nd, ad, ids[i], pos + int(i)); !st) return st;
        auto r = applyFeatureJson(nd, ids[i], *fj, pos + int(i), false);
        if (!r) return r.error();
        nd = std::move(*r);
    }
    return okStatus();
}

Result<std::string> SessionState::addFeature(const Json& definitionIn, const std::vector<Json>& aux,
                                             std::map<std::string, std::string>* ids) {
    if (auto s = checkNoDrag(); !s) return s.error();
    if (auto s = requireFeatureHost(); !s) return s.error();
    doc::Document nd = doc();
    std::vector<std::string> auxIds;
    for (size_t i = 0; i < aux.size(); ++i) auxIds.push_back(doc::allocate(nd, doc::IdKind::Feature));
    Json definition = definitionIn;
    if (!substituteAux(definition, auxIds)) return invalidDefinition("aux index", "/aux");
    if (auto s = checkAssemblyFeature(definition); !s) return s.error();
    int pos = insertionIndex(nd.active());
    const bool markerAtEnd = nd.active().rollback().kind == doc::Rollback::Kind::End;
    const std::string id = doc::allocate(nd, doc::IdKind::Feature);
    if (auto s = insertAux(nd, aux, auxIds, id, pos); !s) return s.error();
    pos += int(aux.size());
    if (!definition.is_object() || !definition.contains("type") || !definition["type"].is_string())
        return invalidDefinition("type required", "/type");
    if (definition["type"] == "connectionCut") return invalidDefinition("type", "/type");
    if (definition["type"] == "sketch3d")
        if (auto s = assignSketch3dIds(nd, definition, nullptr, ids); !s) return s.error();
    const std::string name = doc::defaultFeatureName(nd.active(), featureTypeFromName(definition["type"]), definitionOperation(definition));
    auto fj = featureJsonFromDefinition(definition, id, name, false);
    if (!fj) return fj.error();
    if (auto s = checkDefinitionRefs(nd, definition, id, pos); !s) return s.error();
    auto r = applyFeatureJson(nd, id, *fj, pos, false);
    if (!r) return r.error();
    if (!markerAtEnd) r->active().rollback() = {doc::Rollback::Kind::After, id};
    std::vector<std::string> touched;
    if (definition["type"] == "sketch") touched.push_back(id);
    if (auto s = commit(std::move(*r), "undo.addFeature", touched, id); !s) return s.error();
    return id;
}

Status SessionState::deleteFeature(const std::string& id) {
    if (auto s = checkNoDrag(); !s) return s;
    if (auto s = requireFeatureHost(); !s) return s;
    doc::Document nd = doc();
    auto& el = nd.active();
    const int pos = el.indexOf(id);
    if (pos < 0) return notFound(id);
    if (auto s = checkOwnedFeature(id, true); !s) return s;
    const bool connection = el.isAssembly() && (el.features()[size_t(pos)]->type() == doc::FeatureType::Connection ||
                                                el.features()[size_t(pos)]->type() == doc::FeatureType::Hole ||
                                                el.features()[size_t(pos)]->type() == doc::FeatureType::TabSlot);
    if (el.rollback().kind == doc::Rollback::Kind::After && el.rollback().feature == id) {
        if (pos == 0) el.rollback() = {doc::Rollback::Kind::Start, {}};
        else el.rollback() = {doc::Rollback::Kind::After, el.features()[pos - 1]->id()};
    }
    el.features().erase(el.features().begin() + pos);
    dropUnusedOwned(nd, id);
    if (ctx_ && *ctx_ == id) ctx_.reset();
    if (connection) materializeConnections(nd, {id});
    return commit(std::move(nd), "undo.deleteFeature", {}, id);
}

Result<Sketch3dPreview> SessionState::sketch3dPreview(const PreviewId& id) const {
    std::shared_ptr<const PreviewData> p;
    {
        std::lock_guard lk(mu_);
        p = preview_;
    }
    if (!p || p->id != id || !p->state) return notFound(id);
    const auto it = p->state->sketches.find(p->feature);
    if (it == p->state->sketches.end() || !it->second.space) return notFound(id);
    Sketch3dPreview out;
    out.status = it->second.result.status;
    out.dof = it->second.result.dof.value_or(0);
    for (const auto& [pid, at] : it->second.space->points) {
        const auto r = p->renamed.find(pid);
        out.points[r != p->renamed.end() ? r->second : pid] = at;
    }
    return out;
}

Result<PreviewId> SessionState::previewFeature(const Json& definitionIn, const std::optional<std::string>& editing, const std::vector<Json>& aux) {
    if (auto s = requireFeatureHost(); !s) return s.error();
    doc::Document d = doc();
    std::vector<std::string> auxIds;
    for (size_t i = 0; i < aux.size(); ++i) auxIds.push_back(doc::allocate(d, doc::IdKind::Feature));
    Json definition = definitionIn;
    if (!substituteAux(definition, auxIds)) return invalidDefinition("aux index", "/aux");
    if (auto s = checkAssemblyFeature(definition); !s) return s.error();
    if (!aux.empty()) {
        const int at = editing ? d.active().indexOf(*editing) : insertionIndex(d.active());
        if (at < 0) return notFound(*editing);
        const std::string owner = editing ? *editing : "f" + std::to_string(d.counters().feature);
        if (auto st = insertAux(d, aux, auxIds, owner, at); !st) return st.error();
        if (!editing && d.active().rollback().kind == doc::Rollback::Kind::After) d.active().rollback().feature = auxIds.back();
    }
    doc::Document work = d;
    std::string id;
    int pos = 0;
    std::string name;
    bool replace = false;
    if (editing) {
        pos = d.active().indexOf(*editing);
        if (pos < 0) return notFound(*editing);
        id = *editing;
        name = d.active().features()[pos]->name();
        replace = true;
    } else {
        pos = insertionIndex(d.active());
        id = doc::allocate(work, doc::IdKind::Feature);
        if (!definition.is_object() || !definition.contains("type") || !definition["type"].is_string())
            return invalidDefinition("type required", "/type");
        name = doc::defaultFeatureName(d.active(), featureTypeFromName(definition["type"]), definitionOperation(definition));
    }
    std::map<std::string, std::string> renamed;
    if (definition.is_object() && definition.value("type", std::string()) == "sketch3d") {
        const doc::Feature* old = editing ? d.active().features()[pos].get() : nullptr;
        if (auto s = assignSketch3dIds(work, definition, old && old->pattern() ? &old->pattern()->def() : nullptr, &renamed); !s) return s.error();
    }
    auto fj = featureJsonFromDefinition(definition, id, name, false);
    if (!fj) return fj.error();
    if ((*fj)["type"] == "connectionCut") return invalidDefinition("type", "/type");
    if (editing && (*fj)["type"] != doc::featureTypeName(d.active().features()[pos]->type()))
        return invalidDefinition("type cannot change", "/type");
    if (auto s = checkDefinitionRefs(d, definition, id, pos); !s) return s.error();
    auto withF = applyFeatureJson(work, id, *fj, pos, replace);
    if (!withF) return withF.error();

    const PreviewId pid = "p" + std::to_string(nextPreview_++);
    auto cancel = std::make_shared<Cancel>();
    {
        std::lock_guard lk(mu_);
        if (previewCancel_) previewCancel_->requested = true;
        previewCancel_ = cancel;
        previewId_ = pid;
        preview_.reset();
    }
    auto docWith = std::make_shared<const doc::Document>(std::move(*withF));
    const uint64_t rev = revision_;
    Job job;
    job.kind = Job::Kind::Preview;
    job.cancel = cancel;
    std::map<std::string, std::string> back;
    for (const auto& [from, to] : renamed) back[to] = from;
    job.run = [this, docWith, pos, pid, rev, id, back](const Cancel* c) {
        if (cancelled(c)) return;
        doc::Document before = *docWith;
        auto& el = before.active();
        if (pos == 0) el.rollback() = {doc::Rollback::Kind::Start, {}};
        else el.rollback() = {doc::Rollback::Kind::After, el.features()[pos - 1]->id()};
        auto pr = regen_.regenerate(before, rev, c, false);
        if (!pr) return;
        uint64_t key = regen::Rebuild::initialKey();
        for (int i = 0; i < pos; ++i) {
            const doc::Feature& f = *el.features()[i];
            if (f.suppressed()) continue;
            key = regen::Rebuild::evaluatorKey(before, f, key, pr->variables);
        }
        const doc::Feature& f = *docWith->active().features()[pos];
        auto r = regen_.evaluateFeature(*docWith, f, pos, pr->final, key, pr->variables, c);
        if (!r) return;
        auto data = std::make_shared<PreviewData>();
        data->id = pid;
        data->feature = id;
        data->renamed = back;
        data->state = (*r)->stateOut;
        data->after = pr->after;
        PreviewResult res;
        res.revision = rev;
        res.status = (*r)->status;
        res.messages = (*r)->messages;
        if (!(*r)->tool.null() && res.status != regen::FeatureStatus::Error) {
            auto ts = std::make_shared<regen::PartState>();
            regen::Body b;
            b.id = "tool";
            b.shape = (*r)->tool;
            ts->bodies.push_back(b);
            const regen::ToolEntry* single = nullptr;
            if (f.type() == doc::FeatureType::Pattern && !(*r)->stateOut->tools.count(f.id() + "#2"))
                if (auto it = (*r)->stateOut->tools.find(f.id()); it != (*r)->stateOut->tools.end()) single = &it->second;
            std::vector<naming::NamedBody> nb{{b.id, b.shape, single ? single->bases : std::vector<std::string>{}}};
            ts->names = naming::computeNames(k_, nb);
            data->tool = ts;
            res.hasTool = true;
        }
        {
            std::lock_guard lk(mu_);
            if (cancelled(c) || previewId_ != pid) return;
            preview_ = data;
        }
        if (cb_.onPreview) cb_.onPreview(pid, res);
    };
    runner_.enqueue(std::move(job));
    return pid;
}

void SessionState::cancelPreview() {
    std::lock_guard lk(mu_);
    if (previewCancel_) previewCancel_->requested = true;
    previewCancel_.reset();
    previewId_.clear();
    preview_.reset();
}

DocumentInfo SessionState::document() const {
    return {docPtr(), revision_, modified()};
}

PartResultPtr SessionState::regenResult() const {
    std::lock_guard lk(mu_);
    return published_;
}

expr::VariableTable SessionState::sketchVariables(const doc::Document& d, const std::string& featureId) const {
    const PartResultPtr last = regenResult();
    return regen::variablesBefore(d, featureId, regen::documentVariables(d), last.get());
}

Result<FeatureStatusInfo> SessionState::featureStatus(const std::string& id) const {
    if (doc().active().indexOf(id) < 0) return notFound(id);
    FeatureStatusInfo out;
    PartResultPtr pr = regenResult();
    if (!pr) return out;
    auto it = pr->featureStatus.find(id);
    if (it == pr->featureStatus.end()) return out;
    out.evaluated = true;
    out.status = it->second.status;
    out.messages = it->second.messages;
    return out;
}

std::map<std::string, int> SessionState::regenStats() const {
    std::lock_guard lk(mu_);
    return stats_;
}

std::map<std::string, double> SessionState::regenTimings() const {
    std::lock_guard lk(mu_);
    return timings_;
}

Result<Plane> SessionState::sketchFrame(const doc::Feature& f) const {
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

std::optional<sketch::SketchData> SessionState::withProjections(const doc::Document& d, const doc::Feature& f) const {
    return withProjections(d, f, *f.sketchData());
}

std::map<std::string, std::string> SessionState::addWeakBases(const doc::Document& d, const doc::Feature& f, sketch::SketchData& sd,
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

bool SessionState::refreshFormulas(const doc::Document& d, const doc::Feature& f, sketch::SketchData& sd, const expr::VariableTable& vars,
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

std::optional<sketch::SketchData> SessionState::withProjections(const doc::Document& d, const doc::Feature& f,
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

regen::StatePtr SessionState::sketchBeforeState(int idx) const {
    const doc::Document& d = doc();
    PartResultPtr pr = regenResult();
    if (!pr || idx < 0) return nullptr;
    const doc::Feature& f = *d.active().features()[size_t(idx)];
    if (idx == 0) return sketchRefsState(k_, f, pr->initial);
    auto a = pr->after.find(d.active().features()[idx - 1]->id());
    return a != pr->after.end() ? sketchRefsState(k_, f, a->second) : nullptr;
}

Result<std::shared_ptr<const std::vector<regen::BodyTarget>>> SessionState::sketchBodyTargets(const std::string& sketchId) const {
    const doc::Document& d = doc();
    const int idx = d.active().indexOf(sketchId);
    if (idx < 0) return notFound(sketchId);
    const doc::Feature& f = *d.active().features()[idx];
    if (!f.sketchData()) return Error("API_NOT_SKETCH").with("id", sketchId);
    const regen::StatePtr before = sketchBeforeState(idx);
    auto frame = sketchFrame(f);
    if (!frame) return frame.error();
    if (!before) return std::make_shared<const std::vector<regen::BodyTarget>>();
    std::lock_guard<std::mutex> lk(mu_);
    auto& c = bodyTargetsCache_;
    if (c.targets && c.state == before && c.frame.origin == frame->origin && c.frame.x == frame->x && c.frame.y == frame->y)
        return c.targets;
    c.state = before;
    c.frame = *frame;
    c.targets = std::make_shared<const std::vector<regen::BodyTarget>>(regen::bodyTargets(*frame, *before, k_));
    return c.targets;
}

Result<std::vector<std::optional<sketch::Projection>>> SessionState::projectionPreview(const std::string& sketchId,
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

Result<std::vector<std::string>> SessionState::sketchEdgeContour(const std::string& sketchId, const std::string& edge) const {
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

Result<std::vector<std::string>> SessionState::sketchFaceEdges(const std::string& sketchId, const std::string& face) const {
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

Result<SketchState> SessionState::sketchState(const std::string& featureId) const {
    const doc::Document& d = doc();
    const int idx = d.active().indexOf(featureId);
    if (idx < 0) return notFound(featureId);
    const doc::Feature& f = *d.active().features()[idx];
    if (!f.sketchData()) return Error("API_NOT_SKETCH").with("id", featureId);
    auto complete = [&](SketchState st) -> SketchState {
        const PartResultPtr pr = regenResult();
        if (!pr) return st;
        auto add = [](std::vector<Error>& list, const Error& e) {
            for (const auto& x : list)
                if (x.code == e.code && x.params == e.params) return;
            list.push_back(e);
        };
        if (const auto fs = pr->featureStatus.find(featureId); fs != pr->featureStatus.end())
            for (const auto& m : fs->second.messages)
                if (m.error && m.e.code == "REGEN_REF_LOST") add(st.result.errors, m.e);
        for (const auto& e : f.sketchData()->entities) {
            if (!e.formula || e.formula->curve.empty()) continue;
            const auto cs = pr->featureStatus.find(e.formula->curve);
            if (cs == pr->featureStatus.end()) continue;
            for (const auto& m : cs->second.messages)
                if (m.e.code == "PARAM_LIMITS_RADIANS") {
                    Error w = m.e;
                    w.with("curve", e.formula->curve).with("id", e.id);
                    add(st.result.messages, w);
                }
        }
        return st;
    };
    if (ctx_ && *ctx_ == featureId) {
        if (!openSketch_ || openSketch_->revision != revision_) {
            auto frame = sketchFrame(f);
            if (!frame) return frame.error();
            SketchState st;
            st.revision = revision_;
            st.frame = *frame;
            const sketch::SketchData sd = withProjections(d, f).value_or(*f.sketchData());
            const auto values = regen::dimensionValues(sd, sketchVariables(d, f.id()), regen::documentUnits(d),
                                                       "/elements/" + std::to_string(d.activeIndex()) + "/features/" + std::to_string(idx));
            st.result = sketch::solveKeeping(sd, values);
            st.projections = sd.projections;
            st.underlay = f.sketchData()->underlay;
            if ((st.result.status == sketch::SketchStatus::UnderConstrained ||
                 st.result.status == sketch::SketchStatus::OverConstrainedRedundant) &&
                st.result.dof && *st.result.dof > 0) {
                sketch::SketchData sw = sd;
                sketch::SolvedState stw = st.result.state;
                const auto vertexBases = addWeakBases(d, f, sw, stw);
                sketch::WeakSet ws = sketch::weakConstraints(sw, stw, values);
                for (const auto* list : {&ws.items, &ws.auxiliary})
                    for (const auto& c : *list)
                        for (const auto& r : c.refs)
                            if (const auto b = vertexBases.find(r); b != vertexBases.end()) {
                                st.weakBases[r] = b->second;
                                if (const auto p = stw.points.find(r); p != stw.points.end()) st.result.state.points[r] = p->second;
                                else st.projections[r] = sw.projections.at(r);
                            }
                st.weak = std::move(ws.items);
                for (auto& c : ws.auxiliary) {
                    st.weakAuxiliary.insert(c.id);
                    st.weak.push_back(std::move(c));
                }
                st.weakDof = ws.dof;
                for (const auto& [id, v] : ws.values) st.result.reference[id] = v;
            }
            if (idx > 0 && !sketchBeforeState(int(idx)) && !drag_) return complete(std::move(st));
            const_cast<SessionState*>(this)->openSketch_ = st;
        }
        if (drag_) {
            SketchState st = *openSketch_;
            st.result.state = drag_->state;
            for (const auto& [id, src] : st.weakBases)
                if (const auto p = openSketch_->result.state.points.find(id); p != openSketch_->result.state.points.end()) st.result.state.points[id] = p->second;
            st.result.reference = drag_->reference;
            sketch::SketchData measured = drag_->data;
            sketchcore::addWeakBaseEntities(measured, st);
            for (const auto& [id, v] : sketch::measureWeak(measured, st.result.state, st.weak)) st.result.reference[id] = v;
            st.result.profiles = sketch::regions(drag_->data, drag_->state);
            return complete(std::move(st));
        }
        return complete(*openSketch_);
    }
    PartResultPtr pr = regenResult();
    if (!pr || !pr->final) return Error("API_STATE_UNAVAILABLE").with("detail", std::string("no regeneration result"));
    auto it = pr->final->sketches.find(featureId);
    if (it == pr->final->sketches.end())
        return Error("API_STATE_UNAVAILABLE").with("detail", std::string("sketch not evaluated"));
    SketchState out;
    out.revision = pr->revision;
    out.frame = it->second.frame;
    out.result = it->second.result;
    out.projections = it->second.projections;
    out.underlay = f.sketchData()->underlay;
    return complete(std::move(out));
}

Result<regen::StatePtr> SessionState::stateOf(const StateRef& ref) const {
    std::lock_guard lk(mu_);
    auto unavailable = [](const char* d) { return Error("API_STATE_UNAVAILABLE").with("detail", std::string(d)); };
    switch (ref.kind) {
        case StateRef::Kind::Initial:
            if (!published_) return unavailable("no regeneration result");
            return published_->initial;
        case StateRef::Kind::Final:
            if (!published_) return unavailable("no regeneration result");
            return published_->final;
        case StateRef::Kind::After: {
            if (published_) {
                auto it = published_->after.find(ref.id);
                if (it != published_->after.end()) return it->second;
            }
            if (preview_) {
                auto it = preview_->after.find(ref.id);
                if (it != preview_->after.end()) return it->second;
            }
            return unavailable("feature state not available");
        }
        case StateRef::Kind::Preview:
            if (!preview_ || preview_->id != ref.id) return unavailable("preview not available");
            return preview_->state;
        case StateRef::Kind::PreviewTool:
            if (!preview_ || preview_->id != ref.id || !preview_->tool) return unavailable("preview tool not available");
            return preview_->tool;
        case StateRef::Kind::Flat: {
            if (!published_ || !published_->final) return unavailable("no regeneration result");
            regen::StatePtr src = published_->final;
            if (!ref.id.empty()) {
                src = nullptr;
                if (auto it = published_->after.find(ref.id); it != published_->after.end()) src = it->second;
                else if (preview_)
                    if (auto jt = preview_->after.find(ref.id); jt != preview_->after.end()) src = jt->second;
                if (!src) return unavailable("feature state not available");
            }
            auto flat = regen::flatState(k_, src);
            if (!flat) return unavailable("no flat pattern");
            return flat;
        }
    }
    return unavailable("?");
}

Result<exchange::BodyMesh> bodyMesh(const kernel::Kernel& k, const regen::PartState& st, int bodyIndex,
                              const kernel::TessParams& params, const Cancel* cancel) {
    const regen::Body& b = st.bodies.at(bodyIndex);
    auto t = kernel::tessellation(k).tessellate(b.shape, params, cancel);
    if (!t) return t.error();
    std::map<int, std::string> faceName, edgeName, vertexName;
    for (const auto& f : st.names.faces)
        if (f.body == bodyIndex) faceName[f.face] = f.full;
    for (const auto& e : st.names.edges)
        if (e.body == bodyIndex) edgeName[e.logical] = e.full;
    for (const auto& v : st.names.vertices)
        if (v.body == bodyIndex) vertexName[v.vertex] = v.full;
    auto nameOf = [](const std::map<int, std::string>& m, int i) {
        auto it = m.find(i);
        return it != m.end() ? it->second : std::string("?") + std::to_string(i);
    };
    MeshNames names;
    names.face = [&](int f) { return nameOf(faceName, f); };
    names.edge = [&](int e) { return nameOf(edgeName, e); };
    names.vertex = [&](int v) -> std::optional<std::string> { return nameOf(vertexName, v); };
    return assembleBodyMesh(b.id, params.chordTol, *t, names);
}

Result<exchange::BodyMesh> SessionState::tessellation(const std::string& bodyId, const StateRef& ref,
                                           const kernel::TessParams& params, double acceptChordTol) {
    auto st = stateOf(ref);
    if (!st) return st.error();
    const auto& bodies = (*st)->bodies;
    auto it = std::find_if(bodies.begin(), bodies.end(), [&](const regen::Body& b) { return b.id == bodyId; });
    if (it == bodies.end()) return notFound(bodyId);
    if (auto s = checkChordTol(params.chordTol); !s) return s.error();
    const TessCache::Key key{*st, bodyId, params.chordTol, params.angleTol};
    if (auto cached = tessCache_.get(key, acceptChordTol)) return *cached;
    if (auto stored = storedMesh(*st, bodyId, params.chordTol, params.angleTol)) return *stored;
    auto m = bodyMesh(k_, **st, static_cast<int>(it - bodies.begin()), params);
    if (!m) return m.error();
    tessCache_.counted();
    tessCache_.put(key, *m);
    return m;
}

constexpr size_t REGION_LIST_MAX = 20;

Result<RegionMesh> SessionState::regionMesh(const std::string& sketchFeatureId, const std::string& regionId,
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

Result<sketch::TrimPlan> SessionState::sketchTrimPreview(const std::string& curve, const Point2& pick) const {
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

kernel::TessParams SessionState::stlDefaultTolerances() const {
    BBox3 bb;
    bb.setEmpty();
    if (auto st = stateOf(StateRef::final()))
        for (const auto& b : (*st)->bodies) bb.extend(kernel::measure(k_).bbox(b.shape));
    return exchange::tessParams({}, bb);
}

const Json& SessionState::holeTables() { return regen::holeTables(); }
const Json& SessionState::threadTables() { return regen::threadTables(); }
const Json& SessionState::materialLibrary() { return regen::materialLibrary(); }
Json SessionState::documentMaterial(const Json& record) {
    Json m = record;
    m.erase("standard");
    m.erase("analogs");
    m.erase("approximate");
    return m;
}

const std::map<std::string, std::string>& builtinNameBases() { return doc::builtinNameBases(); }

}
