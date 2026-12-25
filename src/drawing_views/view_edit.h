// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "base_error/error.h"
#include "base_geom/math.h"
#include "doc/types.h"
#include "drawing_views/build.h"
#include "drawing_views/drawing_views_export.h"
#include "drawing_views/graphics.h"
#include "drawing_views/standards.h"
#include "font/font.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace construe::drawing {
namespace contract {

CONSTRUE_DRAWING_VIEWS_API std::vector<std::string> contextViews(const doc::Sheet& sheet, const std::vector<std::string>& selectedViews,
                                                           const std::string& object);
CONSTRUE_DRAWING_VIEWS_API std::vector<std::string> viewDragGroup(const doc::Sheet& sheet, const std::vector<std::string>& dragged);
CONSTRUE_DRAWING_VIEWS_API std::vector<std::pair<std::string, Point2>> viewDragMoves(const doc::Sheet& sheet,
                                                                               const std::vector<std::string>& dragged,
                                                                               const Point2& delta);
CONSTRUE_DRAWING_VIEWS_API std::optional<Point2> effectiveViewPosition(const doc::Sheet& sheet, const std::string& viewId);
struct ViewPose {
    Point2 pos{0, 0};
    double scale = 1;
    std::optional<Point2> center;
};
CONSTRUE_DRAWING_VIEWS_API std::optional<ViewPose> viewPose(const doc::Sheet& sheet, const std::string& viewId);
struct ViewTriad {
    const doc::DrawingView* base = nullptr;
    Vec3 n = Vec3::UnitZ(), u = Vec3::UnitY(), r = Vec3::UnitX();
    std::optional<Point3> cutOrigin;
    bool sectionOnly = false;
};
CONSTRUE_DRAWING_VIEWS_API Result<ViewTriad> viewTriad(const doc::Sheet& sheet, const std::string& viewId);
CONSTRUE_DRAWING_VIEWS_API const doc::Element* viewModelElement(const doc::Document& d, const doc::DrawingView& base,
                                                          const ModelProvider* models);
CONSTRUE_DRAWING_VIEWS_API std::optional<double> localSectionOffset(const doc::Sheet& sheet, const std::string& viewId,
                                                              const std::string& otherId, const Point2& sheetPoint,
                                                              const ModelProvider& models);
CONSTRUE_DRAWING_VIEWS_API bool sectionMissesModelBox(const doc::Sheet& sheet, const std::string& viewId, const ModelProvider& models);
struct Rect2 {
    Point2 min{0, 0}, max{0, 0};
};
struct SheetField {
    Rect2 frame;
    std::vector<Rect2> blocked;
};
inline constexpr double THREE_VIEWS_MARGIN_MM = 10;
CONSTRUE_DRAWING_VIEWS_API SheetField sheetField(const doc::Element& drawing, const doc::Sheet& sheet, double margin = THREE_VIEWS_MARGIN_MM);

CONSTRUE_DRAWING_VIEWS_API bool libraryCopyNoSection(const doc::LibraryPart& lp, const std::string& element);
struct ThreeViewsLayout {
    Point2 top{0, 0}, side{0, 0};
    std::string topDirection, sideDirection;
};
inline constexpr double THREE_VIEWS_GAP_MM = 20;
CONSTRUE_DRAWING_VIEWS_API ThreeViewsLayout threeViewsLayout(const BBox3& box, double k, ProjectionMethod method, const Point2& pos);
struct ThreeViewsFit {
    std::string scale;
    Point2 pos{0, 0};
    bool fits = false;
};
CONSTRUE_DRAWING_VIEWS_API ThreeViewsFit fitThreeViews(const BBox3& box, const std::string& scale, bool autoScale, ProjectionMethod method,
                                                 const Point2& want, const SheetField& field);

inline constexpr double SECTION_BIND_OVERSHOOT_MM = 5;
inline constexpr double ANGLE_SNAP_STEP_DEG = 15;
CONSTRUE_DRAWING_VIEWS_API Point2 snapDirection(const Point2& from, const Point2& to, double stepDeg = ANGLE_SNAP_STEP_DEG);

CONSTRUE_DRAWING_VIEWS_API const std::vector<std::string>& letterSequence(font::DrawingStandard standard);
CONSTRUE_DRAWING_VIEWS_API std::vector<std::string> usedLetters(const doc::Document& d, const doc::Element& drawing,
                                                          const ModelProvider* models = nullptr);
CONSTRUE_DRAWING_VIEWS_API std::string detailScale(double parentScale);

}
using namespace contract;
}
