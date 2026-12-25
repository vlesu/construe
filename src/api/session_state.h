// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/cancel.h"
#include "base_error/error.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/unknown_fields.h"
#include "doc/undo.h"
#include "sketch/spline_edit.h"
#include "font/font.h"
#include "io_sheet/flat_pattern.h"
#include "gear/involute.h"
#include "io_mesh/mesh_files.h"
#include "io_mesh/atomic_file.h"
#include "io_mesh/body_mesh.h"
#include "io_mesh/zip.h"
#include "io_mesh/exchange_report.h"
#include "io_sheet/sheet_files.h"
#include "kernel/exchange.h"
#include "kernel/kernel_fwd.h"
#include "kernel/operation_params.h"
#include "kernel/queries.h"
#include "kernel/shape.h"
#include "kernel/tessellation.h"
#include "library/catalog.h"
#include "library/package.h"
#include "library/standards.h"
#include "library/texts.h"
#include "solutions/solutions.h"
#include "drawing_annotate/compose.h"
#include "drawing_annotate/cut_sheet.h"
#include "drawing_annotate/dimensioning.h"
#include "drawing_annotate/frame.h"
#include "drawing_annotate/specs.h"
#include "drawing_annotate/tables.h"
#include "drawing_annotate/view_objects.h"
#include "drawing_annotate/welding.h"
#include "drawing_views/sheet_views.h"
#include "drawing_views/render.h"
#include "drawing_cut/cut_list.h"
#include "drawing_cut/cutting.h"
#include "drawing_views/view_edit.h"
#include "doc/types.h"
#include "doc/sheet_objects.h"
#include "pmi/pmi.h"
#include "printprep/formulas.h"
#include "printprep/prepare.h"
#include "base_geom/math.h"
#include "regen/assembly_model.h"
#include "regen/public_constants.h"
#include "base_json/json.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "regen_assembly/assembly_solve.h"
#include "base_geom/approx.h"
#include "kernel/profile.h"
#include "kernel/projection.h"
#include "regen/names.h"
#include "kernel/history.h"
#include "sheet/sheet_fwd.h"
#include "sketch/projection.h"
#include "sketch/result.h"
#include "regen/part_model.h"
#include "regen/frame_profile.h"
#include "regen/connections.h"
#include "regen/part_queries.h"
#include "regen/rebuild.h"
#include "sketch/formula_curve.h"
#include "sketch/sketch.h"
#include "sketch/trim.h"
#include "api/job_runner.h"
#include "api/tess_cache.h"
#include "api/projection_cache.h"
#include "api/regen_disk_cache.h"
#include "api/regen_disk_cache_internal.h"
#include "api/body_mesh.h"
#include "api/catalogs_api.h"
#include "api/export_api.h"
#include "api/features_types.h"
#include "api/geometry_types.h"
#include "api/theme_host.h"
#include "api/name_bases.h"
#include "api/session.h"
#include "api/session_types.h"
#include "api/assembly_state_types.h"
#include "api/sketch_types.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <array>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

namespace construe::api {

inline constexpr double INSERT_GAP_FRACTION = 0.2;
inline constexpr int REGEN_THREADS = 1;
inline constexpr size_t TESS_CACHE_MAX_ENTRIES = 64;
inline constexpr size_t EXPORT_REPORTS_KEPT = 64;
inline constexpr double GEOMETRY_CACHE_AUTO_S = 3.0;
inline constexpr int GEOMETRY_CACHE_SAVE_WAIT_MS = 60000;
using regen::HOLE_AXIS_TOL;
using regen::HOLE_AXIS_ANGLE_TOL;

class SolutionsApi;
class ExchangeApi;
class LibraryApi;
class ReconstructApi;

class SessionState {
public:
    SessionState(Session* owner, const kernel::Kernel& k, Callbacks callbacks = {});
    SessionState(Session* owner, std::unique_ptr<kernel::Kernel>&& owned, Callbacks callbacks = {});
    ~SessionState();
    SessionState(const SessionState&) = delete;
    SessionState& operator=(const SessionState&) = delete;

    Status newDocument(const std::string& lengthUnit = "mm", const std::string& angleUnit = "deg");
    Status openDocument(const std::string& path, const std::optional<std::string>& linksFrom = std::nullopt);
    Status openRecovery(const std::string& copyPath, const std::optional<std::string>& originalPath,
                        const std::optional<std::string>& linksFrom = std::nullopt);
    const std::vector<std::pair<std::string, std::string>>& renamedOnOpen() const { return renamedOnOpen_; }
    std::string documentText() {
        syncAssemblyPositions();
        doc::Document copy = doc();
        copy.savedBy().reset();
        return doc::serialize(copy);
    }
    Status saveDocument(const std::optional<std::string>& path = std::nullopt);
    Status saveDocumentInBackground(const std::optional<std::string>& path, std::function<void(const Status&)> done);
    bool modified() const;
    std::string exportFileName(const std::string& element, const std::string& sheet = {}) const;
    Status cancelExport(const ExportId& id);
    std::optional<exchange::Report> exportReport(const ExportId& id) const;
    std::optional<Status> exportStatus(const ExportId& id) const;
    void setExportHoldForTest(bool hold) { exportHold_ = hold; }
    void setExportAfterRunHookForTest(std::function<void(const ExportId&)> hook) { exportAfterRunHook_ = std::move(hook); }
    void syncBeforeExport();
    Status setSketchGridStep(double stepMm);
    Status rebuild();
    std::optional<std::string> path() const { return path_; }
    void setRegenCacheDir(const std::string& dir, uint64_t maxBytes = REGEN_DISK_CACHE_MAX_BYTES) {
        cacheDir_ = dir;
        cacheMaxBytes_ = maxBytes;
    }
    void setEmbedGeometryCache(bool on) { embedGeometry_ = on; }
    bool embedGeometryCache() const { return embedGeometry_; }
    Status undo();
    Status redo();
    Status mergeLastUndo(const std::string& labelKey, const std::string& labelName);
    std::optional<UndoLabel> undoLabel() const;
    std::optional<UndoLabel> redoLabel() const;
    void beginGroup(const std::string& labelKey);
    Status endGroup();
    Result<std::string> addFeature(const Json& definition, const std::vector<Json>& aux = {}, std::map<std::string, std::string>* ids = nullptr);
    Status deleteFeature(const std::string& id);
    Status rebindReferences(const std::string& id, const std::vector<Rebind>& replacements);
    Result<int> updateReferences(const std::vector<std::string>& ids);
    Status mateUpdateHook(const std::string& id, const Json& def);
    Status updateWeld(const std::string& id, const Json& def);
    Result<std::string> placeFacePoint(const std::optional<std::string>& sketch, const std::string& faceRef,
                                       const std::array<double, 3>& at);
    static regen::Motion3 motionOf(const Placement& p) { return regen::motionOf(p.position, p.rotation); }
    regen::AssemblyPtr assembly() const;
    regen::StatePtr assemblyVirtual() const;
    Result<regen::StatePtr> shownState() const;
    const kernel::Kernel& kernel() const { return k_; }
    void copyDocumentOf(const SessionState& src);
    Status adoptDocumentOf(const SessionState& src, const std::string& labelKey);
    void mirrorOf(const SessionState& src);
    Status adoptStepOf(const SessionState& src, const std::string& labelKey);
    bool groupOpen() const { return groupDepth_ > 0; }
    bool dragging() const { return drag_.has_value(); }
    std::vector<std::string> linkChanges() const;
    Result<std::vector<std::string>> refreshLinks();
    void setLibraryDirectories(std::vector<std::string> dirs);
    std::vector<std::string> libraryDirectories() const { return libraryDirs_; }
    static std::vector<std::string> defaultLibraryDirectories();
    void refreshLibrary();
    std::shared_ptr<const library::Catalog> libraryCatalog() const;
    bool syncLibraryCuts(doc::Document& pd, const doc::Element& A, const regen::AssemblyState& st, const std::string& partFile,
                         const std::string& ownerFile, const std::function<bool(const Json&)>& ownedHere) const;
    void setLibraryLanguage(const std::string& language);
    const std::string& libraryLanguage() const { return libraryTranslations_.language; }
    const std::string& libraryText(const std::string& text) const { return library::translate(libraryTranslations_, text); }
    std::string libraryStandardText(const std::string& code) const { return library::standardText(code, libraryLanguage()); }
    const doc::LibraryPart* instanceLibraryPart(const std::string& id) const;
    std::shared_ptr<const solutions::Catalog> solutionCatalog() const;
    Result<regen::StatePtr> viewModelStateNow(const std::string& file, const std::string& element, bool exploded) const;
    std::string activeElement() const { return doc().active().id(); }
    Result<PreviewId> previewFeature(const Json& definition, const std::optional<std::string>& editing = std::nullopt,
                                     const std::vector<Json>& aux = {});
    void cancelPreview();
    Result<Sketch3dPreview> sketch3dPreview(const PreviewId& id) const;
    Status enterSketch(const std::string& featureId);
    Status exitSketch();
    Status sketchCancel();
    bool sketchChanged() const;
    Status sketchDragBegin(const std::string& entityId, const Point2& grabPoint);
    Result<SketchState> sketchDragUpdate(const Point2& targetPoint);
    Status sketchDragEnd(bool commit);
    DocumentInfo document() const;
    PartResultPtr regenResult() const;
    expr::VariableTable sketchVariables(const doc::Document& d, const std::string& featureId) const;
    Result<FeatureStatusInfo> featureStatus(const std::string& id) const;
    std::map<std::string, int> regenStats() const;
    std::map<std::string, double> regenTimings() const;
    int tessellationCount() const { return tessCache_.computed(); }
    EditContext editContext() const { return {ctx_}; }
    Result<SketchState> sketchState(const std::string& featureId) const;
    Result<std::vector<std::optional<sketch::Projection>>> projectionPreview(const std::string& sketchId,
                                                                             const std::vector<std::string>& sources) const;
    Result<std::vector<std::string>> sketchEdgeContour(const std::string& sketchId, const std::string& edge) const;
    Result<std::vector<std::string>> sketchFaceEdges(const std::string& sketchId, const std::string& face) const;
    Result<std::shared_ptr<const std::vector<regen::BodyTarget>>> sketchBodyTargets(const std::string& sketchId) const;
    Result<exchange::BodyMesh> tessellation(const std::string& bodyId, const StateRef& ref, const kernel::TessParams& params,
                                      double acceptChordTol = 0);
    std::vector<std::vector<Point3>> errorPlace(const Error& e, const ErrorPlace& place) const;
    ErrorPlace errorPlaceOf(const std::string& featureId) const;
    Result<RegionMesh> regionMesh(const std::string& sketchFeatureId, const std::string& regionId, double chordTol) const;
    Result<std::vector<LostReference>> lostReferences(const kernel::TessParams& params) const;
    std::vector<RemappedReference> remappedReferences(const std::string& id = {}) const;
    size_t undoDepth() const;
    Result<sketch::TrimPlan> sketchTrimPreview(const std::string& curve, const Point2& pick) const;
    kernel::TessParams stlDefaultTolerances() const;
    static const Json& holeTables();
    static bool isToolFeature(doc::FeatureType t) { return doc::isToolFeature(t); }
    static bool isPatternSource(doc::FeatureType t) { return doc::isPatternSource(t); }
    static const Json& threadTables();
    static const Json& materialLibrary();
    static Json documentMaterial(const Json& record);
    bool waitIdle(int timeoutMs);
    void setRegenDelayForTest(int ms) { regenDelayMs_.store(ms); }
    void setRefHintWaitForTest(int ms) { refHintWaitMs_ = ms; }
    uint64_t revision() const { return revision_; }
    Status runInUndoGroupForTest(const std::string& labelKey, const std::function<Status()>& steps) {
        return runInUndoGroup(labelKey, steps);
    }
    Status runInUndoGroup(const std::string& labelKey, const std::function<Status()>& steps) {
        UndoGroup group(*this, labelKey);
        return group.finish(steps());
    }
    long long drawingModelBuilds() const {
        std::lock_guard lk(mu_);
        return drawingModelBuilds_;
    }

private:
    friend class SolutionsApi;
    friend class ExchangeApi;
    friend class LibraryApi;
    friend class ReconstructApi;
    friend class ThemeHost;

    Status openFrom(const std::string& readPath, const std::optional<std::string>& sessionPath,
                    const std::optional<std::string>& linksFrom = std::nullopt);
    const doc::Document& doc() const { return *undo_->currentDocument(); }
    doc::DocumentPtr docPtr() const { return undo_->currentDocument(); }
    Status checkNoDrag() const;
    Status requireFeatureHost() const;
    Status requireModel() const;
    Status requirePartOrBody() const;
    BBox3 partBox(const std::string& element, const std::string& body = {}) const;
    Status requireAssembly() const;
    Status requireDrawing() const;
    Status checkAssemblyFeature(const Json& def) const;
    Result<std::string> pointsSketch(doc::Document& nd, const std::string& faceRef, const Json& points,
                                     const regen::PartState* state = nullptr, int at = -1) const;
    Status addSketchPoints(doc::Document& nd, const std::string& sketch, const Json& points, const regen::PartState& state) const;
    Result<std::string> addPointsConnection(doc::Document& nd, const regen::PartState& state, const std::string& packageId,
                                            const Json& inputs, const Json& choices) const;
    Result<std::optional<std::vector<Point3>>> documentSketchPoints(const doc::Element& el, const solutions::Definition& def,
                                                                    const Json& inputs) const;
    Result<Plane> faceSketchFrame(const std::string& faceRef, const regen::PartState* state = nullptr) const;
    Status commit(doc::Document nd, const std::string& labelKey, std::vector<std::string> touchedSketches = {},
                  const std::string& subject = {}, bool changed = false, const std::string& labelName = {});
    void resolveSketches(doc::Document& nd, const doc::Document& before, const std::vector<std::string>& touched);
    void scheduleRegen(bool clearCache = false, bool diskCache = false);
    enum class ChangeReason { Edit, Service };
    class UndoGroup {
    public:
        UndoGroup(SessionState& s, const std::string& labelKey);
        ~UndoGroup();
        UndoGroup(const UndoGroup&) = delete;
        UndoGroup& operator=(const UndoGroup&) = delete;
        template <typename T>
        Result<T> finish(Result<T> result) {
            close(result.ok());
            return result;
        }

    private:
        void close(bool ok);
        SessionState& s_;
        bool open_ = true;
        bool pushedBefore_;
        uint64_t revisionBefore_;
        std::optional<doc::Snapshot> before_;
        std::optional<std::string> ctx_;
    };
    void documentChanged(ChangeReason reason, bool clearCache = false, bool diskCache = false);
    struct SavePlan;
    Status planSave(const std::optional<std::string>& path, bool waitResult, SavePlan& plan);
    void commitSave(const SavePlan& plan);
    void enqueueSave(std::shared_ptr<SavePlan> plan, std::function<void(const Status&)> done);
    void publish(PartResultPtr r, std::shared_ptr<const regen::CacheEntries> entries = nullptr,
                 std::map<std::string, regen::StatePtr> ghosts = {}, std::shared_ptr<const doc::Document> d = nullptr);
    Result<regen::StatePtr> stateOf(const StateRef& ref) const;
    Result<Plane> sketchFrame(const doc::Feature& f) const;
    regen::StatePtr sketchBeforeState(int idx) const;
    std::optional<sketch::SketchData> withProjections(const doc::Document& d, const doc::Feature& f) const;
    std::map<std::string, std::string> addWeakBases(const doc::Document& d, const doc::Feature& f, sketch::SketchData& sd,
                                                    sketch::SolvedState& st) const;
    bool refreshFormulas(const doc::Document& d, const doc::Feature& f, sketch::SketchData& sd, const expr::VariableTable& vars,
                         std::function<std::string()> newId, std::function<bool(const std::string&)> issued = nullptr) const;
    std::optional<sketch::SketchData> withProjections(const doc::Document& d, const doc::Feature& f, sketch::SketchData sd) const;
    void reset(doc::Document d, bool fromFile = false);

    std::unique_ptr<kernel::Kernel> ownedKernel_;
    const kernel::Kernel& k_;
    Callbacks cb_;
    std::unique_ptr<doc::UndoStack> undo_;
    std::weak_ptr<const doc::Document> serializedDoc_;
    std::string serializedText_;
    const std::string& currentDocumentText();
    std::optional<std::string> path_;
    std::optional<std::string> linksFrom_;
    std::vector<std::pair<std::string, std::string>> renamedOnOpen_;
    std::optional<std::string> ctx_;
    std::optional<doc::Feature> sketchEntry_;
    uint64_t revision_ = 0;
    std::optional<std::string> connectionEditing_;
    doc::Document regenDocument() const;
    int groupDepth_ = 0;
    std::string groupLabel_;
    bool groupPushed_ = false;

    std::optional<SketchState> openSketch_;

    struct Drag {
        sketch::SketchData data;
        sketch::DragPlan plan;
        sketch::SolvedState state;
        std::map<std::string, double> reference;
    };
    std::optional<Drag> drag_;

    regen::Rebuild regen_;
    mutable std::mutex mu_;
    uint64_t saveSeq_ = 0;
    uint64_t savedMark_ = 0;
    uint64_t failedSave_ = 0;
    std::mutex saveMu_;
    std::condition_variable saveCv_;
    int savesPending_ = 0;
    mutable std::pair<regen::AssemblyPtr, std::map<std::string, std::vector<FaceAxis>>> faceAxesCache_;
    mutable std::mutex shownMu_;
    mutable std::pair<regen::AssemblyPtr, regen::StatePtr> shownCache_;
    struct BodyTargetsCache {
        regen::StatePtr state;
        Plane frame;
        std::shared_ptr<const std::vector<regen::BodyTarget>> targets;
    };
    mutable BodyTargetsCache bodyTargetsCache_;
    std::shared_ptr<Cancel> regenCancel_;
    std::shared_ptr<Cancel> previewCancel_;
    PartResultPtr published_;
    void captureRefHints(doc::Document& nd);
    static constexpr int REF_HINT_WAIT_MS = 60000;
    static constexpr int MIRROR_IDLE_WAIT_MS = 60000;
    int refHintWaitMs_ = REF_HINT_WAIT_MS;
    PartResultPtr hintSource_;
    std::shared_ptr<const doc::Document> publishedDoc_;
    std::map<std::string, regen::StatePtr> ghostStates_;
    std::map<std::string, int> stats_;
    std::map<std::string, double> timings_;
    std::string cacheDir_;
    uint64_t cacheMaxBytes_ = REGEN_DISK_CACHE_MAX_BYTES;
    std::atomic<int> regenDelayMs_{0};
    std::shared_ptr<const regen::CacheEntries> publishedEntries_;
    std::map<std::string, std::shared_ptr<const regen::CacheEntries>> elementEntries_;
    std::map<std::string, double> elementCostS_;
    bool embeddedLoaded_ = false;
    bool faultedEntries_ = false;
    uint64_t diskReadKey_ = 0;
    bool diskReadValid_ = false;
    std::shared_ptr<const regen::CacheEntries> allEntries(const doc::Document& d) const;
    bool longDocument() const;
    bool embedGeometry_ = true;
    std::shared_ptr<const std::string> embeddedCache_;
    uint64_t currentRevision_ = 0;
    int nextPreview_ = 1;
    int nextExport_ = 1;
    mutable std::mutex exportMu_;
    std::map<ExportId, std::shared_ptr<Cancel>> exportCancels_;
    std::map<ExportId, exchange::Report> exportReports_;
    std::map<ExportId, Status> exportStatuses_;
    std::atomic<bool> exportHold_{false};
    std::function<void(const ExportId&)> exportAfterRunHook_;
    PreviewId previewId_;
    struct PreviewData {
        PreviewId id;
        std::string feature;
        std::map<std::string, std::string> renamed;
        regen::StatePtr state;
        regen::StatePtr tool;
        std::map<std::string, regen::StatePtr> after;
    };
    std::shared_ptr<const PreviewData> preview_;

    TessCache tessCache_{TESS_CACHE_MAX_ENTRIES};
    struct StoredMeshKey {
        std::string body;
        uint64_t hash = 0, size = 0, names = 0;
        double chord = 0, angle = 0;
        auto operator<=>(const StoredMeshKey&) const = default;
    };
    mutable std::mutex storedMu_;
    std::map<StoredMeshKey, exchange::BodyMesh> storedMeshes_;
    std::optional<StoredMeshKey> storedMeshKey(const regen::PartState& st, size_t bodyIndex, double chord, double angle) const;
    std::optional<exchange::BodyMesh> storedMesh(const regen::StatePtr& st, const std::string& bodyId, double chord, double angle);
    void clearStoredMeshes();
    CacheSections cacheSections();
    void readCacheSections(const CacheSections& sections);
    mutable ProjectionCache projCache_;
    uint64_t linksEpoch_ = 0;
    long long drawingModelBuilds_ = 0;
    std::map<std::string, std::map<double, exchange::BodyMesh>> sectionCache_;
    std::optional<exchange::BodyMesh> sectionCached(const std::string& key, double chordTol, double acceptChordTol) const;
    void sectionPut(const std::string& key, double chordTol, const exchange::BodyMesh& m);
    struct LinkStat {
        bool exists = false;
        uintmax_t size = 0;
        long long mtime = 0;
    };
    regen::LinkMap links_;
    std::map<std::string, LinkStat> linkStats_;
    void loadLinks(const doc::Document* root = nullptr);
    void loadFolderDrawings();
    bool folderScanned_ = false;
    void syncAssemblyPositions();
    static std::vector<doc::Instance::FormPlacement> instanceForm(const regen::AssemblyState& st, const regen::InstanceEntry& node);
    void materializeConnections(doc::Document& nd, const std::vector<std::string>& connections) const;
    void syncOwnedCutsFromPublished();
    bool followLibraryDiameters();
    Status writeLinkedOwnedCuts(const std::string& newPath, const std::optional<std::string>& oldPath);
    Status checkOwnedFeature(const std::string& id, bool deleting) const;
    Status rebindAssemblyObject(const std::string& id, const std::vector<Rebind>& replacements);
    Status insertAux(doc::Document& nd, const std::vector<Json>& aux, const std::vector<std::string>& ids, const std::string& owner, int pos);
    void fillLibraryTitles(doc::LibraryPart& lp) const;
    void placeNewInstance(const doc::Element& el, doc::Instance& in, const std::string& base,
                          const std::optional<std::array<double, 3>>& position) const;
    std::vector<std::string> libraryDirs_;
    library::Translations libraryTranslations_{"ru", {}};
    mutable std::shared_ptr<const library::Catalog> catalog_;
    mutable std::shared_ptr<const solutions::Catalog> solutionCatalog_;
    std::vector<std::pair<const doc::Element*, kernel::MassProperties>> weldMasses(const regen::AssemblyState& a) const;
    std::optional<kernel::Shape> assemblyCutAway(const regen::AssemblyState& a, const std::vector<Json>& defs, const std::string& top) const;
    mutable std::mutex packMu_;
    mutable regen::StatePtr packState_;
    mutable regen::PackCache packCache_;
    regen::StatePtr weldVirtual() const;
    const doc::Element* elementOfEntry(const regen::InstanceEntry& e) const;
    const doc::Element* modelOf(const std::string& file, const std::string& element) const;
    std::string selfPath() const;
    drawing::LinkedDocs specLinkedDocs() const;
    drawing::SpecDrawingFiles specDrawingFiles() const;
    regen::StatePtr specAssemblyState(const doc::Element& spec) const;
    drawing::SpecContent specContent(const doc::Element& spec) const;
    void fillSpecZones(drawing::SpecContent& c, const doc::Element& spec) const;
    static LinkStat statOf(const std::string& abs);
    Result<doc::Document> exportDocument(const std::string& element) const;
    Result<PartResultPtr> elementResult(const doc::Document& d);
    using ExportWrite = std::function<Status(const doc::Document& d, const regen::PartResult& r, const regen::LinkMap& links,
                                             exchange::Report& report)>;
    ExportId enqueueExport(doc::Document d, ExportWrite write, const std::string& path);
    ExportId enqueueExportJob(std::function<Status(const Cancel*, exchange::Report&)> run, const std::string& path);
    Session* owner_ = nullptr;
    mutable std::mutex themeMu_;
    std::map<std::string, std::unique_ptr<ThemeData>> themeData_;
    void runSyncHooks(SyncPoint at);
    bool runBeforePublishHooks(const doc::Document& d, const regen::PartResult& r, const std::string& self, const Cancel* c);
    void runPublishedHooks(const PartResultPtr& r);
    void runDocumentReplacedHooks();
    void runMirroredHooks(const SessionState& src);
    JobRunner runner_;
    JobRunner backgroundRunner_;
};

std::vector<ThemeHooks> themeHooks();
SessionState& stateOf(Session& s);
std::map<std::string, regen::StatePtr> referenceStates(const doc::Document& d, const regen::PartResult& r);

}
