// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "base_geom/math.h"
#include "regen/regen_export.h"
#include "sketch/sketch.h"

#include <array>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace construe::regen::frame {

struct Section {
    Point2 centroid = Point2::Zero();
    double u0 = 0, u1 = 0, v0 = 0, v1 = 0;
};

CONSTRUE_REGEN_API std::optional<Point2> anchorPoint(const Section& s, const std::string& anchor);

CONSTRUE_REGEN_API std::array<double, 4> symmetryMatrix(const std::string& code);

inline constexpr double FRAME_SYMMETRY_TOL = 1e-6;
struct BoundarySegment {
    enum class Kind { Line, Arc, Circle, Other } kind = Kind::Line;
    Point2 p1 = Point2::Zero(), p2 = Point2::Zero();
    Point2 center = Point2::Zero();
    double radius = 0;
    Point2 start = Point2::Zero(), end = Point2::Zero();
};
CONSTRUE_REGEN_API std::vector<std::string> sectionSymmetry(const std::vector<std::vector<BoundarySegment>>& loops, const Point2& centroid);

struct ProfileSection {
    std::optional<Error> error;
    sketch::Region region;
    Section quantities;
    std::map<std::string, Point2> anchors;
    std::vector<std::pair<std::string, std::string>> anchorLabels;
    std::string element, title;
    std::vector<std::string> symmetry;
};

}
