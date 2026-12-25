// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "regen/public_constants.h"

#include <cstddef>

namespace construe::regen {

inline constexpr double REGEN_WALL_TOL = 1e-4;
inline constexpr double REGEN_TOOL_GAP = 1e-4;  inline constexpr int VARIANT_ROW_PASSES = 4;
inline constexpr double PATTERN_POINT_TOL = 1e-6;
inline constexpr double PATTERN_MISS_VOLUME_TOL = 1e-9;
inline constexpr double GEAR_TEETH_INT_TOL = PATTERN_INT_TOL;
inline constexpr double SHEET_STEP_INT_TOL = PATTERN_INT_TOL;
inline constexpr double GEAR_WIDTH_TOL = 1e-6;
inline constexpr double THREAD_LENGTH_TOL = 1e-6;
inline constexpr double THREAD_SYSTEM_D_TOL = 0.005;
inline constexpr double HOLE_PITCH_MATCH_TOL = 1e-9;
inline constexpr double SHEET_TAB_NORMAL_TOL = 1e-6;
inline constexpr double CORNER_TANGENT_SIN_TOL = 1e-6;
inline constexpr double SWEEP_PIERCE_ANGLE_TOL = 1e-9;
inline constexpr double SWEEP_JOIN_TOL = 1e-6;
inline constexpr double HOLE_PROBE_RADIUS = 0.01;
inline constexpr double SWEEP_ANGLE_TOL = 1e-6;
inline constexpr double SWEEP_MIN_PROFILE_SIN = 0.0174524;
inline constexpr size_t CACHE_MAX_ENTRIES = 256;
inline constexpr size_t SUB_CACHE_MAX_ENTRIES = 4096;
inline constexpr int REF_CURVE_GAUSS = 64;
inline constexpr int REF_CURVE_SAMPLES = 256;
inline constexpr double REF_ON_CURVE_TOL = 1e-4;
inline constexpr double ADD_NO_EFFECT_REL_TOL = 1e-9;
inline constexpr double GEAR_TIP_SHIFT = 0.25;
inline constexpr double GEAR_FILL_DEPTH = 0.1;
inline constexpr double GEAR_ADD_OVERLAP = 0.1;
inline constexpr double DRIVE_TEETH_INT_TOL = PATTERN_INT_TOL;
inline constexpr double DRIVE_DIAMETER_TOL = 1e-3;
inline constexpr double DRIVE_WIDTH_TOL = 1e-6;
inline constexpr double DRIVE_CROWN_LIFT = 1e-3;
inline constexpr double DRIVE_ANGLE_TOL = 1e-9;
inline constexpr double DRIVE_ADD_OVERLAP = 0.1;
inline constexpr double DRIVE_FILL_DEPTH = 0.1;
inline constexpr double DRIVE_JUMP_LOWER = 0.1;
inline constexpr double DRIVE_JUMP_BEVEL = 0.1;
inline constexpr double DRIVE_GROOVE_MARGIN = 0.05;
inline constexpr double DRIVE_POLYV_ANGLE = 0.6981317007977318;
inline constexpr double DRIVE_TIMING_PAST = 1;
inline constexpr double DRIVE_CHAIN_BAND = 1.4;
inline constexpr double DRIVE_AXIS_PARALLEL_TOL = 1e-6;
inline constexpr double DRIVE_PLANE_OFFSET = 0.002;
inline constexpr double DRIVE_PLANE_TOL = 1e-6;
inline constexpr double DRIVE_PITCH_TOL = 1e-6;
inline constexpr double DRIVE_LENGTH_FIT_TOL = 1e-3;
inline constexpr double DRIVE_VBELT_ANGLE = 0.6981317007977318;
inline constexpr const char* DRIVE_CHAIN_MATERIAL = "steel45";

inline constexpr int REGEN_ALGO_VERSION = 57;

}
