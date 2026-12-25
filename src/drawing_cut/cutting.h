// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "base_error/error.h"
#include "base_geom/math.h"
#include "base_geom/spline.h"
#include "doc/types.h"
#include "drawing_cut/drawing_cut_export.h"
#include "kernel/kernel_fwd.h"
#include "regen/part_model.h"

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace construe::drawing {
namespace contract {

struct CutAngles {
    double plan = 0, bevel = 0;
};

struct CutPiece {
    std::string member;
    std::string profile;
    std::string designation;
    std::string material;
    double length = 0;
    std::array<Vec3, 2> sectionEnds{Vec3::UnitZ(), Vec3::UnitZ()};
    std::array<CutAngles, 2> angles;
    bool mirrored = false;
    std::vector<std::string> symmetry;
    std::optional<double> mass;
    std::string extra;
    bool plate = false;
    double thickness = 0;
    std::array<double, 2> size{0, 0};
    double area = 0;
};

struct CutRow {
    int position = 0;
    std::vector<std::string> members;
    CutPiece piece;
    int quantity = 0;
    std::optional<double> massOne, massAll;
};
struct CutTotal {
    std::string profile, designation, material;
    double length = 0;
    double area = 0;
    std::optional<double> mass;
};
struct CutList {
    std::vector<CutRow> rows;
    std::vector<CutTotal> totals;
};
CONSTRUE_DRAWING_CUT_API CutList cutList(const std::vector<CutPiece>& pieces);
CONSTRUE_DRAWING_CUT_API std::vector<CutPiece> framePieces(const doc::Document& d, const doc::Element& assembly,
                                                       const regen::PartState& state, const kernel::Kernel& k);
CONSTRUE_DRAWING_CUT_API CutList assemblyCutList(const doc::Document& d, const std::string& assembly, const regen::PartState* state,
                                             const kernel::Kernel& k);

struct NestBar {
    std::vector<std::pair<std::string, double>> blanks;
    double used = 0;
    double waste = 0;
};
struct NestPlan {
    std::string profile, designation, material;
    double stock = 0, kerf = 0;
    std::vector<NestBar> bars;
    std::vector<std::string> tooLong;
    double waste = 0;
    int lowerBound = 0;
};
inline constexpr double CUT_DEFAULT_STOCK = 6000;
inline constexpr double CUT_DEFAULT_KERF = 2;
CONSTRUE_DRAWING_CUT_API std::vector<NestPlan> nestBars(const CutList& list, double stock, double kerf);

inline constexpr double CUT_SHEET_W = 2500, CUT_SHEET_H = 1250;
inline constexpr double CUT_SHEET_MARGIN_MM = 20;
inline constexpr double CUT_LABEL_MM = 5, CUT_LABEL_GAP_MM = 5;
inline constexpr double CUT_THICKNESS_TOL = 1e-6;
inline constexpr const char* CUT_COLOR_CONTOUR = "#000000";
inline constexpr const char* CUT_COLOR_ENGRAVE = "#FF0000";
inline constexpr const char* CUT_COLOR_LABEL = "#0000FF";

CONSTRUE_DRAWING_CUT_API bool isCutPlan(const doc::Element& drawing);
CONSTRUE_DRAWING_CUT_API void setCutLabelFormat(std::string withMaterial, std::string withoutMaterial, std::string decimalSeparator);
CONSTRUE_DRAWING_CUT_API std::string cutLabel(const std::string& material, double thickness);

struct CutCurve {
    enum class Kind { Line, Polyline, Arc, Circle };
    Kind kind = Kind::Line;
    std::vector<Point2> points;
    bool closed = false;
    Point2 center{0, 0};
    double radius = 0;
    double start = 0, end = 0;
};
struct CutPart {
    double thickness = 0;
    std::vector<CutCurve> contour;
    std::vector<CutCurve> engraving;
    Point2 min{0, 0}, max{0, 0};
    std::optional<Error> warning;
};
CONSTRUE_DRAWING_CUT_API Result<CutPart> cutPart(const kernel::Kernel& k, const regen::StatePtr& st, const doc::Element* el,
                                             const std::string& element, const std::string& file);
CONSTRUE_DRAWING_CUT_API CutCurve cutLine(const Point2& a, const Point2& b);
CONSTRUE_DRAWING_CUT_API CutCurve cutArc(const Point2& center, double r, const Point2& a, const Point2& b);
CONSTRUE_DRAWING_CUT_API CutCurve cutCircle(const Point2& center, double r);
CONSTRUE_DRAWING_CUT_API CutCurve cutPolyline(std::vector<Point2> points, bool closed);
inline constexpr double CUT_JOIN_TOL = 1e-4;
inline constexpr double CUT_SPLINE_TOL = 1e-3;
CONSTRUE_DRAWING_CUT_API std::vector<Point2> cutSplinePoints(const spline::Curve& c);
CONSTRUE_DRAWING_CUT_API void cutAddCurve(std::vector<CutCurve>& curves, CutCurve c);
CONSTRUE_DRAWING_CUT_API void cutExtendCurveBox(const CutCurve& c, Point2& lo, Point2& hi);

inline constexpr double CUT_NEST_GAP_MM = 10;
inline constexpr double CUT_NEST_MARGIN_MM = 10;

struct NestItem {
    double w = 0, h = 0;
    size_t part = 0, copy = 0;
};
struct NestPlace {
    size_t item = 0, sheet = 0;
    Point2 at{0, 0};
};
struct NestLayout {
    size_t sheets = 0;
    std::vector<NestPlace> places;
};
CONSTRUE_DRAWING_CUT_API bool nestFits(const NestItem& it, double W, double H, double margin);
CONSTRUE_DRAWING_CUT_API NestLayout nestShelves(const std::vector<NestItem>& items, double W, double H, double gap, double margin);

inline constexpr int CUT_NEST_TURNS = 4;
inline constexpr int CUT_NEST_CELLS = 1024;
inline constexpr double CUT_NEST_ARC_TOL = 0.01;
struct NestShape {
    std::vector<std::array<Point2, 2>> loops, lines;
    Point2 min{0, 0}, max{0, 0};
    Point2 lo{0, 0}, hi{0, 0};
};
CONSTRUE_DRAWING_CUT_API NestShape nestShape(const CutPart& part, double labelWidth);
struct NestTurnPlace {
    size_t item = 0, sheet = 0;
    Point2 center{0, 0};
    int turns = 0;
};
struct NestTurnLayout {
    size_t sheets = 0;
    std::vector<NestTurnPlace> places;
    bool shelves = false;
};
CONSTRUE_DRAWING_CUT_API bool nestFitsTurned(const NestItem& it, double W, double H, double margin);
CONSTRUE_DRAWING_CUT_API NestTurnLayout nestContours(const std::vector<NestShape>& shapes, const std::vector<NestItem>& items, double W,
                                                     double H, double gap, double margin);

}
using namespace contract;
}
