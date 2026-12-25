// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "sketch/sketch_export.h"

#include "base_geom/approx.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "sketch/result.h"
#include "solver/types.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace construe::sketch3d {

enum class EntityType { Point, Line, Arc, Spline };

struct Entity {
    std::string id;
    EntityType type = EntityType::Point;
    Point3 p = Point3::Zero();
    std::string p1, p2;
    std::string center, start, end;
    std::vector<std::string> poles;
    bool construction = false;
};

enum class ConstraintType {
    Coincident,
    AlongX,
    AlongY,
    AlongZ,
    Parallel,
    Perpendicular,
    Tangent,
    PointOnCurve,
    PointInPlane,
    OnVertex,
    Fix,
    Distance,
    Length,
    Radius,
    Angle
};

struct Constraint {
    std::string id;
    ConstraintType type = ConstraintType::Coincident;
    std::vector<std::string> refs;
    std::optional<Point3> target;
    std::string bound;
};

struct CONSTRUE_SKETCH_API Data {
    std::vector<Entity> entities;
    std::vector<Constraint> constraints;
    const Entity* entity(const std::string& id) const;
};

struct PlaneInput {
    Point3 origin = Point3::Zero();
    Vec3 normal = Vec3::UnitZ();
};

struct Input {
    std::map<std::string, double> values;
    std::map<std::string, PlaneInput> planes;
    std::map<std::string, Point3> vertices;
};

struct Curve {
    std::string id;
    EntityType type = EntityType::Line;
    bool construction = false;
    Point3 a = Point3::Zero(), b = Point3::Zero();
    Point3 center = Point3::Zero();
    Vec3 normal = Vec3::UnitZ();
    double radius = 0;
    approx::Curve3 spline;
};

struct Solution {
    sketch::SketchStatus status = sketch::SketchStatus::UnderConstrained;
    int dof = 0;
    std::map<std::string, Point3> points;
    std::vector<Curve> curves;
    std::vector<sketch::ConflictGroup> conflicts;
    std::vector<std::string> redundant;
    std::vector<Error> messages;
};

CONSTRUE_SKETCH_API std::optional<Error> check(const Data& d);

CONSTRUE_SKETCH_API Solution solve(const Data& d, const Input& in, const solver::CancelToken* cancel = nullptr);

CONSTRUE_SKETCH_API Point3 curvePoint(const Curve& c, double s);
CONSTRUE_SKETCH_API double curveLength(const Curve& c);

}
