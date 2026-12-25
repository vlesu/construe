// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_geom/math.h"
#include "base_geom/spline.h"

#include <array>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace construe::kernel {

struct Counts {
    int solids = 0, faces = 0, edges = 0, vertices = 0;
};

struct LogicalEdge {
    std::vector<int> edges;
    std::pair<int, int> faces{0, 0};
    std::vector<int> ends;
};

struct CanonicalTopology {
    std::vector<LogicalEdge> logicalEdges;
    std::vector<int> essentialVertices;
    std::vector<int> specialVertices;
    std::vector<int> seams;
    Counts counts;
};

struct MassProperties {
    double volume = 0, area = 0;
    Point3 centroid = Point3::Zero();
    Eigen::Matrix3d inertia = Eigen::Matrix3d::Zero();
};

struct SurfaceInfo {
    enum class Kind { Plane, Cylinder, Cone, Sphere, Torus, Other };
    Kind kind = Kind::Other;
    Point3 point = Point3::Zero();
    Vec3 dir = Vec3::UnitZ();
    double radius = 0;
    double minorRadius = 0;
    double halfAngle = 0;
    bool convex = true;
    std::string otherKind;
};

struct GeometryEvaluator {
    virtual ~GeometryEvaluator() = default;
    int dim = 2;
    std::array<double, 2> lo{}, hi{};
    double orient = 1;
    virtual bool eval(const double* prm, Point3& p, std::array<Vec3, 2>& d1, std::array<Vec3, 3>& d2) const = 0;
    virtual bool nearest(const Point3& q, double* prm) const = 0;
};

struct SubShapeRef {
    enum class Kind { Whole, Face, Edge, Vertex } kind = Kind::Whole;
    int index = -1;
};
struct ShapeDistance {
    double distance = std::numeric_limits<double>::infinity();
    Point3 pa = Point3::Zero(), pb = Point3::Zero();
    bool overlap = false;
};

struct CurveInfo {
    enum class Kind { Line, Circle, Other };
    Kind kind = Kind::Other;
    Point3 p1 = Point3::Zero(), p2 = Point3::Zero();
    Point3 center = Point3::Zero();
    Vec3 axis = Vec3::UnitZ();
    double radius = 0;
    bool closed = false;
    std::string otherKind;
};

struct Curve2 {
    enum class Kind { Point, Line, Arc, Circle, Spline, Ellipse, EllipseArc };
    Kind kind = Kind::Point;
    Point2 p = Point2::Zero();
    Point2 p1 = Point2::Zero(), p2 = Point2::Zero();
    Point2 center = Point2::Zero();
    double radius = 0;
    Point2 start = Point2::Zero(), end = Point2::Zero();
    double minor = 0, angle = 0;
    spline::Curve spline;
};

struct CurveSet {
    int edge = -1;
    int face = -1;
    Vec3 half = Vec3::Zero();
};

}
