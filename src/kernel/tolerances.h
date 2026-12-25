// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "kernel/kernel_export.h"

#include <cstddef>

namespace construe::kernel {

inline constexpr double KERNEL_PROFILE_GAP_TOL = 1e-5;
inline constexpr double KERNEL_MIN_SEGMENT = 1e-4;
inline constexpr double KERNEL_MIN_DIMENSION = 1e-4;
inline constexpr int KERNEL_NEAREST_GRID = 16;
inline constexpr int KERNEL_NEAREST_ITER = 40;
inline constexpr int KERNEL_ELLIPSE_CHECK_CHORDS = 256;
inline constexpr double KERNEL_SPLINE_CHECK_TOL = 1e-3;
inline constexpr double KERNEL_DISTANCE_TOL = 1e-7;
inline constexpr double KERNEL_OVERLAP_VOLUME_TOL = 1e-6;
inline constexpr double KERNEL_MIN_ANGLE = 1e-6;
inline constexpr double KERNEL_FULL_TURN_TOL = 1e-9;
inline constexpr double KERNEL_AXIS_ANGLE_TOL = 1e-9;
inline constexpr double KERNEL_TANGENT_EDGE_ANGLE = 1e-6;
inline constexpr double KERNEL_MAX_COORD = 1e5;
inline constexpr double KERNEL_SWEEP_MAX_TWIST = 100 * 2 * 3.14159265358979323846;
inline constexpr double KERNEL_THROUGH_ALL_MARGIN_ABS = 1.0;
inline constexpr double KERNEL_THROUGH_ALL_MARGIN_REL = 0.01;
inline constexpr double KERNEL_MAX_ENTITY_TOL = 1e-3;
inline constexpr double KERNEL_ENTITY_TOL_WARN = 1e-4;
CONSTRUE_KERNEL_API bool toleranceGrew(double result, double operands);
inline constexpr double KERNEL_BOOLEAN_FUZZY = 1e-5;
inline constexpr int KERNEL_OPERATION_TIME_MAX = 600;
inline constexpr double KERNEL_BOOLEAN_FUZZY_MAX = 5e-5;
inline constexpr double KERNEL_SECTION_FIT_TOL = 1e-5;
inline constexpr int KERNEL_SECTION_FIT_SAMPLES = 32;
inline constexpr double KERNEL_MASSPROP_REL = 1e-9;
inline constexpr double KERNEL_HELIX_MAX_TURNS = 500;
inline constexpr double KERNEL_HELIX_VOLUME_REL = 1e-3;
inline constexpr double KERNEL_BBOX_TOL = 1e-6;
inline constexpr double KERNEL_EXTREME_TOL = 1e-8;
inline constexpr int KERNEL_EXTREME_SAMPLES = 32;
inline constexpr double KERNEL_DIR_SIGN_TOL = 1e-9;
inline constexpr double KERNEL_POINT_ORDER_TOL = 1e-6;
inline constexpr double KERNEL_CHORD_FACTOR = 2;
inline constexpr double KERNEL_MIN_CHORD = 1e-4;
inline constexpr double KERNEL_MAX_CHORD = 1e3;
inline constexpr double KERNEL_MIN_ANGLE_TOL = 0.01;
inline constexpr double KERNEL_HLR_MIN_LENGTH = 1e-6;
inline constexpr double KERNEL_HLR_PARALLEL_TOL = 1e-9;
inline constexpr double KERNEL_HLR_POLY_ANGLE = 0.1;
inline constexpr double KERNEL_SHELL_RIM_TOL = 1e-6;
inline constexpr double KERNEL_SHELL_MATCH_TOL = 1e-6;
inline constexpr double KERNEL_SHELL_CONCAVE_TOL = 1e-6;
inline constexpr size_t KERNEL_MESH_UNIFY_MAX = 20000;

}
