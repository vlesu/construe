// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "drawing_views/sheet_views.h"

#include <functional>
#include <set>
#include <string>
#include <vector>

namespace construe::regen {
struct AssemblyState;
}

namespace construe::drawing {

inline constexpr double KINEMATIC_PAIR_MM = 3;
inline constexpr double KINEMATIC_GUIDE_MM = 16;
inline constexpr double KINEMATIC_ARROW_MM = 10;
inline constexpr double KINEMATIC_GROUND_MM = 8;
inline constexpr double KINEMATIC_LABEL_MM = 3.5;

struct KinematicDrive {
    std::string mate;
    bool rotation = true;
};

void appendKinematicPairs(const regen::AssemblyState& a, const std::vector<KinematicDrive>& drives, const Vec3& r, const Vec3& u,
                          const std::function<Point2(const Point2&)>& toSheet, const std::string& prefix, std::vector<Primitive>& out);

}
