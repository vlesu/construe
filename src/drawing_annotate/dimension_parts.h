// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "drawing_annotate/dimensions.h"
#include "drawing_annotate/sheet_signs.h"
#include "drawing_views/flat_view.h"
#include "drawing_views/view_refs.h"

#include "base_geom/geom2.h"
#include "kernel/queries.h"

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace construe::drawing::dimdetail {

const SketchFits* ctxSketchFits(const Ctx& c);

struct Setup {
    ViewMapping vp;
    regen::StatePtr state;
    std::vector<FlatBend> bends;
};
Result<Setup> setup(const doc::Sheet& sheet, const std::string& viewId, const ModelProvider& models, bool& viewError,
                    const SheetGraphics* built = nullptr);
const regen::PartState& stateOrEmpty(const regen::StatePtr& s);

Result<DimensionPreview> build(const doc::Document& d, const doc::Element* drawing, const doc::Sheet& sheet, const doc::SheetDimension& a,
                               const std::optional<Point2>& cursor, const ModelProvider& models, bool& viewError,
                               const SheetGraphics* built = nullptr, FitCache* fits = nullptr);

Ctx makeCtx(const doc::Document& d, const doc::Element* drawing, const doc::Sheet& sheet, const std::string& viewId, const Setup& su,
            const ModelProvider& models, FitCache* fits);

struct ConstructionShape {
    RefGeom geom;
    std::vector<Point2> points;
    std::optional<Error> bindError;
};
Result<ConstructionShape> constructionShape(const Ctx& c, const doc::SheetConstruction& cs);
Result<RefGeom> constructionRefGeom(const Ctx& c, const std::string& id);
bool sameRefs(const doc::SheetDimension& a, const doc::SheetDimension& b);

std::string sameHolesText(int n, bool ansi);
std::string patternStepsPrefix(int gaps, bool ansi);
std::optional<std::string> holeWallSymbol(const std::string& faceName);
inline constexpr const char* ANSI_DEPTH_SYMBOL = "\xE2\x86\xA7";

std::optional<HoleCalloutData> holeCalloutData(const Ctx& c, int faceEntry);
struct HoleCallout {
    HoleCalloutData data;
    std::string text;
    Point2 at{0, 0};
};
Result<HoleCallout> holeCalloutAt(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet, const std::string& viewId,
                                  const std::string& face, const ModelProvider& models, const SheetGraphics* built);
struct CurveLocal {
    Point2 p{0, 0}, t{1, 0};
    Point3 P = Point3::Zero();
    Vec3 tangent3 = Vec3::UnitX();
    double kappa = 0;
};
Result<CurveLocal> curveLocal(const Ctx& c, const RefGeom& g, double at, bool needCurvature);

}
