// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include <algorithm>

namespace construe {

inline constexpr double LINEAR_TOL = 1e-7;
inline constexpr double ANGULAR_TOL = 1e-12;

inline constexpr double DEGENERATE_EPS = 1e-12;
inline constexpr double SAFE_DIV_MIN = 1e-9;

inline double safeDiv(double num, double den) { return num / std::max(SAFE_DIV_MIN, den); }

}
