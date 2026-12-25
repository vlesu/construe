// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_geom/math.h"

#include <optional>
#include <string>
#include <vector>

namespace construe::kernel {

using SegmentId = std::string;

struct Segment3 {
    enum class Kind { Line, Arc, Circle, Ellipse, EllipseArc, Spline };
    SegmentId id;
    Kind kind = Kind::Line;
    Point3 p1 = Point3::Zero(), p2 = Point3::Zero();
    Point3 center = Point3::Zero();
    double radius = 0;
    double minorRadius = 0;
    Vec3 xDir = Vec3::UnitX();
    Point3 start = Point3::Zero(), end = Point3::Zero();
    std::vector<Point3> poles;
    std::vector<double> weights, knots;
    std::vector<int> mults;
    int degree = 0;
    bool reversed = false;
};

struct Loop3 {
    std::vector<Segment3> segments;
};

struct Profile {
    Plane plane;
    Loop3 outer;
    std::vector<Loop3> holes;
    std::optional<Point3> start;
};

struct ProfileInfo {
    double area = 0;
    bool outerCCW = true;
    std::vector<bool> holesCW;
};

}
