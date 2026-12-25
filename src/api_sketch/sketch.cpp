// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_sketch/sketch.h"

#include "api/errors.h"
#include "api/theme_host.h"
#include "api_sketch/sketch_feature.h"
#include "doc/model.h"
#include "api_sketch/host.h"
#include "api_sketch/sketch_tools.h"
#include "sketch/sketch.h"
#include "sketch/trim.h"

#include <utility>

namespace construe::api_sketch {

Sketch::Sketch(Session& s) : s_(&s) {}

Sketch of(Session& s) {
    return Sketch(s);
}

const Sketch of(const Session& s) {
    return Sketch(const_cast<Session&>(s));
}

Status Sketch::setSketchGridStep(double stepMm) {
    return SketchHost(*s_).setSketchGridStep(stepMm);
}

Result<std::string> Sketch::placeFacePoint(const std::optional<std::string>& sketch, const std::string& faceRef, const std::array<double, 3>& at) {
    return SketchHost(*s_).placeFacePoint(sketch, faceRef, at);
}

Result<std::string> Sketch::createSketch(const Json& plane, const std::vector<Json>& aux) {
    return SketchHost(*s_).createSketch(plane, aux);
}

Status Sketch::enterSketch(const std::string& featureId) {
    return ThemeHost(*s_).openSketch(featureId);
}

Status Sketch::exitSketch() {
    return ThemeHost(*s_).closeSketch();
}

Status Sketch::sketchCancel() {
    return ThemeHost(*s_).cancelSketch();
}

bool Sketch::sketchChanged() const {
    return ThemeHost(*s_).sketchChanged();
}

Result<std::map<std::string, std::string>> Sketch::sketchAdd(const Json& items) {
    return SketchHost(*s_).sketchAdd(items);
}

Status Sketch::sketchUpdate(const Json& changes) {
    return SketchHost(*s_).sketchUpdate(changes);
}

Status Sketch::sketchDelete(const std::vector<std::string>& ids) {
    return SketchHost(*s_).sketchDelete(ids);
}

Result<std::vector<Point2>> Sketch::sketchPointMotions(const std::string& pointId) const {
    return SketchHost(*s_).sketchPointMotions(pointId);
}

Status Sketch::sketchDragBegin(const std::string& entityId, const Point2& grabPoint) {
    return ThemeHost(*s_).beginDrag(entityId, grabPoint);
}

Result<SketchState> Sketch::sketchDragUpdate(const Point2& targetPoint) {
    auto r = ThemeHost(*s_).dragTo(targetPoint);
    if (r) SketchHost::setDragState(*s_, r->result.state);
    return r;
}

Status Sketch::sketchDragEnd(bool commit) {
    SketchHost::setDragState(*s_, std::nullopt);
    return ThemeHost(*s_).endDrag(commit);
}

expr::VariableTable Sketch::sketchVariables(const std::string& featureId) const {
    SketchHost h(*s_);
    return h.sketchVariables(h.doc(), featureId);
}

expr::VariableTable Sketch::sketchVariables(const doc::Document& d, const std::string& featureId) const {
    return SketchHost(*s_).sketchVariables(d, featureId);
}

Status Sketch::applyDimensionNames(doc::Document& nd, const std::string& sketchId, const sketch::SketchData& before, const sketch::SketchData& after) const {
    return SketchHost(*s_).applyDimensionNames(nd, sketchId, before, after);
}

Result<SketchState> Sketch::sketchState(const std::string& featureId) const {
    return ThemeHost(*s_).sketchState(featureId);
}

Result<SketchState> Sketch::sketchAddPreview(const Json& items) const {
    return SketchHost(*s_).sketchAddPreview(items);
}

Result<std::vector<std::optional<sketch::Projection>>> Sketch::projectionPreview(const std::string& sketchId, const std::vector<std::string>& sources) const {
    return SketchHost(*s_).projectionPreview(sketchId, sources);
}

Result<std::vector<std::string>> Sketch::sketchEdgeContour(const std::string& sketchId, const std::string& edge) const {
    return SketchHost(*s_).sketchEdgeContour(sketchId, edge);
}

Result<std::vector<std::string>> Sketch::sketchFaceEdges(const std::string& sketchId, const std::string& face) const {
    return SketchHost(*s_).sketchFaceEdges(sketchId, face);
}

Result<std::shared_ptr<const std::vector<regen::BodyTarget>>> Sketch::sketchBodyTargets(const std::string& sketchId) const {
    return SketchHost(*s_).sketchBodyTargets(sketchId);
}

Result<RegionMesh> Sketch::regionMesh(const std::string& sketchFeatureId, const std::string& regionId, double chordTol) const {
    return SketchHost(*s_).regionMesh(sketchFeatureId, regionId, chordTol);
}

Result<sketch::TrimPlan> Sketch::sketchTrimPreview(const std::string& curve, const Point2& pick) const {
    return SketchHost(*s_).sketchTrimPreview(curve, pick);
}

Result<std::string> Sketch::sketchYieldAuto(const std::vector<std::string>& added) {
    return api::SketchToolsApi(*s_).sketchYieldAuto(added);
}

Result<std::vector<std::string>> Sketch::sketchFullyDefine(const FullyDefineLayout& layout, bool splines) {
    return api::SketchToolsApi(*s_).sketchFullyDefine(layout, splines);
}

Result<std::vector<std::string>> Sketch::sketchFullyDefineWith(const FullyDefineLayout& layout, const std::function<std::string(double, bool)>& valueText, bool splines) {
    return api::SketchToolsApi(*s_).sketchFullyDefineWith(layout, valueText, splines);
}

Result<std::string> Sketch::sketchStrengthen(const std::string& weakId, const std::optional<std::string>& value, const std::optional<Point2>& label) {
    return api::SketchToolsApi(*s_).sketchStrengthen(weakId, value, label);
}

Result<std::map<std::string, std::string>> Sketch::sketchFillet(const std::string& point, const std::string& radius) {
    return api::SketchToolsApi(*s_).sketchFillet(point, radius);
}

Result<std::map<std::string, std::string>> Sketch::sketchChamfer(const std::string& point, const std::string& d1, const std::string& second, bool secondIsAngle) {
    return api::SketchToolsApi(*s_).sketchChamfer(point, d1, second, secondIsAngle);
}

Result<std::map<std::string, std::string>> Sketch::sketchCorner(const std::string& point, const std::string& v1, const std::string& v2, bool v2Angle, bool fillet) {
    return api::SketchToolsApi(*s_).sketchCorner(point, v1, v2, v2Angle, fillet);
}

Result<TrimResult> Sketch::sketchTrim(const std::string& curve, const Point2& pick) {
    return api::SketchToolsApi(*s_).sketchTrim(curve, pick);
}

Result<ExtendResult> Sketch::sketchExtend(const std::vector<sketch::ExtendPick>& picks) {
    return api::SketchToolsApi(*s_).sketchExtend(picks);
}

Result<SplitResult> Sketch::sketchSplit(const std::string& curve, const std::vector<Point2>& at) {
    return api::SketchToolsApi(*s_).sketchSplit(curve, at);
}

Result<SplitResult> Sketch::sketchSplitAtIntersections(const std::vector<std::string>& curves) {
    return api::SketchToolsApi(*s_).sketchSplitAtIntersections(curves);
}

Result<SplineEditResult> Sketch::sketchSplineEdit(const std::string& spline, const sketch::SplineEditOp& op) {
    return api::SketchToolsApi(*s_).sketchSplineEdit(spline, op);
}

Result<TrimResult> Sketch::sketchTrimPath(const std::vector<Point2>& path) {
    return api::SketchToolsApi(*s_).sketchTrimPath(path);
}

Result<TrimResult> Sketch::sketchCorner(const std::string& a, const std::optional<Point2>& pickA, const std::string& b, const std::optional<Point2>& pickB) {
    return api::SketchToolsApi(*s_).sketchCorner(a, pickA, b, pickB);
}

Result<DuplicateMerge> Sketch::sketchMergeDuplicate(const std::string& curve) {
    return api::SketchToolsApi(*s_).sketchMergeDuplicate(curve);
}

Result<std::vector<std::string>> Sketch::sketchDetachProjection(const std::vector<std::string>& ids) {
    return api::SketchToolsApi(*s_).sketchDetachProjection(ids);
}

Result<std::string> Sketch::sketchGroupCreate(const std::string& type, const std::vector<std::string>& sources, const Json& params) {
    return api::SketchToolsApi(*s_).sketchGroupCreate(type, sources, params);
}

Status Sketch::sketchGroupUpdate(const std::string& id, const std::vector<std::string>& sources, const Json& params) {
    return api::SketchToolsApi(*s_).sketchGroupUpdate(id, sources, params);
}

Status Sketch::sketchGroupUnlink(const std::string& id) {
    return api::SketchToolsApi(*s_).sketchGroupUnlink(id);
}

Status Sketch::sketchSetUnderlay(const std::optional<sketch::Underlay>& underlay) {
    return api::SketchToolsApi(*s_).sketchSetUnderlay(underlay);
}

std::string Sketch::underlayImageType(const std::string& bytes) {
    return api::SketchToolsApi::underlayImageType(bytes);
}

Status Sketch::sketchSetWeakAnchor(const std::string& point) {
    return api::SketchToolsApi(*s_).sketchSetWeakAnchor(point);
}

Status Sketch::sketchSetWeakChain(const std::string& point, bool on) {
    return api::SketchToolsApi(*s_).sketchSetWeakChain(point, on);
}

Status Sketch::sketchSetFormula(const std::string& id, const Json& formula) {
    return api::SketchToolsApi(*s_).sketchSetFormula(id, formula);
}

Status Sketch::sketchFormulaCheck(const Json& formula) const {
    return api::SketchToolsApi(*s_).sketchFormulaCheck(formula);
}

Status Sketch::sketchToSpline(const std::vector<std::string>& ids) {
    return api::SketchToolsApi(*s_).sketchToSpline(ids);
}

Result<TransformResult> Sketch::sketchTransform(const std::vector<std::string>& ids, const sketchops::Motion& motion, int copies,
                                                bool keepRelations) {
    return api::SketchToolsApi(*s_).sketchTransform(ids, motion, copies, keepRelations);
}

Result<Plane> Sketch::curvePlane(const std::string& curve) const {
    return api::SketchToolsApi(*s_).curvePlane(curve);
}

Result<std::string> Sketch::sketchFromCurve(const std::string& curve) {
    return api::SketchToolsApi(*s_).sketchFromCurve(curve);
}

Result<sketch::ExtendPlan> Sketch::sketchExtendPreview(const std::string& curve, const std::optional<Point2>& pick) const {
    return api::SketchToolsApi(*s_).sketchExtendPreview(curve, pick);
}

}
