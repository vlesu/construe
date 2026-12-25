// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_geom/math.h"
#include "kernel/profile.h"
#include "kernel/queries.h"

#include <vector>

namespace construe::kernel {

struct DevelopMap {
    enum class Kind { Plane, Cylinder, Cone };
    Kind kind = Kind::Plane;
    Point3 origin = Point3::Zero();
    Vec3 axis = Vec3::UnitZ();
    Vec3 xRef = Vec3::UnitX();
    double radius = 0;
    double halfAngle = 0;
};
struct DevelopedSpec {
    DevelopMap map;
    Profile region;
    std::vector<Profile> minus;
    double inner = 0, outer = 0;
};
struct Developability {
    SurfaceInfo::Kind kind = SurfaceInfo::Kind::Other;
    DevelopMap map;
    double gaussian = 0;
};
struct DevelopedCurve {
    Curve2 curve;
    bool reversed = false;
};
struct DevelopedSection {
    std::vector<DevelopedCurve> outer;
    std::vector<std::vector<DevelopedCurve>> holes;
};
struct Ruling {
    Point3 p = Point3::Zero(), q = Point3::Zero();
    Point2 P = Point2::Zero(), Q = Point2::Zero();
};
struct RuledDevelopment {
    std::vector<Ruling> rulings;
    double maxStrain = 0;
};
inline constexpr int KERNEL_DEVELOP_GRID = 9;
inline constexpr double KERNEL_DEVELOP_CURV_TOL = 1e-9;
inline constexpr double KERNEL_DEVELOP_FIT_TOL = 1e-7;

}
