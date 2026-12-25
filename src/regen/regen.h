// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "regen/assembly.h"
#include "base_geom/approx.h"
#include "base_error/cancel.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/types.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "kernel/kernel_fwd.h"
#include "kernel/operation_params.h"
#include "kernel/profile.h"
#include "kernel/projection.h"
#include "kernel/shape.h"
#include "regen/constants.h"
#include "regen/naming.h"
#include "regen/state.h"
#include "regen/frame.h"
#include "regen/connections.h"
#include "regen/part_queries.h"
#include "regen/rebuild.h"
#include "regen/sub_results.h"
#include "sheet/sheet_fwd.h"
#include "sketch/formula_curve.h"
#include "sketch/sketch.h"
#include "solutions/solutions.h"

#include <functional>
#include <list>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace construe::regen {

using Regenerator = Rebuild;

std::optional<Point3> piercePoint(const std::vector<WorldCurve>& curves, const Plane& frame);
std::optional<sketch::Projection> projectWorldCurve(const WorldCurve& c, const Plane& frame);

namespace detail {
struct Ctx;
}

struct SheetCheck {
    int tabsFrom = -1;
    const Body* source = nullptr;
};

using DrawingModelExtras =
    std::function<void(const kernel::Kernel&, const doc::Document& pd, const PartResult& pr, const LinkMap* links, DrawingModel& m)>;
void setDrawingModelExtras(DrawingModelExtras f);

class RegenEngine {
public:
    explicit RegenEngine(const kernel::Kernel& k);

    std::optional<PartResult> regenerate(const doc::Document& d, uint64_t revision, const Cancel* cancel = nullptr,
                                         bool countStats = true, const LinkMap* links = nullptr, const std::string& selfPath = {},
                                         const expr::VariableTable* vars = nullptr);

    std::optional<EvalPtr> evaluateFeature(const doc::Document& d, const doc::Feature& f, int featureIndex,
                                           const StatePtr& input, uint64_t inputKey,
                                           const expr::VariableTable& vars, const Cancel* cancel = nullptr);

    std::optional<frame::ProfileSection> profileSection(const doc::Document& d, const std::string& library, const std::string& row,
                                                        const Cancel* cancel = nullptr);

    const std::map<std::string, int>& stats() const { return stats_; }
    const std::map<std::string, double>& timings() const { return timings_; }
    void clearCache() {
        lru_.clear();
        index_.clear();
        drawingModelCache_.clear();
        sub_.clear();
    }
    const SubResults& subResults() const { return sub_; }
    long long featurePasses() const { return featurePasses_; }
    int featureThreadsMax() const { return featureThreadsMax_; }
    long long drawingModelBuilds() const { return drawingModelBuilds_; }
    void preload(const std::vector<std::pair<uint64_t, EvalPtr>>& entries);
    void startRecording();
    std::vector<std::pair<uint64_t, EvalPtr>> stopRecording();
    long long evaluations() const { return evaluations_; }
    long long parallelPasses() const { return parallelPasses_; }
    int parallelThreadsMax() const { return parallelThreadsMax_; }
    static uint64_t initialKey();

    static uint64_t evaluatorKey(const doc::Document& d, const doc::Feature& f, uint64_t inputKey,
                                 const expr::VariableTable& vars);

private:
    EvalPtr evaluate(const doc::Document& d, const doc::Feature& f, int featureIndex, const StatePtr& input,
                     const expr::VariableTable& vars, const Cancel* cancel, bool& cancelledOut);
    EvalPtr evaluateFeature(const doc::Document& d, const doc::Feature& f, int featureIndex, const StatePtr& input,
                            const expr::VariableTable& vars, const Cancel* cancel, bool& cancelledOut);
    EvalPtr evalShellDraft(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut);
    EvalPtr evalSweep(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut);
    EvalPtr evalImport(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut);
    EvalPtr evalSurfaceCopy(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st);
    EvalPtr evalThread(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut);
    EvalPtr evalTaperThread(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st);
    EvalPtr evalHole(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut);
    EvalPtr evalGear(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut);
    EvalPtr evalSprocket(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut);
    EvalPtr evalPulleyGroove(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut);
    EvalPtr evalDrive(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st);
    EvalPtr evalGearRack(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut);
    EvalPtr evalGearSpur(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut, const Json& def);
    EvalPtr evalGearBevel(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut);
    EvalPtr evalGearWorm(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut);
    EvalPtr evalGearWormWheel(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut);
    EvalPtr evalRib(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut);
    EvalPtr evalHelicalSweep(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut);
    EvalPtr evalConnection(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut);
    EvalPtr evalConnectionCut(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut);
    EvalPtr evalTabSlot(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut);
    EvalPtr evalSheetOps(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut);
    bool rebuildSheetLocal(detail::Ctx& c, std::shared_ptr<const PartState>& local, int piece, const std::vector<sheet::PieceOp>& ops);
    EvalPtr evalFrame(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut);
    EvalPtr evalSheet(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut);
    EvalPtr evalSheetExtrude(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut,
                             const doc::ExtrudeData* x, const SketchEntry& se, const std::vector<const sketch::Region*>& regions,
                             bool& handled);
    EvalPtr evalSheetHole(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut,
                          const std::vector<std::pair<std::string, Point3>>& points, const Vec3& dir, double diameter,
                          const SheetHoleForm& form);
    struct SheetEdgeRef {
        int body = 0, logical = 0;
        std::string name, path;
    };
    EvalPtr evalSheetEdge(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut,
                          const std::vector<SheetEdgeRef>& edges, double size, double size2, double angle, bool flip);
    EvalPtr evalSheetPattern(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut);
    static bool sheetIntact(const PartState& in);
    EvalPtr sheetRebuild(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut,
                         sheet::Model model, const SheetCheck& check = SheetCheck());
    EvalPtr evalLoft(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut);
    EvalPtr evalExtrude(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut, const doc::ExtrudeData* x);
    EvalPtr evalRevolve(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut, const doc::RevolveData* rv);
    EvalPtr evalEdgeFeature(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut, const doc::EdgeFeatureData* ef);
    bool drawingModels(const doc::Document& d, PartResult& res, uint64_t revision, const Cancel* cancel, const LinkMap* links,
                       const std::string& selfPath);
    EvalPtr cacheGet(uint64_t key);
    void cachePut(uint64_t key, EvalPtr r);
    struct PartJob {
        doc::Document pd;
        std::string file;
        expr::VariableTable vars;
        std::string element;
        StatePtr final;
        uint64_t finalKey = 0;
    };
    bool regeneratePartJobs(std::vector<PartJob>& jobs, uint64_t revision, const Cancel* cancel, const LinkMap* links);
    const RegenEngine* parent_ = nullptr;
    void prefetchFeatures(const doc::Document& d, const StatePtr& init, uint64_t initKey, const expr::VariableTable& vars,
                          const Cancel* cancel);
    SubResults sub_;
    long long featurePasses_ = 0;
    int featureThreadsMax_ = 0;
    long long parallelPasses_ = 0;
    int parallelThreadsMax_ = 0;
    std::optional<AssemblyPtr> nestedAssembly(const doc::Document& D, const doc::Element& asmEl, const std::string& file,
                                              uint64_t revision, const Cancel* cancel, const LinkMap* links,
                                              const expr::VariableTable& vars, const std::vector<std::string>& chain,
                                              const std::vector<doc::Instance::FormPlacement>& form);

    const kernel::Kernel& k_;
    std::vector<std::string> asmChain_;
    bool nestedCall_ = false;
    bool flexPass_ = false;
    std::optional<PartResult> regenerateFlex(const doc::Document& d, uint64_t revision, const Cancel* cancel, bool countStats,
                                             const LinkMap* links, const std::string& selfPath, const expr::VariableTable* vars);
    std::map<std::string, AssemblyPtr>* nestedMemo_ = nullptr;
    std::map<std::string, int> stats_;
    std::vector<std::string> contextBuilding_;
    std::vector<std::string> contextSolving_;
    std::map<std::string, double> timings_;
    std::list<std::pair<uint64_t, EvalPtr>> lru_;
    std::map<uint64_t, std::list<std::pair<uint64_t, EvalPtr>>::iterator> index_;
    long long evaluations_ = 0;
    bool recording_ = false;
    std::vector<std::pair<uint64_t, EvalPtr>> recorded_;
    std::map<uint64_t, size_t> recordedIndex_;
    void record(uint64_t key, const EvalPtr& r);
    struct CachedDrawingModel {
        uint64_t fingerprint = 0;
        size_t fingerprintSize = 0;
        DrawingModel model;
        std::map<std::string, DrawingModel> variants;
        std::vector<std::pair<uint64_t, EvalPtr>> entries;
        std::vector<std::shared_ptr<const void>> keep;
    };
    std::map<std::string, CachedDrawingModel> drawingModelCache_;
    std::vector<std::pair<uint64_t, EvalPtr>>* capture_ = nullptr;
    long long drawingModelBuilds_ = 0;
};

std::optional<Error> instanceVariablesError(const doc::Instance& in, const doc::Document& target);
std::optional<Error> placeDiameterWarning(const doc::Instance& in, const doc::LibraryPart& copy);
expr::VariableTable subassemblyVariableTable(const expr::VariableTable& docTable, const std::string& qualifier, const doc::Document& target,
                                             bool sameFile);
uint64_t variableTableDigest(const expr::VariableTable& t);

StatePtr sheetFlatState(const kernel::Kernel& k, const PartState& s);

std::vector<expr::VariableEntry> dimensionNames(const doc::Feature& f, const expr::VariableTable& vars, const expr::DocumentUnits& units,
                                                const sketch::SketchResult* solved);

std::optional<sketch::Projection> bodyTargetGeometry(const std::string& kind, const kernel::Shape& shape, int face, const Plane& frame,
                                                     const kernel::Kernel& k);
inline constexpr double SILHOUETTE_PARALLEL_TOL = 1e-7;
inline constexpr double BODY_TARGET_PLANE_TOL = 1e-4;

void referenceWarnings(const naming::ResolveResult& rr, const std::string& name, std::vector<Message>& out);

std::vector<AssemblyDatum> ownAssemblyDatums(const doc::Element& el, const PartState& final);
AssemblyPtr withLateMates(const kernel::Kernel& k, const doc::Element& A, const expr::VariableTable& vars, const expr::DocumentUnits& units,
                          const AssemblyPtr& a, const AssemblyPtr& before, const PartState& final);
void detail_contextNames(const Json& j, std::vector<std::string>& out);

std::string featureRecord(const doc::Feature& f);
void addProjection(KeyBytes& kb, const sketch::Projection& p);
void addProfile(KeyBytes& kb, const kernel::Profile& p);
kernel::Profile toKernelProfile(const sketch::Region& r, const Plane& frame);
std::optional<Vec3> csysAxisDir(const Plane& cs, const std::string& which);

void rebuildAssemblyState(const kernel::Kernel& k, PartState& v, const std::map<std::string, kernel::Shape>& world = {});
AssemblyPtr assemblyWithFeatures(const AssemblyPtr& a, const PartState& final, uint64_t finalKey);

void withoutOwnedCuts(doc::Element& el, const std::string& assemblyId, bool sameDocument, const std::string& partFile,
                      const std::string& assemblyFile);

std::string pointOutput(const std::string& output, size_t k);
bool isAxisList(const Json& v);
solutions::TableData libraryCopyTable(const doc::LibraryPart& lp);
Json frameJson(const ConnectionFrame& f);
ConnectionFrame frameFromJson(const Json& j);
Motion3 connectionPartMotion(const ConnectionFrame& f, const solutions::PartPlan& p);

}
