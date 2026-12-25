// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "base_error/error.h"
#include "base_json/json.h"
#include "base_geom/math.h"
#include "doc/types.h"
#include "doc/sheet_objects.h"
#include "drawing_views/build.h"
#include "drawing_annotate/drawing_annotate_export.h"
#include "drawing_views/view_refs.h"
#include "drawing_views/graphics.h"
#include "pmi/pmi.h"
#include "sketch/data.h"

#include <array>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace construe::drawing {
namespace contract {

inline constexpr double DIM_ARROW_LEN = 3.0;
inline constexpr int DIM_DECIMALS = 2;
inline constexpr double DIM_MIN_OFFSET = 1.0;
inline constexpr double DIM_ANGLE_CLAMP_DEG = 3;
inline constexpr double DIM_PICK_TIE = 0.01;
inline constexpr double DIM_TEXT_SHIFT_GAP = 1.0;
inline constexpr double DIM_TEXT_SNAP_MM = 1.0;
inline constexpr double MODEL_DIM_VALUE_TOL = 1e-4;
inline constexpr double MODEL_DIM_OFFSET_MM = 10;

struct DimensionPreview {
    doc::SheetDimension dimension;
    std::vector<Primitive> primitives;
    std::string text;
    double value = 0;
    bool modelTolerance = false;
    int references = 0;
    bool sameHoles = false;
    bool steps = false;
    int holeSigns = 0;
    int commonShelf = 0;
    double span = -1;
    Point2 lineMid{0, 0}, lineDir{0, 0};
    struct Layout {
        bool valid = false;
        Point2 d{1, 0}, m{0, 1};
        double hmax = 0, hmin = 0, lo = 0, hi = 0;
    } layout;
    std::optional<std::array<int, 2>> sector;
};
CONSTRUE_DRAWING_ANNOTATE_API Result<DimensionPreview> previewDimension(const doc::Document& d, const doc::Element& drawing,
                                                               const doc::Sheet& sheet, const doc::SheetDimension& a,
                                                               const std::optional<Point2>& cursor, const ModelProvider& models);
CONSTRUE_DRAWING_ANNOTATE_API std::vector<Error> dimensionRefErrors(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet,
                                                           const doc::SheetDimension& a, const ModelProvider& models);

struct ViewMeasureItem {
    std::string kind;
    double value = 0;
};
CONSTRUE_DRAWING_ANNOTATE_API Result<std::vector<ViewMeasureItem>> measureViewLines(const doc::Document& d, const doc::Element& drawing,
                                                                           const doc::Sheet& sheet, const std::string& viewId,
                                                                           const std::vector<doc::DimensionRef>& refs,
                                                                           const ModelProvider& models);

struct AngleSector {
    std::array<int, 2> sector{1, 1}, drawn{1, 1};
    double angle = 0, a0 = 0, phi = 0;
};
CONSTRUE_DRAWING_ANNOTATE_API AngleSector angleSector(const Point2& t1, const Point2& t2, double angle,
                                             const std::optional<std::array<int, 2>>& fixed);
CONSTRUE_DRAWING_ANNOTATE_API AngleSector supplementarySector(const Point2& t1, const Point2& t2, double angle,
                                                     const std::optional<std::array<int, 2>>& fixed);
CONSTRUE_DRAWING_ANNOTATE_API Result<doc::SheetDimension> supplementaryDimension(const doc::Document& d, const doc::Element& drawing,
                                                                        const doc::Sheet& sheet, const doc::SheetDimension& a,
                                                                        const ModelProvider& models);

struct ConstructionPreview {
    doc::SheetConstruction construction;
    std::vector<Primitive> primitives;
    std::vector<Point2> points;
    std::optional<Error> error;
};
CONSTRUE_DRAWING_ANNOTATE_API Result<ConstructionPreview> previewConstruction(const doc::Document& d, const doc::Element& drawing,
                                                                     const doc::Sheet& sheet, const doc::SheetConstruction& c,
                                                                     const ModelProvider& models, const SheetGraphics* built = nullptr);
CONSTRUE_DRAWING_ANNOTATE_API const std::string& defaultConstructionLine(const std::string& kind);

struct UnplacedDimension {
    std::string feature, featureName, constraint, value;
};
CONSTRUE_DRAWING_ANNOTATE_API std::vector<doc::SheetDimension> modelDimensions(const doc::Document& d, const doc::Element& drawing,
                                                                      const doc::Sheet& sheet, const ModelProvider& models,
                                                                      const std::set<std::string>* onlyViews = nullptr,
                                                                      std::vector<UnplacedDimension>* unplaced = nullptr,
                                                                      const SheetGraphics* composed = nullptr,
                                                                      std::vector<doc::SheetConstruction>* constructions = nullptr);

CONSTRUE_DRAWING_ANNOTATE_API std::string formatDimensionAngle(double deg);

CONSTRUE_DRAWING_ANNOTATE_API std::optional<double> angleSideLength(const sketch::SketchData& sd, const std::string& constraint);
CONSTRUE_DRAWING_ANNOTATE_API Result<pmi::Deviations> sketchAngleDeviations(const Json& fit, const sketch::SketchData& sd,
                                                                   const std::string& constraint);

}
using namespace contract;
}
