// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "sketch/sketch_export.h"

#include "base_geom/geom2.h"
#include "sketch/projection.h"

#include <map>
#include <string>
#include <utility>
#include <vector>

namespace construe::sketch {

struct SketchData;

CONSTRUE_SKETCH_API std::vector<std::pair<std::string, Point2>> holePointPositions(const SketchData& sketch, const std::map<std::string, Point2>& points,
                                                               const std::map<std::string, Projection>* projections);

}
