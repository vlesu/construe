// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "toolpath/toolpath_export.h"

#include <vector>

namespace construe::toolpath {

enum class Cutter { Flat, Ball, BullNose, Chamfer, Drill };

struct HolderSegment {
    double length = 0;
    double bottom = 0;
    double top = 0;
};

struct ToolShape {
    Cutter cutter = Cutter::Flat;
    double diameter = 10;
    double cornerRadius = 0;
    double tipDiameter = 0;
    double angle = 0;
    double fluteLength = 20;
    double shankDiameter = 0;
    double stickout = 40;
    std::vector<HolderSegment> holder;
};

CONSTRUE_TOOLPATH_API double cutterHeightAt(const ToolShape& t, double r);

CONSTRUE_TOOLPATH_API double bodyRadiusAt(const ToolShape& t, double h);

CONSTRUE_TOOLPATH_API double totalLength(const ToolShape& t);

}
