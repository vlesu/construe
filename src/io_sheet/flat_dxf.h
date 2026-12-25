// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "io_sheet/flat_pattern.h"

#include <vector>

namespace construe::exchange {

inline constexpr double FLAT_JOIN_TOL = 1e-4;
inline constexpr double FLAT_MERGE_TOL = 1e-6;
inline constexpr double FLAT_FULL_TURN_TOL = 1e-12;
inline constexpr double FLAT_SPLINE_TOL = 1e-3;
inline constexpr double FLAT_BEND_TEXT_HEIGHT = 3.5;
inline constexpr const char* FLAT_LABEL_LAYER = "LABELS";
inline constexpr double FLAT_LABEL_HEIGHT = 3.5;
inline constexpr double FLAT_BEND_LABEL_HEIGHT = 2.5;
inline constexpr double FLAT_LABEL_STEP = 1.7;

struct FlatLayout {
    std::vector<Point2> shifts;
    double width = 0, height = 0;
};
FlatLayout flatLayout(const std::vector<FlatDxfPart>& parts);

}

namespace construe::io {
using construe::exchange::FLAT_JOIN_TOL;
using construe::exchange::FLAT_MERGE_TOL;
using construe::exchange::FLAT_FULL_TURN_TOL;
using construe::exchange::FLAT_LAYOUT_GAP;
using construe::exchange::FLAT_SPLINE_TOL;
using construe::exchange::FLAT_BEND_TEXT_HEIGHT;
using construe::exchange::FLAT_LABEL_LAYER;
using construe::exchange::FLAT_LABEL_HEIGHT;
using construe::exchange::FLAT_BEND_LABEL_HEIGHT;
using construe::exchange::FLAT_LABEL_DECIMALS;
using construe::exchange::FLAT_LABEL_STEP;
using construe::exchange::FlatVertex;
using construe::exchange::FlatLoop;
using construe::exchange::FlatBend;
using construe::exchange::FlatDxfPart;
using construe::exchange::FlatLayout;
using construe::exchange::flatLoops;
using construe::exchange::flatArea;
using construe::exchange::flatLayout;
using construe::exchange::flatDxf;
using construe::exchange::writeFlatDxf;
}
