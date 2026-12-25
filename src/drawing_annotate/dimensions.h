// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "drawing_views/view_edit.h"
#include "drawing_annotate/dimensioning.h"
#include "drawing_annotate/sheet.h"
#include "doc/types.h"
#include "doc/sheet_objects.h"

#include <array>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace construe::drawing {

inline constexpr double DIM_TEXT_HEIGHT = 3.5;
inline constexpr double DIM_TEXT_GAP = 1.0;
inline constexpr double DIM_ARC_SIGN_GAP = 0.5, DIM_ARC_SIGN_RISE = 1.0;
inline constexpr double DIM_ORDINATE_ORIGIN_R = 1.0;
inline constexpr double DIM_ORDINATE_JOG_MM = 3.0;
inline constexpr double DIM_CURVE_KINK_TOL = 1e-3;
inline constexpr double DIM_CURVATURE_MIN = 1e-9;
inline constexpr double DIM_CURVE_TANGENT_HALF = 1e-3;
inline constexpr double DIM_ARROW_ANGLE_DEG = 20;
inline constexpr double DIM_ARROW_GAP = 1.0;
inline constexpr double DIM_EXT_OVERSHOOT = 2.0;
inline constexpr double DIM_TEXT_PAD = 0.5;
inline constexpr double DIM_GROUP_STEP = 8;
inline constexpr double DIM_EXACT_PAD = 0.5;
inline constexpr double DIM_SIGN_SIZE = 0.7, DIM_SIGN_GAP = 0.5;
inline constexpr double DIM_SMALL_CHAMFER_MM = 1.0;
inline constexpr double DIM_SHELF_LEADER_MM = 5;
inline constexpr double DIM_JOG_LEAD_MM = 15;
inline constexpr double DIM_HOLE_SIGN_MM = 3;
inline constexpr double DIM_JOG_MM = 4;
inline constexpr double DIM_JOG_TAIL_MM = 8;
inline constexpr double DIM_TICK_MM = 3;
inline constexpr double DIM_DOT_MM = 1;
inline constexpr int DIM_DOT_SIDES = 12;
inline constexpr double DIM_SHELF_PAD = 1.0;
inline constexpr double DIM_BREAK_OVERRUN = 4.0;
inline constexpr double DIM_ISO_ARROW_ANGLE_DEG = 30;
inline constexpr double DIM_ISO_EXT_GAP = 1.0;
inline constexpr double VIEW_DRAWN_TOL_MM = 0.05;
inline constexpr double VIEW_DRAWN_STEP_MM = 0.5;

inline constexpr double CONSTRUCTION_AXIS_OVERSHOOT_MM = 3;
inline constexpr double CONSTRUCTION_COLLINEAR_TOL = 1e-12;
inline constexpr size_t CONSTRUCTION_MAX_POINTS = 64;

inline constexpr double MODEL_DIM_MATCH_TOL = 1e-5;
inline constexpr size_t MODEL_DIM_WITNESSES = 2;
inline constexpr double MODEL_DIM_STEP_MM = 7;
inline constexpr double MODEL_DIM_ANGLE_RADIUS_MM = 15;
inline constexpr double MODEL_DIM_CIRCLE_ANGLE = 0.7853981633974483;
inline constexpr int MODEL_DIM_SPREAD_TRIES = 16;
inline constexpr double MODEL_DIM_SPREAD_ANGLE = 0.5235987755982988;
inline constexpr double MODEL_DIM_OVERLAP_TOL = 0.1;

std::string formatDimensionLength(double mm);

class ScopedInchDimensions {
public:
    explicit ScopedInchDimensions(bool on);
    ~ScopedInchDimensions();
    ScopedInchDimensions(const ScopedInchDimensions&) = delete;
    ScopedInchDimensions& operator=(const ScopedInchDimensions&) = delete;

private:
    bool prev_;
};
bool inchDimensions();
bool drawingInchDimensions(const doc::Document& d, const doc::Element& drawing);
inline constexpr int DIM_INCH_DECIMALS = 3, DIM_INCH_MIN_DECIMALS = 2, DIM_INCH_DEV_DECIMALS = 4;
inline constexpr double MM_PER_INCH = 25.4;
std::string formatInch(double inches, int maxDecimals, int minDecimals);

}
