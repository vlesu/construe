// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "regen/regen_export.h"

namespace construe::regen {

CONSTRUE_REGEN_API int regenAlgoVersion();
inline constexpr double THREAD_TAPER_TOL = 0.002;
inline constexpr double HOLE_POINT_MERGE_TOL = 1e-6;
inline constexpr double HOLE_AXIS_TOL = 1e-4;
inline constexpr double HOLE_AXIS_ANGLE_TOL = 1e-6;
inline constexpr double REF_PARALLEL_TOL = 1e-9;
inline constexpr double REF_DEGENERATE_TOL = 1e-6;
inline constexpr double GEAR_DIAMETER_TOL = 1e-3;

inline constexpr int PATTERN_MAX_INSTANCES = 1000;
inline constexpr double PATTERN_INT_TOL = 1e-9;

}
