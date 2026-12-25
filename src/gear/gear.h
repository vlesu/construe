// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "gear/involute.h"

namespace construe::gear {

inline constexpr double GEAR_MAX_SHIFT = 0.8;
inline constexpr double GEAR_INCH_MM = 25.4;
inline constexpr double GEAR_MIN_TIP_FACTOR = 0.2;
inline constexpr int GEAR_BEZIER_DEGREE = 9;
inline constexpr int GEAR_BEZIER_MAX_DEGREE = 15;
inline constexpr int GEAR_FIT_SAMPLES = 200;
inline constexpr double GEAR_FIT_TOL = 1e-8;
inline constexpr int GEAR_SCAN_POINTS = 400;
inline constexpr double GEAR_JOIN_TOL = 1e-10;
inline constexpr double GEAR_FILLET_SHRINK = 0.7;
inline constexpr int GEAR_FILLET_STEPS = 8;
inline constexpr double GEAR_RACK_TOL = 1e-9;
inline constexpr double GEAR_MIN_CONTACT_RATIO = 1.2;
inline constexpr double GEAR_INTERNAL_TIP_REDUCTION = 0.2;
inline constexpr double GEAR_RACK_G = 0.02;

}
