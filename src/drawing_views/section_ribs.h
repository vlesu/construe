// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "drawing_views/view_parts.h"
#include "regen/part_model.h"

#include <optional>
#include <utility>
#include <vector>

namespace construe::doc {
struct Element;
}

namespace construe::drawing::detail {

inline constexpr double BALL_CENTER_TOL = 0.01;
inline constexpr double RIB_PARALLEL_TOL = 1e-6;
inline constexpr double RIB_OUTLINE_CHORD = 0.05;
inline constexpr double RIB_CHAIN_TOL = 1e-4;

std::optional<std::pair<Point3, double>> ballOf(const kernel::Kernel& k, const kernel::PlacedShape& b);

struct CutPlane {
    Point3 origin = Point3::Zero();
    Vec3 normal = Vec3::UnitZ();
    Vec3 along = Vec3::Zero();
    double lo = -1e300, hi = 1e300;
    std::optional<kernel::Motion> turn;
};
std::vector<CutPlane> sectionPlanes(const Cut& c, const Point3& C);

std::vector<kernel::SectionRegion> ribFigures(const kernel::Kernel& k, const doc::Element& el, const regen::PartState& st,
                                              const std::vector<kernel::PlacedShape>& bodies, const std::vector<CutPlane>& planes,
                                              const Frame& f);
void excludeFromHatch(std::vector<kernel::SectionRegion>& regions, const std::vector<kernel::SectionRegion>& figures);

}
