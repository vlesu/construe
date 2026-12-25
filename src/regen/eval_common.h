// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "regen/state.h"
#include "regen/motion.h"
#include "regen/resolve_ref.h"
#include "base_geom/constants.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/types.h"
#include "kernel/operation_params.h"
#include "kernel/queries.h"
#include "base_error/cancel.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace construe::regen::detail {

bool mergeRefError(std::vector<Message>& messages, const Error& e);

std::string kernelFailureDetail(const Error& e);

struct Ctx {
    const kernel::Kernel& k;
    const doc::Document& d;
    const doc::Feature& f;
    std::string fpath;
    const expr::VariableTable& vars;
    expr::DocumentUnits units;
    const Cancel* cancel;
    std::vector<Message> messages;
    bool cancelled = false;

    void error(Error e, const std::string& sub = {}) { push(true, std::move(e), sub); }
    void warning(Error e, const std::string& sub = {}) { push(false, std::move(e), sub); }
    void push(bool isError, Error e, const std::string& sub) {
        if (!sub.empty()) e.at(fpath + sub);
        else if (!e.path && !fpath.empty()) e.at(fpath);
        if (isError && mergeRefError(messages, e)) return;
        messages.push_back({isError, std::move(e)});
    }
    void badValue(const std::string& name, double actual, const std::string& sub) {
        error(Error("REGEN_BAD_VALUE").with("name", name).with("actual", actual), sub);
    }
    void badValue(const std::string& name, const std::string& sub) { error(Error("REGEN_BAD_VALUE").with("name", name), sub); }
    bool hasError() const {
        for (const auto& m : messages)
            if (m.error) return true;
        return false;
    }

    std::optional<double> field(const std::string& text, expr::Expected expected, const std::string& sub) {
        auto q = expr::evaluateField(text, expected, vars.env(), units);
        if (!q) {
            error(q.error(), sub);
            return std::nullopt;
        }
        return q->value;
    }

    void kernelError(const Error& e) {
        if (e.code == "KERNEL_CANCELLED") {
            cancelled = true;
            return;
        }
        if (e.code == "KERNEL_INVALID_INDEX" || e.code == "KERNEL_INTERNAL") {
            error(Error("REGEN_KERNEL_FAILURE").with("detail", kernelFailureDetail(e)));
            return;
        }
        error(e);
    }
    void kernelWarnings(const std::vector<Error>& ws) {
        for (const auto& w : ws)
            if (w.code != "KERNEL_HISTORY_INCOMPLETE") warning(w);
    }
};

inline EvalPtr cancelledResult(bool& cancelledOut) {
    cancelledOut = true;
    return nullptr;
}
std::string pointText(const Point3& p);
bool noSelfIntersection(Ctx& c, const kernel::Shape& s, const std::vector<std::string>& bases);
EvalPtr fail(Ctx& c, const StatePtr& input, bool& cancelledOut, kernel::Shape tool = {});

void nameTableMessages(Ctx& c, const PartState& in, const PartState& out);
EvalPtr finish(Ctx& c, StatePtr out, kernel::Shape tool = {});
void rename(const kernel::Kernel& k, PartState& s);
std::vector<std::string> bodyKeys(const kernel::Kernel& k, const std::vector<Body>& bodies);
std::vector<Body> split(const kernel::Kernel& k, const kernel::Shape& s, const std::vector<std::string>& bases);
void assignIds(const kernel::Kernel& k, std::vector<Body>& parts, const std::string& prefix, bool sPrefix, bool singleKeepsPrefix);
naming::InputNames inputOf(const std::vector<std::string>& bases);
naming::InputNames bodyInputNames(const PartState& in, int body, const std::vector<std::string>& bases);
bool repeatDress(Ctx& c, PartState& st, const std::string& featureId, const DressEntry& d,
                 const std::vector<std::pair<std::string, kernel::Motion>>& motions, std::vector<std::string>& skipped);
doc::Profiles profilesFromJson(const Json& d);

struct KnurlTool;
struct ToolBuild {
    kernel::Shape shape;
    std::vector<std::string> bases;
    bool ok = false;
    std::shared_ptr<const KnurlTool> knurl;
};
struct KnurlTool {
    kernel::KnurlSpec spec;
    std::vector<std::vector<std::string>> bases;
    std::function<bool(const Motion3&, ToolBuild&)> full;
    Motion3 motion;
};
BBox3 knurlBox(const kernel::KnurlSpec& k);

ToolBuild generatedTool(Ctx& c, const kernel::OpResult& r);
std::pair<std::vector<kernel::PathSegment>, std::string> chainCurves(const std::vector<WorldCurve>& curves,
                                                                     const std::function<double(const Point3&)>& score);
std::vector<Point3> chainPoints(const std::vector<kernel::PathSegment>& chain, int arcPoints);
bool uniteTool(Ctx& c, const std::vector<kernel::Shape>& shapes, const std::vector<std::vector<std::string>>& bases, ToolBuild& tb);

template <class MakeOne>
ToolBuild buildTool(Ctx& c, const std::vector<const sketch::Region*>& regions, MakeOne makeOne) {
    ToolBuild tb;
    std::vector<kernel::Shape> shapes;
    std::vector<std::vector<std::string>> bases;
    for (const sketch::Region* r : regions) {
        if (cancelled(c.cancel)) {
            c.cancelled = true;
            return tb;
        }
        auto res = makeOne(*r);
        if (!res) {
            c.kernelError(res.error());
            return tb;
        }
        ToolBuild one = generatedTool(c, *res);
        bases.push_back(std::move(one.bases));
        shapes.push_back(one.shape);
    }
    if (shapes.empty() || !uniteTool(c, shapes, bases, tb)) return tb;
    tb.ok = !tb.shape.null();
    return tb;
}

bool uniteInto(Ctx& c, ToolBuild& total, const ToolBuild& piece);
void suffixSides(std::vector<std::string>& bases, const std::string& featureId, const std::string& suffix);

struct CommitOptions {
    std::function<bool()> apply;
    std::function<void()> onCommitted;
};
EvalPtr commitTool(Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, const std::string& operation,
                   const ToolBuild& tool, bool& cancelledOut, const CommitOptions& opt = {});

bool applyOperation(Ctx& c, PartState& st, const std::string& operation, const ToolBuild& tool);
bool booleanChanged(const kernel::OpResult& r);
bool applyAssemblyOperation(Ctx& c, PartState& st, const std::string& operation, const ToolBuild& tool);
std::vector<kernel::Shape> operationBounds(Ctx& c, const PartState& st);
struct ExtentOptions {
    double minDepth = 0;
    bool bothAllowed = true;
    bool bounds = true;
    bool quiet = false;
};
std::optional<kernel::Extent> resolveExtent(Ctx& c, const PartState& st, const std::string& type, const std::string& depth,
                                            const ExtentOptions& opt = {});
std::pair<double, double> extentInterval(const kernel::Extent& e, bool reverse);
kernel::Profile translatedProfile(kernel::Profile p, const Vec3& v);
std::optional<kernel::Shape> throughAllBounds(Ctx& c, const PartState& st);
std::optional<double> blindDepth(Ctx& c, const std::string& text, const std::string& name, const std::string& sub, double min = 0);
std::optional<std::vector<double>> holeUpToDepths(Ctx& c, const PartState& in, const PartState& st, const Json& end,
                                                  const std::vector<Point3>& points, const Vec3& d, const Vec3& n);
bool applyPartsHoleOperation(Ctx& c, PartState& st, const ToolBuild& tool, std::vector<std::string>& sources,
                             std::vector<std::string>& changedAll);
bool applyPartsOperation(Ctx& c, PartState& st, const std::string& operation, const ToolBuild& tool,
                         const std::function<bool(const std::string&)>& target, std::vector<std::string>& changedOut);
std::optional<naming::EntityRef> resolveOne(Ctx& c, const PartState& in, const std::string& name, naming::EntityKind kind,
                                            const std::string& sub, SplitPolicy policy = SplitPolicy::None);
const PartState& refStateOf(const PartState& in, const Json& r);
struct ResolvedRef {
    std::string name;
    std::vector<naming::EntityRef> entities;
};
struct ResolvedRefs {
    std::vector<ResolvedRef> refs;
    std::vector<std::string> lost, ambiguous;
};
ResolvedRefs resolveMany(Ctx& c, const PartState& in, const std::vector<std::string>& names, naming::EntityKind kind,
                         const std::string& sub);
Error refGeometry(const std::string& name, const std::string& detail);
struct CylinderFace {
    const naming::FaceEntry* face = nullptr;
    const kernel::Shape* shape = nullptr;
    kernel::SurfaceInfo surface;
    Vec3 axis = Vec3::UnitZ();
    bool internal = false;
};
std::optional<CylinderFace> cylinderFaceRef(Ctx& c, const PartState& in, const std::string& name, const std::string& sub);
std::optional<Plane> refPlane(Ctx& c, const PartState& in, const Json& r, const std::string& sub);
std::optional<Point3> refPoint(Ctx& c, const PartState& in, const Json& r, const std::string& sub);
inline constexpr double UP_TO_PLANAR_TOL = 1e-4;
inline constexpr double UP_TO_CURVE_DEFLECTION = 0.01;
struct TargetGeom {
    enum class Kind { Point, Line, Circle, PlanarCurve, Plane, Face, Surface };
    Kind kind = Kind::Point;
    Point3 point = Point3::Zero();
    Vec3 dir = Vec3::UnitZ();
    double radius = 0;
    kernel::SurfaceInfo surface;
    const kernel::Shape* body = nullptr;
    const std::vector<std::string>* bodyBases = nullptr;
    int face = -1;
    std::string faceBase;
    const approx::Surface3* param = nullptr;
    std::shared_ptr<const kernel::Shape> owned;
    std::shared_ptr<const std::vector<std::string>> ownedBases;
};
std::optional<TargetGeom> resolveTarget(Ctx& c, const PartState& in, const Json& r, const std::string& sub);
std::optional<Plane> csysRecord(Ctx& c, const PartState& in, const Json& r, const std::string& sub);
struct CurveFn {
    double s0 = 0, s1 = 1;
    std::function<bool(double, Point3&, Vec3&, Vec3&)> eval;
};
std::optional<CurveFn> curveFn(Ctx& c, const PartState& in, const Json& r, const std::string& sub);
double speed(const CurveFn& f, double s);
double lengthTo(const CurveFn& f, double s);
bool evalCsys(Ctx& c, const PartState& in, PartState& st, const doc::Feature& f);
bool evalPoint(Ctx& c, const PartState& in, PartState& st, const doc::Feature& f);
void evalSketch3d(Ctx& c, const PartState& in, PartState& st, const doc::Feature& f);
bool evalNormalToCurve(Ctx& c, const PartState& in, PartState& st, const doc::Feature& f);
bool evalParamGeometry(Ctx& c, const PartState& in, PartState& st, const doc::Feature& f);
EvalPtr evalSolidFromSurface(Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut);
EvalPtr evalThicken(Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut);
EvalPtr evalSurfaceTrim(Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut);
EvalPtr evalPartingLine(Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st);
EvalPtr evalMold(Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut);
EvalPtr evalMoldSide(Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut);
EvalPtr evalMoldInsert(Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut);
EvalPtr evalMoldFeed(Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut);
EvalPtr evalDerive(Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st);
EvalPtr evalMoldPocket(Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut);
EvalPtr evalMoldCooling(Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut);
EvalPtr evalFreeform(Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut);
std::optional<Result<approx::Curve3>> sketchCurve3(const sketch::Entity& e, const SketchEntry& se, double tol);
using RebuildTool = std::function<std::optional<ToolBuild>(const std::string& id, const kernel::Motion& m, Error& err)>;
bool rebuildsCopies(const doc::Feature& f);
std::string rebuildSketch(const doc::Feature& f);
void moveSketch(SketchEntry& se, const kernel::Motion& m);
bool evalPattern(Ctx& c, const PartState& in, PartState& st, kernel::Shape& preview, const RebuildTool& rebuild = {});
struct PatternInstance {
    std::string label;
    kernel::Motion m;
};
std::vector<std::pair<std::string, size_t>> patternSourceIds(Ctx& c);
std::optional<std::vector<PatternInstance>> patternInstances(Ctx& c, const PartState& in);
std::optional<std::vector<PatternInstance>> curveFillInstances(Ctx& c, const PartState& in, const Point3& ref);
void copyFeatureState(Ctx& c, const PartState& in, PartState& st, const std::string& src, const std::string& dst,
                      const std::vector<PatternInstance>& inst, bool mirrored);
bool evalRefGeometry(Ctx& c, const PartState& in, PartState& st, const doc::Feature& f);
const SketchEntry* sketchOf(Ctx& c, const PartState& input, const std::string& id);
std::vector<const sketch::Region*> selectRegions(Ctx& c, const SketchEntry& se, const doc::Profiles& p, const std::string& sketchId);

uint64_t instanceKey(uint64_t h, const std::string& path, uint64_t stateKey, const Motion3& M);
const doc::Instance* contextInstance(const doc::Document& d, const doc::Element& el, const std::string& path);
DatumSketch datumSketchOf(const doc::Feature& f, const SketchEntry& se);
std::string formulaPath(const sketch::SketchData& s, const Error& e);

}
