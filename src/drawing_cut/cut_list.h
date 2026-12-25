// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "drawing_cut/cutting.h"
#include "base_geom/math.h"

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace construe::drawing {

inline constexpr double CUT_LENGTH_TOL = 0.01;
inline constexpr double CUT_NORMAL_TOL = 1e-6;
inline constexpr double CUT_AREA_TOL = 0.01;

bool sameBlank(const CutPiece& a, const CutPiece& b);

}
