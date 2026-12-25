// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "cutsim/stock.h"

#include <cstddef>

namespace construe::cutsim {

inline constexpr int CUTSIM_RADIUS_TABLE = 256;
inline constexpr double CUTSIM_SAMPLE_SHARE = 0.25;
inline constexpr double CUTSIM_HIT_MERGE = 1e-7;
inline constexpr double CUTSIM_COLLISION_CLEAR = 0.01;
inline constexpr double CUTSIM_INSIDE_TOL = 1e-6;
inline constexpr double CUTSIM_RESAMPLE_SHARE = 0.25;
inline constexpr size_t CUTSIM_BATCH = 4096;

double deviationAt(const Stock& part, const Point3& p);

}
