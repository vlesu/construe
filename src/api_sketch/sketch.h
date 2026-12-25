// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_sketch/api_sketch_export.h"

#include "api_sketch/sketch_types.h"
#include "api_sketch/sketch_tools_types.h"

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace construe::sketch {
struct SketchData;
struct TrimPlan;
struct ExtendPick;
struct ExtendPlan;
struct SplineEditOp;
struct Underlay;
}

namespace construe::api::sketchops {
struct Motion;
}

namespace construe::api {

class Session;

}

namespace construe::api_sketch {

using namespace construe::api;

class CONSTRUE_API_SKETCH_API Sketch {
public:
    explicit Sketch(Session& s);

    Status setSketchGridStep(double stepMm);
    Result<std::string> placeFacePoint(const std::optional<std::string>& sketch, const std::string& faceRef,
                                       const std::array<double, 3>& at);
    Result<std::string> createSketch(const Json& plane, const std::vector<Json>& aux = {});
    Status enterSketch(const std::string& featureId);
    Status exitSketch();
    Status sketchCancel();
    bool sketchChanged() const;
    Result<std::map<std::string, std::string>> sketchAdd(const Json& items);
    Status sketchUpdate(const Json& changes);
    Status sketchDelete(const std::vector<std::string>& ids);
    Result<std::vector<Point2>> sketchPointMotions(const std::string& pointId) const;
    Status sketchDragBegin(const std::string& entityId, const Point2& grabPoint);
    Result<SketchState> sketchDragUpdate(const Point2& targetPoint);
    Status sketchDragEnd(bool commit);
    expr::VariableTable sketchVariables(const std::string& featureId) const;
    expr::VariableTable sketchVariables(const doc::Document& d, const std::string& featureId) const;
    Status applyDimensionNames(doc::Document& nd, const std::string& sketchId, const sketch::SketchData& before,
                               const sketch::SketchData& after) const;
    Result<SketchState> sketchState(const std::string& featureId) const;
    Result<SketchState> sketchAddPreview(const Json& items) const;
    Result<std::vector<std::optional<sketch::Projection>>> projectionPreview(const std::string& sketchId,
                                                                             const std::vector<std::string>& sources) const;
    Result<std::vector<std::string>> sketchEdgeContour(const std::string& sketchId, const std::string& edge) const;
    Result<std::vector<std::string>> sketchFaceEdges(const std::string& sketchId, const std::string& face) const;
    Result<std::shared_ptr<const std::vector<regen::BodyTarget>>> sketchBodyTargets(const std::string& sketchId) const;
    Result<RegionMesh> regionMesh(const std::string& sketchFeatureId, const std::string& regionId, double chordTol) const;
    Result<sketch::TrimPlan> sketchTrimPreview(const std::string& curve, const Point2& pick) const;

    Result<std::string> sketchYieldAuto(const std::vector<std::string>& added);
    Result<std::vector<std::string>> sketchFullyDefine(const FullyDefineLayout& layout = {}, bool splines = true);
    Result<std::vector<std::string>> sketchFullyDefineWith(const FullyDefineLayout& layout,
                                                           const std::function<std::string(double, bool)>& valueText,
                                                           bool splines = true);
    Result<std::string> sketchStrengthen(const std::string& weakId, const std::optional<std::string>& value = std::nullopt,
                                         const std::optional<Point2>& label = std::nullopt);
    Result<std::map<std::string, std::string>> sketchFillet(const std::string& point, const std::string& radius);
    Result<std::map<std::string, std::string>> sketchChamfer(const std::string& point, const std::string& d1,
                                                             const std::string& second, bool secondIsAngle);
    Result<std::map<std::string, std::string>> sketchCorner(const std::string& point, const std::string& v1,
                                                            const std::string& v2, bool v2Angle, bool fillet);
    Result<TrimResult> sketchTrim(const std::string& curve, const Point2& pick);
    Result<ExtendResult> sketchExtend(const std::vector<sketch::ExtendPick>& picks);
    Result<SplitResult> sketchSplit(const std::string& curve, const std::vector<Point2>& at);
    Result<SplitResult> sketchSplitAtIntersections(const std::vector<std::string>& curves);
    Result<SplineEditResult> sketchSplineEdit(const std::string& spline, const sketch::SplineEditOp& op);
    Result<TrimResult> sketchTrimPath(const std::vector<Point2>& path);
    Result<TrimResult> sketchCorner(const std::string& a, const std::optional<Point2>& pickA, const std::string& b,
                                    const std::optional<Point2>& pickB);
    Result<DuplicateMerge> sketchMergeDuplicate(const std::string& curve);
    Result<std::vector<std::string>> sketchDetachProjection(const std::vector<std::string>& ids);
    Result<std::string> sketchGroupCreate(const std::string& type, const std::vector<std::string>& sources,
                                          const Json& params);
    Status sketchGroupUpdate(const std::string& id, const std::vector<std::string>& sources, const Json& params);
    Status sketchGroupUnlink(const std::string& id);
    Status sketchSetUnderlay(const std::optional<sketch::Underlay>& underlay);
    static std::string underlayImageType(const std::string& bytes);
    Status sketchSetWeakAnchor(const std::string& point);
    Status sketchSetWeakChain(const std::string& point, bool on);
    Status sketchSetFormula(const std::string& id, const Json& formula);
    Status sketchFormulaCheck(const Json& formula) const;
    Status sketchToSpline(const std::vector<std::string>& ids);
    Result<TransformResult> sketchTransform(const std::vector<std::string>& ids, const sketchops::Motion& motion, int copies = 0,
                                            bool keepRelations = true);
    Result<Plane> curvePlane(const std::string& curve) const;
    Result<std::string> sketchFromCurve(const std::string& curve);
    Result<sketch::ExtendPlan> sketchExtendPreview(const std::string& curve, const std::optional<Point2>& pick) const;

    Result<VectorFileInfo> vectorFileInfo(const std::string& path) const;
    Result<std::vector<std::vector<Point2>>> vectorImportPreview(const std::string& path, const VectorImportOptions& options) const;
    Result<VectorImportResult> importVectorFile(const std::string& path, const VectorImportOptions& options,
                                                const std::optional<Json>& plane = std::nullopt);
    Status exportSketchVectors(const std::string& sketchId, const std::string& path) const;

private:
    Session* s_;
};

CONSTRUE_API_SKETCH_API Sketch of(Session& s);
CONSTRUE_API_SKETCH_API const Sketch of(const Session& s);

}
