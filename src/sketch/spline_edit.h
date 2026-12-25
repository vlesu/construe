// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "sketch/sketch_export.h"

#include "base_error/error.h"
#include "sketch/data.h"

#include <functional>
#include <string>
#include <vector>

namespace construe::sketch {

inline constexpr double SPLINE_EDIT_TOL = 1e-6;

struct SplineEditOp {
    enum class Kind { InsertPole, DeletePole, SetDegree };
    Kind kind = Kind::InsertPole;
    Point2 at = Point2::Zero();
    std::string pole;
    int degree = 3;
};

struct SplineEditOutcome {
    SketchData sketch;
    std::vector<std::string> removedConstraints;
    std::vector<std::string> created;
    double deviation = 0;
};

CONSTRUE_SKETCH_API Result<SplineEditOutcome> editSpline(const SketchData& s, const std::string& id, const SplineEditOp& op,
                                     const std::function<std::string(bool entity)>& allocate);

}
