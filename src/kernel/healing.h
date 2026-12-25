// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_geom/math.h"
#include "kernel/shape.h"

#include <string>
#include <vector>

namespace construe::kernel {

struct ValidityReport {
    bool valid = true;
    std::vector<std::string> issues;
};

struct CanonicalFaces {
    Shape shape;
    int replaced = 0;
    double maxGap = 0;
};

struct ShapeDefect {
    std::string kind;
    Point3 at = Point3::Zero();
    std::vector<int> faces;
};

struct HealResult {
    Shape shape;
    bool healed = false;
    double toleranceBefore = 0;
    double toleranceAfter = 0;
};

}
