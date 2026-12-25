// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_geom/math.h"
#include "kernel/shape.h"

#include <array>
#include <string>
#include <utility>
#include <vector>

namespace construe::kernel {

struct Extent {
    enum class Kind { Blind, Symmetric, ThroughAll, ThroughAllBoth };
    Kind kind = Kind::Blind;
    double depth = 0;
    Shape bounds;
};

struct Axis {
    Point3 origin = Point3::Zero();
    Vec3 direction = Vec3::UnitZ();
};

struct PathSegment {
    std::string id;
    bool arc = false;
    Point3 a = Point3::Zero(), b = Point3::Zero(), center = Point3::Zero();
    Vec3 axis = Vec3::UnitZ();
    int degree = 3;
    std::vector<double> knots;
    std::vector<Point3> poles;
    double t0 = 0, t1 = 0;
    bool spline() const { return !poles.empty(); }
};

struct SweepOptions {
    double twist = 0;
    bool fixedOrientation = false;
    std::vector<Point3> guide;
    std::vector<std::vector<Point3>> moreGuides;
};

struct RevolveExtent {
    enum class Kind { Angle, Symmetric, Full };
    Kind kind = Kind::Full;
    double value = 0;
};

enum class BoolKind { Union, Subtract, Intersect };

struct KnurlSpec {
    Point3 origin;
    Vec3 axis = Vec3(0, 0, 1);
    Vec3 xDir = Vec3(1, 0, 0);
    double vertex = 0, half = 0, sideEnd = 0, outer = 0;
    int count = 0;
    double z0 = 0, z1 = 0, twist = 0;
    int systems = 1;
};

struct Motion {
    std::array<double, 9> r{1, 0, 0, 0, 1, 0, 0, 0, 1};
    Vec3 t = Vec3::Zero();
};

struct EdgeRef {
    int edge = 0;
    std::string label;
    double size = 0;
    double size2 = 0;
    double angle = 0;
    bool flip = false;
    std::vector<std::pair<double, double>> radii;
    bool linear = false;
};

}
