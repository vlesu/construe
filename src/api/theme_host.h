// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/api_export.h"
#include "api/session_types.h"
#include "api/sketch_state.h"
#include "base_geom/math.h"
#include "base_error/cancel.h"
#include "doc/types.h"
#include "io_mesh/body_mesh.h"
#include "io_mesh/exchange_report.h"
#include "kernel/kernel_fwd.h"
#include "kernel/projection.h"
#include "regen/part_model.h"
#include "kernel/queries.h"
#include "kernel/shape.h"
#include "kernel/tessellation.h"
#include "regen/assembly_model.h"

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace construe::library {
struct Catalog;
}

namespace construe::solutions {
struct Catalog;
}

namespace construe::regen {
struct PartState;
struct PartResult;
}

namespace construe::library {
struct Catalog;
struct Translations;
}

namespace construe::solutions {
struct Catalog;
}

namespace construe::api {

class Session;

struct ErrorPlace;
struct FeatureStatusInfo;
struct LostReference;
struct Rebind;
struct RemappedReference;
struct Sketch3dPreview;

struct CommitOptions {
    std::string subject;
    std::string labelName;
    std::vector<std::string> touchedSketches;
    bool changed = false;
};

CONSTRUE_API_API Result<Json> featureJsonFromDefinition(const Json& def, const std::string& id, const std::string& name,
                                                        bool suppressed);
CONSTRUE_API_API doc::FeatureType featureTypeFromName(const std::string& type);
CONSTRUE_API_API Status checkDefinitionRefs(const doc::Document& d, const Json& def, const std::string& featureId, int position);
CONSTRUE_API_API Status assignSketch3dIds(doc::Document& d, Json& def, const Json* previous,
                                          std::map<std::string, std::string>* renamed = nullptr);
CONSTRUE_API_API int insertionIndex(const doc::Element& el);
CONSTRUE_API_API Result<doc::Document> applyFeatureJson(const doc::Document& base, const std::string& id, Json fj, int index,
                                                        bool replace);
CONSTRUE_API_API void dropUnusedOwned(doc::Document& nd, const std::string& owner);

class CONSTRUE_API_API ThemeData {
public:
    virtual ~ThemeData();
    virtual void sessionClosing();
};

enum class SyncPoint {
    Save,
    LeaveElement,
    Export,
    Command,
    EnterElement,
};

struct ThemeHooks {
    std::string theme;
    std::function<bool(Session& s, const doc::Document& d, const regen::PartResult& r, const std::string& selfPath,
                       const Cancel* cancel)>
        beforePublish;
    std::function<void(Session& s, const PartResultPtr& r)> published;
    std::function<void(Session& s, SyncPoint at)> sync;
};

CONSTRUE_API_API void registerThemeHooks(ThemeHooks hooks);
CONSTRUE_API_API void unregisterThemeHooks(const std::string& theme);

struct WeldHooks {
    std::function<Status(Session& s, const std::string& id, const Json& def)> updateWeld;
    std::function<std::vector<std::pair<const doc::Element*, kernel::MassProperties>>(Session& s, const regen::AssemblyState& a)>
        weldMasses;
    std::function<std::shared_ptr<const regen::PartState>(Session& s)> weldVirtual;
};
CONSTRUE_API_API void registerWeldHooks(WeldHooks hooks);
CONSTRUE_API_API void unregisterWeldHooks();

struct ThemeCacheHooks {
    std::string theme;
    std::function<std::string(Session& s, const kernel::Kernel& k)> write;
    std::function<void(Session& s, const kernel::Kernel& k, const std::string& bytes)> read;
};
CONSTRUE_API_API void registerThemeCacheHooks(ThemeCacheHooks hooks);
CONSTRUE_API_API void unregisterThemeCacheHooks(const std::string& theme);

class CONSTRUE_API_API CacheBytesOut {
public:
    void u8(uint8_t v);
    void u32(uint32_t v);
    void u64(uint64_t v);
    void f64(double v);
    void str(const std::string& v);
    void mesh(const exchange::BodyMesh& m);
    void projection(const kernel::HlrProjection& p);
    const std::string& bytes() const { return b_; }

private:
    std::string b_;
};
class CONSTRUE_API_API CacheBytesIn {
public:
    explicit CacheBytesIn(const std::string& bytes) : b_(bytes) {}
    uint8_t u8();
    uint32_t u32();
    uint64_t u64();
    double f64();
    std::string str();
    exchange::BodyMesh mesh();
    kernel::HlrProjection projection();
    bool failed() const { return failed_; }
    bool done() const { return !failed_ && at_ == b_.size(); }

private:
    bool take(size_t n);
    const std::string& b_;
    size_t at_ = 0;
    bool failed_ = false;
};

struct ThemeSessionHooks {
    std::string theme;
    std::function<void(Session& s)> documentReplaced;
    std::function<void(const Session& src, Session& mirror)> mirrored;
};

CONSTRUE_API_API void registerThemeSessionHooks(ThemeSessionHooks hooks);
CONSTRUE_API_API void unregisterThemeSessionHooks(const std::string& theme);

using MateUpdateHook = std::function<Status(Session& s, const std::string& id, const Json& def)>;
CONSTRUE_API_API void registerMateUpdateHook(MateUpdateHook hook);

using ExportWrite = std::function<Status(const doc::Document& d, const regen::PartResult& r, const regen::LinkMap& links,
                                         exchange::Report& report)>;
using ExportJob = std::function<Status(const Cancel* cancel, exchange::Report& report)>;

class CONSTRUE_API_API ThemeHost {
public:
    explicit ThemeHost(Session& s);

    const kernel::Kernel& kernel() const;
    std::shared_ptr<const doc::Document> document() const;
    uint64_t revision() const;
    std::string activeElement() const;
    EditContext editContext() const;
    PartResultPtr result() const;
    Result<std::shared_ptr<const regen::PartState>> state(const StateRef& ref) const;
    Status commit(doc::Document nd, const std::string& labelKey, const CommitOptions& options = {});
    bool groupOpen() const;

    Result<std::string> addPointsConnection(doc::Document& nd, const regen::PartState& state, const std::string& packageId,
                                            const Json& inputs, const Json& choices) const;
    void materializeConnections(doc::Document& nd, const std::vector<std::string>& connections) const;

    Status updateWeld(const std::string& id, const Json& def);
    std::vector<std::pair<const doc::Element*, kernel::MassProperties>> weldMasses(const regen::AssemblyState& a) const;
    std::shared_ptr<const regen::PartState> weldVirtualState() const;

    Result<exchange::BodyMesh> tessellation(const std::string& bodyId, const StateRef& ref, const kernel::TessParams& params,
                                            double acceptChordTol = 0);
    int tessellationCount() const;
    Result<exchange::BodyMesh> bodyMesh(const regen::PartState& st, int bodyIndex, const kernel::TessParams& params) const;

    ThemeData* themeData(const std::string& theme) const;
    ThemeData& themeData(const std::string& theme, const std::function<std::unique_ptr<ThemeData>()>& make);

    long long drawingModelBuilds() const;
    Status checkNoDrag() const;
    bool dragging() const;
    void writeService(doc::Document nd);
    void writeVisible(doc::Document nd);
    void navigate(const std::string& element);
    void replaceDocument(doc::Document d);

    std::optional<std::string> path() const;
    std::string selfPath() const;
    Result<std::string> outputPath(const std::string& p) const;
    const regen::LinkMap& links() const;
    uint64_t linksEpoch() const;
    Result<std::vector<std::string>> refreshLinks();
    std::vector<std::string> linkChanges() const;

    Result<doc::Document> exportDocument(const std::string& element) const;
    Result<PartResultPtr> elementResult(const doc::Document& d);
    ExportId enqueueExport(doc::Document d, ExportWrite write, const std::string& path);
    ExportId enqueueExportJob(ExportJob run, const std::string& path);
    std::shared_ptr<Cancel> runInBackground(std::function<void(const Cancel* cancel)> job);
    Status cancelExport(const ExportId& id);
    std::optional<exchange::Report> exportReport(const ExportId& id) const;
    std::optional<Status> exportStatus(const ExportId& id) const;
    void syncBeforeExport();
    std::string exportFileName(const std::string& element, const std::string& sheet = {}) const;
    void setExportHoldForTest(bool hold);
    void setExportAfterRunHookForTest(std::function<void(const ExportId&)> hook);

    Status openSketch(const std::string& featureId);
    Status closeSketch();
    Status cancelSketch();
    bool sketchChanged() const;
    Status beginDrag(const std::string& entityId, const Point2& grabPoint);
    Result<SketchState> dragTo(const Point2& target);
    Status endDrag(bool commit);
    Result<SketchState> sketchState(const std::string& featureId) const;
    Result<sketch::SketchData> sketchData(const std::string& featureId) const;

    Status checkOwnedFeature(const std::string& id, bool deleting) const;
    Status checkAssemblyFeature(const Json& def) const;
    void leaveContextOf(const std::string& id);
    Result<Plane> sectionPlane(const regen::PartState& st, const doc::Section& s) const;
    Result<PreviewId> previewFeature(const Json& definition, const std::optional<std::string>& editing,
                                     const std::vector<Json>& aux);
    void cancelPreview();
    Result<Sketch3dPreview> sketch3dPreview(const PreviewId& id) const;
    Result<FeatureStatusInfo> featureStatus(const std::string& id) const;
    Result<std::vector<LostReference>> lostReferences(const kernel::TessParams& params) const;
    std::vector<RemappedReference> remappedReferences(const std::string& id) const;
    Result<int> updateReferences(const std::vector<std::string>& ids);
    Status rebindReferences(const std::string& id, const std::vector<Rebind>& replacements);
    std::vector<std::vector<Point3>> errorPlace(const Error& e, const ErrorPlace& place) const;
    ErrorPlace errorPlaceOf(const std::string& featureId) const;

    void syncBeforeCommand();

    void setLibraryDirectories(std::vector<std::string> dirs);
    std::vector<std::string> libraryDirectories() const;
    void refreshLibrary();
    std::shared_ptr<const library::Catalog> libraryCatalog() const;
    std::shared_ptr<const solutions::Catalog> solutionCatalog() const;
    void setLibraryLanguage(const std::string& language);
    const std::string& libraryLanguage() const;
    const std::string& libraryText(const std::string& text) const;
    const library::Translations& libraryTranslations() const;
    void fillLibraryTitles(doc::LibraryPart& lp) const;
    bool syncLibraryCuts(doc::Document& pd, const doc::Element& A, const regen::AssemblyState& st, const std::string& partFile,
                         const std::string& ownerFile, const std::function<bool(const Json&)>& ownedHere) const;

    void placeNewInstance(const doc::Element& el, doc::Instance& in, const std::string& base,
                          const std::optional<std::array<double, 3>>& position) const;

    static Result<doc::Document> putElementRecord(const doc::Document& base, const std::string& collection, const Json& record,
                                                  bool replace);
    Status insertOwnedFeatures(doc::Document& nd, const std::vector<Json>& defs, const std::vector<std::string>& ids,
                               const std::string& owner);
    Status insertOwnedFeaturesAt(doc::Document& nd, const std::vector<Json>& defs, const std::vector<std::string>& ids,
                                 const std::string& owner, int pos);
    Result<std::string> addFeature(const Json& definition, const std::vector<Json>& aux,
                                   std::map<std::string, std::string>* ids);
    static void dropUnusedOwned(doc::Document& nd, const std::string& owner);
    regen::AssemblyPtr assembly() const;
    std::shared_ptr<const regen::PartState> assemblyVirtual() const;
    Result<exchange::BodyMesh> sectionedBodyMesh(const regen::PartState& st, int bodyIndex,
                                                 const std::vector<kernel::Shape>& tools,
                                                 const kernel::TessParams& params) const;
    std::optional<exchange::BodyMesh> sectionMeshCached(const std::string& key, double chordTol, double acceptChordTol) const;
    void putSectionMesh(const std::string& key, double chordTol, const exchange::BodyMesh& m);

    Status deleteFeature(const std::string& id);
    std::optional<exchange::BodyMesh> cachedMesh(const regen::StatePtr& state, const std::string& body, double chord,
                                                 double angle, double acceptChord = 0) const;
    void putMesh(const regen::StatePtr& state, const std::string& body, double chord, double angle, exchange::BodyMesh mesh);
    void countComputedMesh();

    Result<std::string> pointsSketch(doc::Document& nd, const std::string& faceRef, const Json& points,
                                     const regen::PartState* state = nullptr, int at = -1) const;
    Status addSketchPoints(doc::Document& nd, const std::string& sketch, const Json& points,
                           const regen::PartState& state) const;
    void setConnectionEditing(const std::optional<std::string>& featureId);
    std::optional<std::string> connectionEditing() const;

private:
    Session* s_;
};

}
