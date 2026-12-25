// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "base_error/error.h"
#include "base_geom/math.h"
#include "drawing_views/drawing_views_export.h"
#include "font/font.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace construe::drawing {
namespace contract {

enum class PrimitiveKind { Line, Polyline, Arc, Circle, Text, Image };
enum class LineType { Solid, Dashed, DashDot, DashDotDot, Wavy, DashDotThick };
enum class Weight { Thick, Thin, Medium, Double };

struct RasterImage {
    int width = 0, height = 0;
    std::vector<uint8_t> rgba;
};

struct Primitive {
    PrimitiveKind kind = PrimitiveKind::Line;
    std::vector<Point2> points;
    bool closed = false;
    bool filled = false;
    std::shared_ptr<const RasterImage> image;
    bool penOnly = false;
    Point2 center{0, 0};
    double radius = 0;
    double start = 0, end = 0;
    Point2 position{0, 0};
    double height = 0, angle = 0;
    std::string text, font;
    std::string align = "left bottom";
    std::vector<font::StyleSpan> styles;
    bool kerning = false;
    bool styleFiles = false;
    double slant = 0;
    bool ligatures = false;
    int stackFrom = -1, stackTo = -1;
    std::string stackUpper, stackLower;
    LineType lineType = LineType::Solid;
    Weight weight = Weight::Thin;
    std::string role;
    bool local = false;
    std::string color;
};

struct ViewError {
    std::string view;
    Error error;
};

struct SheetBreak {
    int axis = 0;
    double from = 0, to = 0, shift = 0;
    bool zigzag = false;
};
CONSTRUE_DRAWING_VIEWS_API Point2 applyBreaks(const std::vector<SheetBreak>& breaks, Point2 p);
CONSTRUE_DRAWING_VIEWS_API Point2 unapplyBreaks(const std::vector<SheetBreak>& breaks, Point2 p);

struct ViewPlacement {
    std::string view;
    Point2 offset{0, 0};
    double scale = 1;
    std::vector<SheetBreak> breaks;
    Point2 toSheet(const Point2& q) const {
        return breaks.empty() ? Point2(offset + scale * q) : applyBreaks(breaks, offset + scale * q);
    }
    Point2 toView(const Point2& p) const { return Point2(((breaks.empty() ? p : unapplyBreaks(breaks, p)) - offset) / scale); }
};

struct MarkPlacement {
    std::string mark;
    Point2 anchor{0, 0};
    std::vector<std::string> roles;
    std::optional<Point2> leaderEnd;
};

struct SheetGraphics {
    double width = 0, height = 0;
    std::vector<Primitive> primitives;
    std::vector<ViewError> errors;
    std::vector<ViewPlacement> placements;
    std::vector<ViewError> warnings;
    std::vector<std::string> pending;
    std::vector<MarkPlacement> marks;
    int referenceDimensions = 0;
};

inline constexpr const char* VIEW_PENDING = "DRAWING_VIEW_PENDING";

inline constexpr double LINE_THICK_MM = 0.7;
inline constexpr double LINE_THIN_MM = 0.35;
inline constexpr double LINE_MEDIUM_MM = 0.5;
inline constexpr double LINE_DOUBLE_MM = 2 * LINE_THICK_MM;
inline constexpr double lineWidthMm(Weight w) {
    return w == Weight::Thick ? LINE_THICK_MM : w == Weight::Medium ? LINE_MEDIUM_MM : w == Weight::Double ? LINE_DOUBLE_MM : LINE_THIN_MM;
}

}
using namespace contract;
}
