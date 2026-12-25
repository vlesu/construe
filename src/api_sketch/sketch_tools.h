// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/session_types.h"
#include "api_sketch/host.h"
#include "api_sketch/sketch_ops.h"
#include "api_sketch/sketch_tools_types.h"
#include "sketch/spline_edit.h"
#include "sketch/trim.h"
#include "api_sketch/sketch_types.h"

#include <functional>

namespace construe::api {

class SketchToolsApi {
public:
    explicit SketchToolsApi(Session& s) : s_(s) {}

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
    Result<std::map<std::string, std::string>> sketchCorner(const std::string& point, const std::string& v1, const std::string& v2,
                                                            bool v2Angle, bool fillet);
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
    Result<std::string> sketchGroupCreate(const std::string& type, const std::vector<std::string>& sources, const Json& params);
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

private:
    std::vector<sketch::ExtendTarget> extendTargets() const;
    Status commitSketchEdit(doc::Document nd, const sketch::SketchData& before, sketch::SketchData after,
                            const std::set<std::string>& retyped, const std::string& undoKey);

    api_sketch::SketchHost& self() { return s_; }
    const api_sketch::SketchHost& self() const { return s_; }

    api_sketch::SketchHost s_;
};

}
