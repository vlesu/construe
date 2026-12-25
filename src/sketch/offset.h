// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "sketch/sketch_export.h"

#include "base_geom/math.h"
#include "sketch/groups.h"

#include <string>
#include <utility>
#include <vector>

namespace construe::sketch {

inline constexpr double OFFSET_JOINT_TOL = 1e-6;
inline constexpr double OFFSET_MIN = 1e-9;
inline constexpr double OFFSET_CURVE_TOL = 1e-4;
inline constexpr int OFFSET_CURVE_MAX_POLES = 512;

struct OffsetChains {
    struct Joint {
        size_t i = 0, j = 0;
        bool iEnd = false, jEnd = false;
    };
    std::string error, errorId;
    std::vector<int> sigma;
    std::vector<Joint> joints;
};
CONSTRUE_SKETCH_API OffsetChains offsetChains(const SketchData& s, const std::vector<std::string>& sources, const std::string& selfGroup = {});

CONSTRUE_SKETCH_API int offsetSign(const SketchData& s, const std::vector<std::string>& sources, const std::string& curve, int side);

struct OffsetItems {
    std::string error, errorId;
    std::vector<GroupItem> items;
};
CONSTRUE_SKETCH_API OffsetItems offsetItems(const SketchData& s, const std::vector<std::string>& sources, double distance, const std::string& valueText,
                        const std::string& selfGroup = {});

CONSTRUE_SKETCH_API bool derivedOffsetDimension(const SketchData& s, const std::string& constraintId);

CONSTRUE_SKETCH_API std::vector<std::string> contourOf(const SketchData& s, const std::string& curve);

CONSTRUE_SKETCH_API std::vector<std::string> edgeContour(const std::vector<std::pair<std::string, Projection>>& curves, const std::string& start);

}
