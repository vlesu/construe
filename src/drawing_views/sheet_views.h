// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "drawing_views/drawing_views_export.h"
#include "base_error/error.h"
#include "drawing_views/view_edit.h"
#include "drawing_views/standards.h"
#include "drawing_views/compose_memo.h"
#include "drawing_views/build.h"
#include "drawing_views/graphics.h"
#include "base_geom/math.h"
#include "doc/types.h"
#include "kernel/kernel_fwd.h"
#include "kernel/operation_params.h"
#include "kernel/projection.h"
#include "regen/part_model.h"
#include "regen/elastic_part.h"
#include "elastic/elastic.h"
#include "base_error/cancel.h"
#include "font/font.h"

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace construe::appearance {
struct Looks;
}

namespace construe::drawing {

struct SheetSize {
    double width = 0, height = 0;
};
CONSTRUE_DRAWING_VIEWS_API std::optional<SheetSize> sheetSize(const std::string& format, const std::string& orientation);
CONSTRUE_DRAWING_VIEWS_API std::optional<SheetSize> sheetSize(const doc::Element& drawing, const doc::Sheet& sheet);

CONSTRUE_DRAWING_VIEWS_API Result<regen::StatePtr> viewModel(const ModelProvider& models, const doc::DrawingView& base);
CONSTRUE_DRAWING_VIEWS_API Result<std::vector<kernel::PlacedShape>> viewModelBodies(const ModelProvider& models, const doc::DrawingView& base,
                                                         const std::optional<std::vector<std::string>>& sections);
enum class ViewObject { Balloon, Annotation, Weld, ModelDimension };
CONSTRUE_DRAWING_VIEWS_API bool viewShows(const doc::DrawingView& base, ViewObject what);
CONSTRUE_DRAWING_VIEWS_API Result<regen::StatePtr> viewModelState(const doc::Sheet& sheet, const std::string& viewId, const ModelProvider& models);
CONSTRUE_DRAWING_VIEWS_API const doc::Document* viewModelDocument(const doc::Document& d, const doc::DrawingView& base, const ModelProvider* models);
Result<std::vector<kernel::PlacedShape>> wholeModelBodies(const ModelProvider& models, const doc::DrawingView& base);

using ViewItemNumber = std::function<std::optional<std::string>(const std::string& element)>;
CONSTRUE_DRAWING_VIEWS_API void appendViews(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet, const ModelProvider& models,
                 SheetGraphics& out, const ViewItemNumber& itemNumber = {});

CONSTRUE_DRAWING_VIEWS_API std::optional<std::vector<Primitive>> viewDrawnLines(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet,
                                                     const std::string& viewId, const ModelProvider& models);

std::optional<Point2> detailViewCenter(const doc::Sheet& sheet, const std::string& viewId, const ModelProvider& models);

struct ViewMapping {
    const doc::DrawingView* base = nullptr;
    Vec3 n = Vec3::UnitZ(), u = Vec3::UnitY(), r = Vec3::UnitX();
    Point2 offset{0, 0};
    double scale = 1;
    std::optional<Point3> cutOrigin;
    std::vector<SheetBreak> breaks;
    Point2 toView(const Point3& p) const { return Point2(p.dot(r), p.dot(u)); }
    Point2 toSheet(const Point2& q) const { return breaks.empty() ? Point2(offset + scale * q) : applyBreaks(breaks, offset + scale * q); }
};
CONSTRUE_DRAWING_VIEWS_API Result<ViewMapping> viewMapping(const doc::Sheet& sheet, const std::string& viewId, const ModelProvider& models);
std::vector<doc::ViewBreak> viewBreaks(const doc::Sheet& sheet, const std::string& viewId);
std::vector<SheetBreak> sheetBreaks(const doc::Sheet& sheet, const std::string& viewId, const Point2& offset, double scale,
                                    std::vector<ViewError>* warnings = nullptr);
CONSTRUE_DRAWING_VIEWS_API std::vector<std::pair<Point2, double>> detailCircles(const doc::Sheet& sheet, const std::string& viewId, const ModelProvider* models = nullptr);
inline constexpr double DETAIL_CIRCLE_EPS_MM = 1e-6;
CONSTRUE_DRAWING_VIEWS_API bool insideDetailCircles(const doc::Sheet& sheet, const std::string& viewId, const Point2& q, const ModelProvider* models = nullptr);
CONSTRUE_DRAWING_VIEWS_API void appendGearTables(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet, const ModelProvider& models,
                      SheetGraphics& out);
struct SpringDiagramPoint {
    std::string label;
    double value = 0;
    double deformation = 0;
    double force = 0;
};
struct SpringDiagram {
    elastic::Kind kind = elastic::Kind::Compression;
    bool angular = false;
    double free = 0;
    double F0 = 0;
    std::vector<SpringDiagramPoint> points;
};
inline constexpr double SPRING_DISC_FRACTIONS[] = {0.25, 0.5, 0.75, 1.0};
inline constexpr double SPRING_DIAGRAM_W = 70, SPRING_DIAGRAM_H = 45, SPRING_DIAGRAM_PAD = 10;
inline constexpr double SPRING_DIAGRAM_TEXT = 3.5;
inline constexpr int SPRING_DIAGRAM_DECIMALS = 2;
CONSTRUE_DRAWING_VIEWS_API std::optional<SpringDiagram> springDiagram(const regen::ElasticEntry& e);
CONSTRUE_DRAWING_VIEWS_API void appendSpringDiagrams(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet,
                                                     const ModelProvider& models, SheetGraphics& out);
CONSTRUE_DRAWING_VIEWS_API std::vector<std::string> springRequirements(const doc::Element& drawing, const ModelProvider& models);

CONSTRUE_DRAWING_VIEWS_API double gearTablesWidth(const doc::Element& drawing, const doc::Sheet& sheet, const ModelProvider& models);

std::vector<std::string> datumLettersOfDrawing(const doc::Document& d, const doc::Element& drawing, const ModelProvider* models = nullptr);
CONSTRUE_DRAWING_VIEWS_API std::map<std::string, std::string> viewLetters(const doc::Document& d, const doc::Element& drawing);
CONSTRUE_DRAWING_VIEWS_API std::map<std::string, std::string> viewLetters(const doc::Document& d, const doc::Element& drawing, const ModelProvider* models);
CONSTRUE_DRAWING_VIEWS_API std::string designationLetter(int i);
CONSTRUE_DRAWING_VIEWS_API std::string designationLetter(int i, const std::vector<std::string>& series);

inline constexpr double DRAWING_CURVE_TOL = 0.01;

inline constexpr double DRAWING_MIN_LINE = 1e-6;
inline constexpr double SECTION_ROTATED_TOL = 1e-6;
inline constexpr double SECTION_STEP_TOL = 1e-6;
inline constexpr double SECTION_STEP_STROKE_MM = 5.0;
inline constexpr double BREAK_GAP_MM = 5.0;
inline constexpr double BREAK_OVERSHOOT_MM = 2.0;
inline constexpr double AUX_ARROW_GAP_MM = 3.0;
inline constexpr double AUX_MIN_DIR = 1e-6;
inline constexpr int LOCAL_SMOOTH_SEGMENTS = 16;
inline constexpr double SECTION_ON_LINE_TOL = 1e-4;
inline constexpr double SECTION_STROKE_MM = 10;
inline constexpr double SECTION_ARROW_OFFSET_MM = 2.5;
inline constexpr double SECTION_ARROW_LEN_MM = 10;
inline constexpr double ARROW_HEAD_LEN_MM = 4, ARROW_HEAD_HALF_MM = 0.75;
inline constexpr double VIEW_ARROW_HEAD_LEN_MM = 5, VIEW_ARROW_HEAD_HALF_MM = 0.75;
inline constexpr double DESIGNATION_TEXT_MM = 7;
inline constexpr double FLAT_SIGN_DIAMETER_MM = 5, FLAT_SIGN_ARROW_MM = 1.5, FLAT_SIGN_GAP_MM = 2;
inline constexpr double LABEL_GAP_MM = 5;
inline constexpr double HALF_MARGIN_MM = 50;
inline constexpr double FLAT_MARK_FACING = 0.99984769515639127;
inline constexpr double TAPER_INDISTINCT_MM = 0.8;
inline constexpr double TAPER_MAX_SLOPE = 0.1;
inline constexpr double CONTOUR_ON_TOL = 0.02;
inline constexpr double ROTATE_HOLES_ANGLE_TOL = 1e-6;
inline constexpr double DETAIL_LEADER_MM = 5;
inline constexpr double HATCH_DIVISOR = 15;
inline constexpr double HATCH_MIN_MM = 1, HATCH_MAX_MM = 10;
inline constexpr double CUT_FACE_MIN_COS = 0.01;
inline constexpr double CENTERLINE_OVERSHOOT_MM = 3;
inline constexpr double CENTERLINE_SOLID_DIAMETER_MM = 12;
inline constexpr double CENTERLINE_MIN_TURN = 0.75 * 3.14159265358979323846;
inline constexpr int CENTERLINE_TURN_SAMPLES = 72;
inline constexpr double CENTERLINE_TURN_TOL = 1e-4;
inline constexpr double AXIS_PARALLEL_TOL = 1e-9;
inline constexpr double DRAWING_MERGE_TOL = 1e-4;
inline constexpr double THREAD_MINOR_FACTOR = 1.0825318;
inline constexpr double THREAD_ARC_START = 100 * 3.14159265358979323846 / 180;
inline constexpr double THREAD_BASIC_PLANE_OVERRUN_MM = 2;
inline constexpr double THREAD_MATCH_TOL = 1e-3;
inline constexpr double THREAD_CHAMFER_BAND = 3;
inline constexpr double THREAD_THIN_MIN_GAP_MM = 0.8;

inline constexpr double GEAR_TABLE_W = 110, GEAR_TABLE_NAME_W = 65, GEAR_TABLE_SYMBOL_W = 10;
inline constexpr double GEAR_TABLE_ROW = 8, GEAR_TABLE_TEXT = 3.5, GEAR_TABLE_PAD = 1;
inline constexpr int GEAR_TABLE_DECIMALS = 3;
inline constexpr double GEAR_LETTER_TEXT = 5, GEAR_LETTER_GAP = 3;
inline constexpr double KINEMATIC_WHEEL_HALF = 2.5, KINEMATIC_SHAFT_MM = 10, KINEMATIC_MARK_MM = 3;
inline constexpr double KINEMATIC_TEXT_MM = 3.5, KINEMATIC_TEXT_GAP = 1.5, KINEMATIC_BEARING_GAP = 1.5, KINEMATIC_COUPLING_GAP = 2;
inline constexpr int DRIVE_ARC_STEPS = 48;

struct BaseTangent {
    int zw = 0;
    double w = 0;
};
BaseTangent gearBaseTangent(double module, int teeth, double shift, double alpha, double da);
struct PinSize {
    double d = 0;
    double m = 0;
};
inline constexpr double GEAR_PIN_DIAMETERS[] = {1.00, 1.25, 1.40, 1.50, 1.75, 2.00, 2.25, 2.50, 2.75, 3.00, 3.25, 3.50,
                                                4.00, 4.25, 4.50, 5.00, 5.25, 5.50, 6.00, 6.50, 7,    8,    9,    10,
                                                11,   12,   14,   15,   16,   18,   20,   22,   25,   28,   30};
inline constexpr double GEAR_PIN_FACTOR_INTERNAL = 1.5, GEAR_PIN_FACTOR_SPLINE = 1.75;
PinSize gearPinDimension(double module, int teeth, double shift, double alpha, bool internal, double D);
PinSize gearPinSize(double module, int teeth, double shift, double alpha, bool internal, double da, double df, double k);
std::string gearRimLetter(int i, bool latin);
inline constexpr size_t GEAR_FILL_CACHE = 64;
inline constexpr double SPRING_FULL_TURNS = 4;
inline constexpr double SPRING_END_TURNS = 2;
inline constexpr double SPRING_TUBE_MARGIN = 0.05;
inline constexpr size_t SPRING_CACHE = 64;

inline constexpr double RENDER_CHORD_MM = 0.2;
inline constexpr double RENDER_ANGLE_TOL = 0.35;
inline constexpr double RENDER_DPI = 200;
inline constexpr int RENDER_SUPERSAMPLE = 2;
inline constexpr int RENDER_MAX_PX = 2400;
inline constexpr double RENDER_AMBIENT = 0.35;
inline constexpr const char* RENDER_DEFAULT_COLOR = "#C3CCD6";
inline constexpr size_t RENDER_CACHE = 8;

inline constexpr double DASH_STROKE_MM = 4, DASH_GAP_MM = 1.5;
inline constexpr double DASHDOT_STROKE_MM = 15, DASHDOT_GAP_MM = 3;
inline constexpr double DASHDOTDOT_STROKE_MM = 20, DASHDOTDOT_GAP_MM = 4;
inline constexpr double DASHDOT_THICK_STROKE_MM = 6, DASHDOT_THICK_GAP_MM = 3;

}
