// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "drawing_views/drawing_views_export.h"
#include "drawing_views/view_edit.h"
#include "drawing_views/standards.h"
#include "drawing_views/sheet_views.h"
#include "font/font.h"

#include <array>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace construe::drawing {

CONSTRUE_DRAWING_VIEWS_API char drawingDecimalSeparator(const doc::Element& drawing);
CONSTRUE_DRAWING_VIEWS_API std::string scaleText(const std::string& scale);

std::string preferredDrawingFont(font::DrawingStandard s);

CONSTRUE_DRAWING_VIEWS_API std::string scopedDrawingFont();

bool rectContains(const Rect2& r, const Rect2& o);
bool rectsOverlap(const Rect2& r, const Rect2& o);

struct FrameMargins {
    double left = 20, right = 5, bottom = 5, top = 5;
};
CONSTRUE_DRAWING_VIEWS_API FrameMargins frameMargins(const doc::Element& drawing, const doc::Sheet& sheet, double W, double H);

inline constexpr double ISO_FIELD_LEFT = 20, ISO_FIELD = 10;
inline constexpr double ISO_CENTRING_OVERSHOOT_MM = 5;
inline constexpr double ISO_BLOCK_W = 180, ISO_BLOCK_H = 36;
inline constexpr double ISO_LABEL_H = 1.8;
inline constexpr double PROJECTION_SYMBOL_H = 3;

inline constexpr double ANSI_BLOCK_W = 180, ANSI_BLOCK_H = 52;
inline constexpr double ANSI_METRIC_MARGIN_MM = 10;

inline constexpr double GB_BINDING_MM = 25;
inline constexpr double GB_NO_BINDING_LARGE_MM = 20, GB_NO_BINDING_SMALL_MM = 10;
inline constexpr double GB_BLOCK_W = 180, GB_BLOCK_H = 56;

}
