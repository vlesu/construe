// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_geom/math.h"
#include "kernel/queries.h"

#include <array>
#include <vector>

namespace construe::kernel {

inline constexpr double KERNEL_SURFACE_SEW_TOL = 1e-4;
struct BSplineSurfaceSpec {
    int pu = 3, pv = 3, nu = 0, nv = 0;
    std::vector<double> Uu, Uv;
    std::vector<Point3> P;
};

struct SurfaceSpec {
    SurfaceInfo::Kind kind = SurfaceInfo::Kind::Plane;
    Point3 point = Point3::Zero();
    Vec3 dir = Vec3::UnitZ();
    double radius = 0;
    double minorRadius = 0;
    double halfAngle = 0;
    BSplineSurfaceSpec spline;
};
struct CurveSpec {
    enum class Kind { Line, Circle, Interp, BSpline };
    Kind kind = Kind::Line;
    Point3 center = Point3::Zero();
    Vec3 axis = Vec3::UnitZ();
    double radius = 0;
    std::vector<Point3> points;
    int surfaceA = -1, surfaceB = -1;
    int degree = 3;
    std::vector<double> knots;
    std::vector<Point3> poles;
};
struct EdgeSpec {
    CurveSpec curve;
    int v1 = 0, v2 = 0;
};
struct LoopEdge {
    int edge = 0;
    bool reversed = false;
};
struct FaceSpec {
    int surface = 0;
    std::vector<std::vector<LoopEdge>> loops;
    Point3 inside = Point3::Zero();
    Vec3 outward = Vec3::UnitZ();
};
struct SolidSpec {
    std::vector<Point3> vertices;
    std::vector<SurfaceSpec> surfaces;
    std::vector<EdgeSpec> edges;
    std::vector<FaceSpec> faces;
    double tolerance = 1e-5;
};

struct MeshSpec {
    std::vector<Point3> vertices;
    std::vector<std::array<int, 3>> triangles;
};

}
