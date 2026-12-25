// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "base_error/error.h"
#include "base_geom/math.h"
#include "drawing_views/drawing_views_export.h"
#include "drawing_views/graphics.h"
#include "font/font.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace construe::drawing {
namespace contract {

inline constexpr const char* DRAWING_DEFAULT_FONT = "OpenGostTypeB-Regular.ttf";

CONSTRUE_DRAWING_VIEWS_API std::vector<double> dashPattern(LineType t);
CONSTRUE_DRAWING_VIEWS_API std::vector<double> dashPattern(const Primitive& p);
CONSTRUE_DRAWING_VIEWS_API std::optional<Primitive> wavyPrimitive(const Primitive& p);

struct SheetGlyph {
    font::FontPtr font;
    int glyph = 0;
    uint32_t codepoint = 0;
    int line = 0;
    Point2 origin{0, 0};
    double advance = 0, em = 0;
};
struct TextOutline {
    std::vector<std::vector<font::Curve2>> contours;
    std::vector<Error> warnings;
    std::vector<SheetGlyph> glyphs;
    double angle = 0;
};
CONSTRUE_DRAWING_VIEWS_API Result<TextOutline> textOutline(const Primitive& text);
CONSTRUE_DRAWING_VIEWS_API bool hasOutline(const TextOutline& o);
CONSTRUE_DRAWING_VIEWS_API Result<double> textWidth(const std::string& text, double height, const std::string& fontName = {},
                                              const std::vector<font::StyleSpan>& styles = {},
                                              const font::LayoutOptions& options = {});

CONSTRUE_DRAWING_VIEWS_API std::vector<std::array<Point2, 4>> arcBeziers(const Point2& center, double radius, double a0, double a1);

struct OrientedCurve {
    bool arc = false;
    Point2 from{0, 0}, to{0, 0}, center{0, 0};
    bool ccw = true;
    std::vector<Point2> poles;
};
CONSTRUE_DRAWING_VIEWS_API std::vector<OrientedCurve> orientContour(const std::vector<font::Curve2>& contour);
CONSTRUE_DRAWING_VIEWS_API std::vector<std::array<Point2, 4>> arcBeziers(const OrientedCurve& arc);

}
using namespace contract;
}
