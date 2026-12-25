// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "drawing_views/drawing_views_export.h"
#include "drawing_views/sheet_views.h"

#include <string>

namespace construe::drawing {

inline constexpr double NO_FONT_CHAR_WIDTH = 0.7;

CONSTRUE_DRAWING_VIEWS_API Primitive makeLine(const Point2& a, const Point2& b, LineType lt, Weight w, const std::string& role);
CONSTRUE_DRAWING_VIEWS_API Primitive makeText(const Point2& at, const std::string& text, double height, const std::string& align, const std::string& role,
                   double angle = 0);

CONSTRUE_DRAWING_VIEWS_API double textWidthOrEstimate(const std::string& text, double height);
CONSTRUE_DRAWING_VIEWS_API double fittedHeight(const std::string& text, double height, double fit);
CONSTRUE_DRAWING_VIEWS_API void addFittedText(SheetGraphics& g, const Point2& pos, const std::string& text, double height, const std::string& align,
                   double angle, double fit, const std::string& role);

CONSTRUE_DRAWING_VIEWS_API std::string replaceAll(std::string s, const std::string& from, const std::string& to);

}
