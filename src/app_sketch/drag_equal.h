// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_sketch/app_sketch_export.h"
#include "api/geometry_types.h"
#include "sketch/data.h"
#include "sketch/result.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace construe::app {

struct DragEqual {
    std::string curve;
    std::string sample;
    bool radius = false;
    double value = 0;
    Point2 target = Point2::Zero();
};
CONSTRUE_APP_SKETCH_API std::optional<DragEqual> dragEqualAt(const sketch::SketchData& d, const sketch::SolvedState& st, const std::vector<std::string>& points,
                                                             const Point2& target, double absTol, double dirTolRad,
                                                             const std::function<bool(const std::string&)>& skip = {});

}
