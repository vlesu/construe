// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_drawing/host.h"

#include "api_drawing/session_models.h"

#include "base_error/cancel.h"
#include "base_geom/math.h"
#include "base_util/files.h"
#include "base_util/strings.h"
#include "base_util/thread.h"
#include "base_error/log.h"
#include "doc/document_io.h"
#include "doc/naming.h"
#include "doc/traverse.h"
#include "doc/types.h"
#include "drawing_annotate/compose.h"
#include "drawing_cut/frame_cut_list.h"
#include "kernel/kernel_measure.h"
#include "regen/part_queries.h"
#include "regen/rebuild.h"
#include "sketch/sketch.h"

#include <algorithm>
#include <atomic>
#include <set>
#include <thread>

namespace construe::api_drawing {

namespace {

constexpr const char* THEME = "drawing";
constexpr uint32_t DRAWING_CACHE_SECTION_FORMAT = 1;
constexpr double VIEW_PLANE_FOLLOW_TOL = 1e-9;

std::atomic<uint64_t> g_presentation{0};
std::atomic<size_t> g_drawingThreads{0};

DrawingData* existingData(const Session& s) {
    return static_cast<DrawingData*>(ThemeHost(const_cast<Session&>(s)).themeData(THEME));
}

Result<std::pair<Vec3, Vec3>> planeAxes(const kernel::Kernel& k, const std::function<Result<regen::StatePtr>()>& stateOf,
                                        const Json& plane) {
    auto bad = [] { return invalidDefinition("plane"); };
    if (!plane.is_object()) return bad();
    std::optional<Plane> pl;
    if (plane.contains("datum")) {
        if (!plane["datum"].is_string()) return bad();
        pl = sketch::datumPlane(plane["datum"].get<std::string>());
    } else {
        auto st = stateOf();
        if (!st) return st.error();
        if (!*st) return bad();
        if (plane.contains("feature") && plane["feature"].is_string()) {
            const auto it = (*st)->planes.find(plane["feature"].get<std::string>());
            if (it != (*st)->planes.end()) pl = it->second;
        } else if (plane.contains("face") && plane["face"].is_string()) {
            std::vector<regen::Message> warnings;
            auto r = regen::sketchPlaneOnFace(plane["face"].get<std::string>(), **st, k, warnings);
            if (!r) return r.error();
            pl = *r;
        }
    }
    if (!pl || !(pl->normal.norm() > 0)) return bad();
    const Vec3 n = pl->normal.normalized();
    Vec3 u = Vec3::UnitY() - Vec3::UnitY().dot(n) * n;
    if (u.norm() < 1e-9) u = (n.y() > 0 ? -1.0 : 1.0) * Vec3::UnitZ();
    return std::pair{n, u.normalized()};
}

bool sameRequest(const SessionModels::Request& a, const SessionModels::Request& b) {
    return a.key && b.key && a.section == b.section && a.body == b.body && (!a.section || (a.origin == b.origin && a.toolKey == b.toolKey)) &&
           *a.key == *b.key;
}

struct HooksInstaller {
    HooksInstaller() { installDrawingHooks(); }
};
const HooksInstaller g_hooks;

}

DrawingData& drawingData(Session& s) {
    return static_cast<DrawingData&>(ThemeHost(s).themeData(THEME, [] { return std::make_unique<DrawingData>(); }));
}

void installDrawingHooks() {
    ThemeHooks h;
    h.theme = THEME;
    h.beforePublish = [](Session& s, const doc::Document& d, const regen::PartResult& r, const std::string& self, const Cancel* c) {
        return !d.active().isDrawing() || precomputeDrawing(s, d, r, self, c);
    };
    h.published = [](Session& s, const PartResultPtr& r) {
        if (!r || r->models.empty()) return;
        auto& data = drawingData(s);
        std::lock_guard lk(data.mu);
        if (!(data.drawingModels && regen::sameDrawingModels(*data.drawingModels, r->models)))
            data.drawingModels = std::make_shared<const DrawingModels>(r->models);
    };
    h.sync = [](Session& s, SyncPoint at) {
        if (at == SyncPoint::Save || at == SyncPoint::EnterElement) followViewPlanes(s);
    };
    registerThemeHooks(std::move(h));
    ThemeCacheHooks ch;
    ch.theme = THEME;
    ch.write = [](Session& s, const kernel::Kernel&) {
        DrawingData* data = existingData(s);
        if (!data) return std::string();
        const auto entries = data->projCache.entries();
        if (entries.empty()) return std::string();
        CacheBytesOut o;
        o.u32(DRAWING_CACHE_SECTION_FORMAT);
        o.u32(uint32_t(entries.size()));
        for (const auto& [key, value] : entries) {
            o.u32(uint32_t(key.bodies.size()));
            for (const auto& b : key.bodies) {
                o.u64(b.body.hash), o.u64(b.body.size);
                for (double x : b.r) o.f64(x);
                for (int i = 0; i < 3; ++i) o.f64(b.t[i]);
            }
            for (int i = 0; i < 3; ++i) o.f64(key.view.toViewer[i]);
            for (int i = 0; i < 3; ++i) o.f64(key.view.up[i]);
            o.f64(key.chordTol);
            o.projection(*value);
        }
        return o.bytes();
    };
    ch.read = [](Session& s, const kernel::Kernel&, const std::string& bytes) {
        CacheBytesIn in(bytes);
        if (in.u32() != DRAWING_CACHE_SECTION_FORMAT) {
            log::warn("geometry cache section ignored: drawing: format version");
            return;
        }
        std::vector<std::pair<ProjectionCache::Key, ProjectionCache::Value>> read;
        const uint32_t n = in.u32();
        for (uint32_t e = 0; e < n && !in.failed(); ++e) {
            ProjectionCache::Key key;
            const uint32_t nb = in.u32();
            for (uint32_t i = 0; i < nb && !in.failed(); ++i) {
                ProjectionCache::PlacedKey b;
                b.body.hash = in.u64(), b.body.size = in.u64();
                for (double& x : b.r) x = in.f64();
                for (int j = 0; j < 3; ++j) b.t[j] = in.f64();
                key.bodies.push_back(b);
            }
            for (int j = 0; j < 3; ++j) key.view.toViewer[j] = in.f64();
            for (int j = 0; j < 3; ++j) key.view.up[j] = in.f64();
            key.chordTol = in.f64();
            read.emplace_back(std::move(key), std::make_shared<const kernel::HlrProjection>(in.projection()));
        }
        if (!in.done()) {
            log::warn("geometry cache section ignored: drawing: invalid");
            return;
        }
        auto& cache = drawingData(s).projCache;
        for (auto it = read.rbegin(); it != read.rend(); ++it) cache.put(std::move(it->first), std::move(it->second));
    };
    registerThemeCacheHooks(std::move(ch));
    ThemeSessionHooks sh;
    sh.theme = THEME;
    sh.documentReplaced = [](Session& s) {
        DrawingData* data = existingData(s);
        if (!data) return;
        data->projCache.memo().clear();
        std::lock_guard lk(data->mu);
        data->drawingModels.reset();
    };
    sh.mirrored = [](const Session& src, Session& mirror) {
        const DrawingData* from = existingData(src);
        if (!from) return;
        auto& to = drawingData(mirror);
        to.drawingNameTemplate = from->drawingNameTemplate;
        to.cutPlanNameTemplate = from->cutPlanNameTemplate;
        to.sheetFileOptions = from->sheetFileOptions;
        to.projCache.copyEntriesOf(from->projCache);
        std::scoped_lock lk(to.mu, from->mu);
        to.drawingModels = from->drawingModels;
    };
    registerThemeSessionHooks(std::move(sh));
}

uint64_t presentationGeneration() { return g_presentation.load(); }

void presentationChanged() { ++g_presentation; }

size_t drawingThreads() {
    if (const size_t n = g_drawingThreads.load(); n != 0) return n;
    const unsigned hw = std::thread::hardware_concurrency();
    return std::clamp<size_t>(hw == 0 ? 1 : hw, 1, DRAWING_PARALLEL_MAX);
}

void setDrawingThreads(size_t n) { g_drawingThreads.store(n == 0 ? 0 : std::clamp<size_t>(n, 1, DRAWING_PARALLEL_MAX)); }

bool precomputeSheets(const kernel::Kernel& k, ProjectionCache& cache, const doc::Document& d,
                      const std::shared_ptr<const SessionModels::Models>& ms, const std::string& self, const Cancel* c,
                      const regen::LinkMap* links) {
    for (int round = 0; round < DRAWING_PRECOMPUTE_ROUNDS; ++round) {
        std::vector<SessionModels::Request> misses;
        SessionModels rec(k, ms, self, cache, false, c, links, &misses);
        for (const auto& sh : d.active().sheets()) drawing::composeSheet(d, d.active(), sh, rec);
        if (cancelled(c)) return false;
        std::vector<SessionModels::Request> todo;
        for (auto& m : misses)
            if (std::none_of(todo.begin(), todo.end(), [&](const SessionModels::Request& t) { return sameRequest(t, m); }))
                todo.push_back(std::move(m));
        if (todo.empty()) return true;
        std::atomic<size_t> next{0};
        auto work = [&] {
            for (size_t i = next++; i < todo.size(); i = next++) {
                if (cancelled(c)) return;
                const auto& q = todo[i];
                if (q.section && !q.tools.empty()) SessionModels::computeToolCut(k, cache, q.bodies, q.view, q.tools, q.key, c);
                else if (q.section) SessionModels::computeSection(k, cache, q.bodies, q.view, q.origin, q.params, q.key, c);
                else if (q.body) SessionModels::computeBodyProjection(k, cache, q.bodies, q.view, q.params, q.key, c);
                else SessionModels::computeProjection(k, cache, q.bodies, q.view, q.params, q.key, c);
            }
        };
        const size_t threads = std::min<size_t>(todo.size(), drawingThreads());
        std::vector<WorkerThread> pool;
        for (size_t t = 1; t < threads; ++t) pool.emplace_back(work);
        work();
        for (auto& t : pool) t.join();
        if (cancelled(c)) return false;
    }
    SessionModels models(k, ms, self, cache, true, c, links);
    for (const auto& sh : d.active().sheets()) drawing::composeSheet(d, d.active(), sh, models);
    return !cancelled(c);
}

DrawingHost::DrawingHost(Session& s)
    : session_(s),
      host_(s),
      data_(drawingData(s)),
      k_(host_.kernel()),
      mu_(data_.mu),
      drawingModels_(data_.drawingModels),
      projCache_(data_.projCache),
      undimMu_(data_.undimMu),
      undimCache_(data_.undimCache),
      undimComputed_(data_.undimComputed),
      sheetMu_(data_.sheetMu),
      sheetCache_(data_.sheetCache),
      sheetsComposed_(data_.sheetsComposed),
      drawingWarnings_(data_.drawingWarnings),
      sheetFileOptions_(data_.sheetFileOptions),
      drawingNameTemplate_(data_.drawingNameTemplate),
      cutPlanNameTemplate_(data_.cutPlanNameTemplate) {}

const doc::Document& DrawingHost::doc() const {
    auto d = host_.document();
    if (held_.empty() || held_.back() != d) held_.push_back(d);
    return *held_.back();
}

Status DrawingHost::requireDrawing() const {
    if (!doc().active().isDrawing()) return notDrawing(doc().active().id());
    return okStatus();
}

Status DrawingHost::commit(doc::Document nd, const std::string& labelKey, std::vector<std::string> touchedSketches,
                           const std::string& subject) {
    CommitOptions o;
    o.subject = subject;
    o.touchedSketches = std::move(touchedSketches);
    return host_.commit(std::move(nd), labelKey, o);
}

const doc::Element* DrawingHost::modelOf(const std::string& file, const std::string& element) const {
    return api::modelElement(doc(), &links(), file.empty() ? file : regen::linkPath(regen::parentDir(selfPath()), file), element);
}

Result<std::string> DrawingHost::addDrawing() {
    if (auto s = checkNoDrag(); !s) return s.error();
    if (auto c = host_.editContext().sketch) return Error("API_SKETCH_OPEN").with("id", *c);
    doc::Document nd = doc();
    doc::Element e;
    e.id() = doc::allocate(nd, doc::IdKind::Element);
    e.kind() = "drawing";
    e.name() = doc::defaultElementName(nd, e.kind());
    doc::Sheet sh;
    sh.id() = doc::allocate(nd, doc::IdKind::Sheet);
    sh.name() = doc::defaultSheetName(e);
    e.sheets().push_back(std::move(sh));
    e.hatchNarrow() = true;
    const std::string id = e.id();
    nd.elements().push_back(std::move(e));
    nd.activeElement() = id;
    if (auto s = commit(std::move(nd), "undo.addElement", {}, id); !s) return s.error();
    return id;
}

Status DrawingHost::renameDrawing(const std::string& id, const std::string& name) {
    if (auto s = checkNoDrag(); !s) return s;
    doc::Document nd = doc();
    const int i = nd.elementIndex(id);
    if (i < 0) return notFound(id);
    const std::string n = trim(name);
    if (n.empty()) return Error("API_INVALID_NAME").with("name", name);
    nd.elements()[size_t(i)].name() = n;
    nd.elements()[size_t(i)].nameManual() = true;
    return commit(std::move(nd), "undo.renameElement", {}, id);
}

regen::LinkMap DrawingHost::linksOf(const doc::Document& root) const {
    regen::LinkMap links = this->links();
    const std::string self = selfPath();
    std::vector<std::pair<const doc::Document*, std::string>> queue{{&root, self}};
    for (size_t qi = 0; qi < queue.size(); ++qi) {
        const auto [D, file] = queue[qi];
        const std::string dir = regen::parentDir(file);
        std::vector<std::string> refs;
        doc::forEachFileRef(*D, [&](const std::string& f) { refs.push_back(f); });
        for (const auto& refFile : refs) {
            const bool own = doc::isLibraryRef(refFile) && file != self;
            const std::string abs = own ? regen::libraryLinkKey(file, refFile) : regen::linkPath(dir, refFile);
            if (links.count(abs)) continue;
            regen::LinkedDoc ld;
            if (doc::isLibraryRef(refFile)) {
                const doc::LibraryPart* lp = D->libraryPart(refFile.substr(std::char_traits<char>::length(doc::LIBRARY_REF_PREFIX)));
                if (!lp) continue;
                ld.keep = lp->document;
                ld.doc = lp->document.get();
                links[abs] = ld;
                if (!lp->document->libraryParts().empty()) queue.push_back({lp->document.get(), abs});
                continue;
            }
            auto pd = doc::readDocumentFile(abs);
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
            links[abs] = ld;
            if (ld.doc) queue.push_back({static_cast<const doc::Document*>(ld.doc), abs});
        }
    }
    return links;
}

Status DrawingHost::prepareViewPlane(Json& vj, const Json& def) const {
    if (vj.value("kind", std::string()) != "base") return okStatus();
    if (def.contains("plane") && !def["plane"].is_null()) {
        std::shared_ptr<const SessionModels::Models> ms;
        {
            std::lock_guard lk(mu_);
            ms = drawingModels_;
        }
        SessionModels models(k_, ms, selfPath(), projCache_, false, nullptr, &links());
        const Json ref = vj.value("ref", Json::object());
        const std::string file = ref.is_object() ? ref.value("file", std::string()) : std::string();
        const std::string element = ref.is_object() ? ref.value("element", std::string()) : std::string();
        const bool exploded = vj.value("exploded", false);
        const std::string chosen = exploded ? vj.value("explodedView", std::string()) : std::string();
        auto stateOf = [&]() -> Result<regen::StatePtr> {
            const std::string key = regen::drawingModelElement(element, exploded) + (chosen.empty() ? "" : ":" + chosen);
            auto st = models.model(file, key);
            if (st || st.error().code != drawing::VIEW_PENDING) return st;
            return viewModelStateNow(file, element, exploded, chosen);
        };
        auto axes = planeAxes(k_, stateOf, def["plane"]);
        if (!axes) return axes.error();
        vj["orientation"] = "plane";
        vj["normal"] = Json::array({axes->first.x(), axes->first.y(), axes->first.z()});
        vj["up"] = Json::array({axes->second.x(), axes->second.y(), axes->second.z()});
    } else if (def.contains("normal") && !def["normal"].is_null() && vj.value("orientation", std::string()) == "plane") {
        const Json& nj = def["normal"];
        if (!nj.is_array() || nj.size() != 3 || !nj[0].is_number() || !nj[1].is_number() || !nj[2].is_number()) return invalidDefinition("normal");
        const Vec3 n0(nj[0].get<double>(), nj[1].get<double>(), nj[2].get<double>());
        if (!(n0.norm() > 1e-12)) return invalidDefinition("normal");
        const Vec3 n = n0.normalized();
        Vec3 u = Vec3::UnitY() - Vec3::UnitY().dot(n) * n;
        if (u.norm() < 1e-9) u = (n.y() > 0 ? -1.0 : 1.0) * Vec3::UnitZ();
        u.normalize();
        vj.erase("plane");
        vj["normal"] = Json::array({n.x(), n.y(), n.z()});
        vj["up"] = Json::array({u.x(), u.y(), u.z()});
    } else if (vj.value("orientation", std::string()) != "plane") {
        vj.erase("plane");
        vj.erase("normal");
        vj.erase("up");
    }
    return okStatus();
}

Result<regen::StatePtr> DrawingHost::viewModelStateNow(const std::string& file, const std::string& element, bool exploded,
                                                     const std::string& view) const {
    const doc::Document* D = &doc();
    std::string path = selfPath();
    if (!file.empty()) {
        const std::string abs = regen::linkPath(regen::parentDir(selfPath()), file);
        D = linkedDocument(&links(), abs);
        if (!D) return Error("ASM_FILE_NOT_FOUND").with("path", file);
        path = abs;
    }
    const int ei = D->elementIndex(element);
    if (ei < 0) {
        Error e("DRAWING_VIEW_MODEL_NOT_FOUND");
        e.with("element", element);
        if (!file.empty()) e.with("file", file);
        return e;
    }
    const doc::Element& el = D->elements()[size_t(ei)];
    if (el.isDrawing() || el.isSpecification()) return Error("DRAWING_VIEW_MODEL_INVALID").with("element", element);
    doc::Document pd = *D;
    pd.activeElement() = el.id();
    if (el.isAssembly()) {
        auto& views = pd.active().explodedViews();
        if (exploded && views.empty()) views.emplace_back();
        int chosen = pd.active().explodedViewIndex(view);
        if (chosen < 0) chosen = 0;
        for (size_t i = 0; i < views.size(); ++i) views[i].active() = exploded && int(i) == chosen;
    }
    regen::Rebuild rg(k_);
    auto r = rg.regenerate(pd, revision(), nullptr, false, &links(), path);
    if (!r || !r->final) return regen::StatePtr();
    if (exploded && r->assembly) {
        auto st = std::make_shared<regen::PartState>(*r->final);
        st->bodies.clear();
        st->names = decltype(st->names){};
        for (const auto& e : r->assembly->instances) {
            if (!e.state || e.suppressed || e.hidden || e.error) continue;
            regen::appendInstanceState(k_, *st, e.path, *e.state, e.world);
        }
        return regen::StatePtr(st);
    }
    return r->final;
}

drawing::SpecDrawingFiles DrawingHost::specDrawingFiles() const {
    drawing::SpecDrawingFiles out;
    const std::string self = selfPath();
    if (self.empty()) return out;
    out.self = fileNameU8(self);
    out.files = folderDocuments(&links(), self);
    return out;
}

drawing::LinkedDocs DrawingHost::specLinkedDocs() const {
    const std::string dir = regen::parentDir(selfPath());
    const regen::LinkMap* links = &this->links();
    return [links, dir](const std::string& file) { return linkedDocument(links, regen::linkPath(dir, file)); };
}

regen::StatePtr DrawingHost::specAssemblyState(const doc::Element& spec) const {
    const PartResultPtr pr = regenResult();
    if (!pr || spec.specAssembly().empty()) return nullptr;
    const doc::Element& act = doc().active();
    if (act.id() == spec.id()) return pr->specAssembly;
    if (act.id() == spec.specAssembly() && act.isAssembly()) return pr->final;
    if (act.isDrawing())
        if (const auto it = pr->models.find(regen::drawingModelKey("", spec.specAssembly())); it != pr->models.end() && !it->second.error)
            return it->second.state;
    return nullptr;
}

drawing::SpecContent DrawingHost::specContent(const doc::Element& spec) const {
    const regen::StatePtr st = specAssemblyState(spec);
    const auto frames = drawing::assemblyCutList(doc(), spec.specAssembly(), st.get(), k_);
    const drawing::SpecVolumes volumes = drawing::instanceVolumes(k_, st);
    const drawing::SpecVolumes thicknesses = drawing::instanceSheetThickness(st);
    const drawing::SpecDrawingFiles drawings = specDrawingFiles();
    auto c = drawing::specificationContentWithDrives(doc(), spec, specLinkedDocs(), st ? &st->connections : nullptr, &frames, &volumes,
                                           drawings.self.empty() ? nullptr : &drawings, &thicknesses, st ? &st->drives : nullptr);
    fillSpecZones(c, spec);
    return c;
}

void DrawingHost::fillSpecZones(drawing::SpecContent& c, const doc::Element& spec) const {
    const doc::Element* D = drawing::zoneDrawing(doc(), spec);
    if (!D || drawing::zoneSheetsNeeded(*D).empty()) return;
    doc::Document zd = doc();
    zd.activeElement() = D->id();
    auto pr = const_cast<DrawingHost*>(this)->elementResult(zd);
    if (!pr) return;
    auto ms = std::make_shared<const SessionModels::Models>((*pr)->models);
    SessionModels models(k_, ms, selfPath(), projCache_, true, nullptr, &links());
    drawing::fillDrawingZones(c, doc(), spec, [&](const doc::Sheet& sh) {
        return std::optional<drawing::SheetGraphics>(drawing::composeSheet(zd, zd.active(), sh, models));
    });
}

bool followViewPlanes(Session& s) {
    ThemeHost host(s);
    if (host.dragging() || host.groupOpen() || host.editContext().sketch) return false;
    auto snapshot = host.document();
    if (!snapshot->active().isDrawing()) return false;
    DrawingHost h(s);
    doc::Document nd = *snapshot;
    bool changed = false;
    for (auto& sh : nd.active().sheets())
        for (auto& v : sh.views()) {
            if (v.kind() != "base" || v.orientation() != "plane" || !v.plane() || !v.normal() || !v.up()) continue;
            auto stateOf = [&]() -> Result<regen::StatePtr> { return h.viewModelStateNow(v.refFile(), v.refElement(), v.exploded(), v.explodedView()); };
            auto axes = planeAxes(h.k_, stateOf, *v.plane());
            if (!axes) continue;
            const Vec3 n0((*v.normal())[0], (*v.normal())[1], (*v.normal())[2]), u0((*v.up())[0], (*v.up())[1], (*v.up())[2]);
            if ((axes->first - n0).norm() <= VIEW_PLANE_FOLLOW_TOL && (axes->second - u0).norm() <= VIEW_PLANE_FOLLOW_TOL) continue;
            v.normal() = std::array<double, 3>{axes->first.x(), axes->first.y(), axes->first.z()};
            v.up() = std::array<double, 3>{axes->second.x(), axes->second.y(), axes->second.z()};
            changed = true;
        }
    if (!changed) return false;
    host.writeService(std::move(nd));
    return true;
}

bool precomputeDrawing(Session& s, const doc::Document& d, const regen::PartResult& r, const std::string& self, const Cancel* c) {
    auto& data = drawingData(s);
    return precomputeSheets(ThemeHost(s).kernel(), data.projCache, d, std::make_shared<const SessionModels::Models>(r.models), self,
                            c, nullptr);
}

}
