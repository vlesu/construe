// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "sketch/sketch_export.h"

#include "base_error/error.h"
#include "base_geom/math.h"
#include "base_geom/spline.h"

#include <array>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace construe::sketch {

struct SolvedState {
    std::map<std::string, Point2> points;
    std::map<std::string, double> radii;
    struct EllipseShape {
        double rx = 0, ry = 0, angle = 0;
        bool operator==(const EllipseShape&) const = default;
    };
    std::map<std::string, EllipseShape> ellipses;
    std::map<std::string, std::vector<double>> weights;
    bool operator==(const SolvedState&) const = default;
};

enum class SketchStatus { UnderConstrained, FullyConstrained, OverConstrainedRedundant, Conflict, NotConverged, Error };
CONSTRUE_SKETCH_API const char* sketchStatusName(SketchStatus s);

enum class EntityState { Free, Fixed, Conflict };

struct ConflictGroup {
    std::vector<std::string> ids;
    std::string suggested;
    bool undetermined = false;
    std::vector<std::string> arcs;
    std::string explanation;
};

struct Segment {
    enum class Kind { Line, Arc, Circle, Ellipse, EllipseArc, Spline };
    std::string id;
    Kind kind = Kind::Line;
    Point2 p1 = Point2::Zero(), p2 = Point2::Zero();
    Point2 center = Point2::Zero();
    double radius = 0;
    double minorRadius = 0, angle = 0;
    Point2 start = Point2::Zero(), end = Point2::Zero();
    spline::Curve curve;
    bool reversed = false;
};

struct Loop {
    std::vector<Segment> segments;
};

struct Region {
    std::string regionId;
    int depth = 0;
    Loop outer;
    std::vector<Loop> holes;
    double area = 0;
    Point2 interiorPoint = Point2::Zero();
};

struct CONSTRUE_SKETCH_API ProfileSet {
    std::vector<Region> regions;
    std::vector<Error> messages;
    const Region* find(const std::string& regionId) const;
};

struct RegionTriangles {
    std::vector<Point2> vertices;
    std::vector<std::array<int, 3>> triangles;
};

struct SketchResult {
    SketchStatus status = SketchStatus::UnderConstrained;
    std::optional<int> dof;
    std::map<std::string, EntityState> entityState;
    std::vector<ConflictGroup> conflicts;
    std::vector<std::string> redundant;
    std::vector<ConflictGroup> redundantGroups;
    std::vector<std::string> unsatisfied;
    SolvedState state;
    std::map<std::string, double> reference;
    std::vector<Error> errors;
    std::vector<Error> messages;
    ProfileSet profiles;
};

}
