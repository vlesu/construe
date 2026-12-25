// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "drawing_views/paint.h"
#include "drawing_views/sheet_views.h"
#include "font/font.h"

#include <array>
#include <optional>
#include <vector>

namespace construe::drawing {

inline constexpr double DOT_MM = 0.5;
inline constexpr double TEXT_STACK_HEIGHT_FACTOR = 2.5 / 3.5;
inline constexpr double TEXT_STACK_DROP_FACTOR = 0.25;
inline constexpr double TEXT_STACK_GAP_FACTOR = 0.15;

inline constexpr double DASHDOT_MIN_MM = 5, DASHDOT_MAX_MM = 30;
inline constexpr double DASHDOT_THICK_MIN_MM = 3, DASHDOT_THICK_MAX_MM = 8;
double primitivePathLength(const Primitive& p);
inline constexpr double WAVY_LENGTH_MM = 6;
inline constexpr double WAVY_AMPLITUDE_MM = 0.6;
inline constexpr double WAVY_STEP_MM = 0.3;

font::LayoutOptions textOptions(const Primitive& text);

std::vector<std::array<Point2, 4>> arcBeziers(const font::Curve2& arc);
using contract::arcBeziers;

}
