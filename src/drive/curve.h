// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "drive/drive_export.h"

#include "base_geom/math.h"

#include <vector>

namespace construe::drive {

struct Seg {
    enum class Kind { Line, Arc };
    Kind kind = Kind::Line;
    Point2 a = Point2::Zero(), b = Point2::Zero();
    Point2 center = Point2::Zero();
    double radius = 0;
    bool ccw = true;
};
using Loop = std::vector<Seg>;

CONSTRUE_DRIVE_API double segLength(const Seg& s);
CONSTRUE_DRIVE_API double arcSweep(const Seg& s);
CONSTRUE_DRIVE_API Point2 segPoint(const Seg& s, double u);
CONSTRUE_DRIVE_API double loopArea(const Loop& l);
CONSTRUE_DRIVE_API bool loopClosed(const Loop& l, double tol = 1e-9);

}
