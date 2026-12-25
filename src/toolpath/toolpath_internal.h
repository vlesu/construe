// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "kernel/queries.h"
#include "toolpath/operations.h"

#include <vector>

namespace construe::toolpath {

inline constexpr int TOOLPATH_DECIMALS = 4;
inline constexpr double TOOLPATH_ARC_TOL = 0.005;
inline constexpr double TOOLPATH_MIN_AREA = 1e-6;
inline constexpr double TOOLPATH_CHAIN_TOL = 1e-3;
inline constexpr double TOOLPATH_SECTION_CHORD = 0.01;
inline constexpr double TOOLPATH_CHAMFER_CLEAR = 0.2;
inline constexpr int TOOLPATH_SEARCH_STEPS = 60;
inline constexpr double TOOLPATH_MESH_ANGLE = 0.35;
inline constexpr double TOOLPATH_SLICE_LIFT = 1e-3;
inline constexpr double TOOLPATH_STOCK_OVERLAP = 0.9;
inline constexpr double TOOLPATH_GROOVE_STEP = 0.8;
inline constexpr double TOOLPATH_NOSE_ARC_STEP = 0.2;
inline constexpr double TOOLPATH_REVOLUTION_TOL = 0.01;

std::vector<Loop> normalizeLoops(std::vector<Loop> loops);
std::vector<Point2> curvePoints2(const kernel::Curve2& c, double chord);
std::vector<Loop> chainLoops(const std::vector<std::vector<Point2>>& pieces, double tol);

}
