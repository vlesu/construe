// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "base_geom/math.h"
#include "io_sheet/io_sheet_export.h"
#include "kernel/queries.h"

#include <string>
#include <vector>

namespace construe::exchange {

inline constexpr double FLAT_LAYOUT_GAP = 10;
inline constexpr int FLAT_LABEL_DECIMALS = 2;

struct FlatVertex {
    Point2 p = Point2::Zero();
    double bulge = 0;
};

struct FlatLoop {
    bool circle = false;
    Point2 center = Point2::Zero();
    double radius = 0;
    std::vector<FlatVertex> vertices;
    int depth = 0;
    double area = 0;
};

struct FlatBend {
    Point2 a = Point2::Zero(), b = Point2::Zero();
    bool up = true;
    double angle = 0;
    int steps = 1;
    std::string label;
};

struct FlatDxfPart {
    std::string name;
    std::vector<FlatLoop> loops;
    std::vector<FlatBend> bends;
    std::vector<std::string> labels;
};

CONSTRUE_IO_SHEET_API Result<std::vector<FlatLoop>> flatLoops(const std::vector<kernel::Curve2>& curves);
CONSTRUE_IO_SHEET_API double flatArea(const std::vector<FlatLoop>& loops);
CONSTRUE_IO_SHEET_API std::string flatDxf(const std::vector<FlatDxfPart>& parts, bool bendLines, bool segments = false,
                                    bool labels = false);
CONSTRUE_IO_SHEET_API Status writeFlatDxf(const std::string& path, const std::vector<FlatDxfPart>& parts, bool bendLines,
                                    bool segments = false, bool labels = false);

}
