// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_sketch/app_sketch_export.h"
#include "base_geom/math.h"
#include "sketch/data.h"
#include "sketch/result.h"

#include <functional>
#include <string>
#include <vector>

namespace construe::app {

CONSTRUE_APP_SKETCH_API std::vector<Point2> ellipsePolyline(const Point2& c, const sketch::SolvedState::EllipseShape& sh,
                                                            int n);
CONSTRUE_APP_SKETCH_API std::vector<Point2> ellipseArcPolyline(const Point2& c, const sketch::SolvedState::EllipseShape& sh,
                                                               const Point2& start, const Point2& end, int n);
CONSTRUE_APP_SKETCH_API std::vector<Point2> splinePolyline(const sketch::Entity& e,
                                                           const std::function<Point2(const std::string&)>& pos);

}
