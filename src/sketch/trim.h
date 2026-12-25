// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "sketch/sketch_export.h"

#include "base_error/error.h"
#include "base_geom/math.h"
#include "base_geom/spline.h"
#include "sketch/data.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace construe::sketch {

inline constexpr double TRIM_TOL = 1e-6;

struct TrimPiece {
    enum class Kind { Line, Arc, Circle, Ellipse, EllipseArc, Spline };
    Kind kind = Kind::Line;
    Point2 a = Point2::Zero(), b = Point2::Zero();
    Point2 center = Point2::Zero();
    Point2 start = Point2::Zero(), end = Point2::Zero();
    double r = 0;
    double rx = 0, ry = 0, angle = 0;
    spline::Curve curve;
};

struct Cut {
    Point2 point = Point2::Zero();
    double param = 0;
    std::string cutter;
    std::optional<std::string> cutterPoint;
};

struct TrimPlan {
    enum class Action { Delete, TrimStart, TrimEnd, Split, CircleToArc, EllipseToArc, PeriodicToOpen };
    std::string curve;
    Action action = Action::Delete;
    TrimPiece removed;
    std::optional<Cut> lo, hi;
};

struct TrimOutcome {
    SketchData sketch;
    std::vector<std::string> removedConstraints;
    std::vector<std::string> created;
};

CONSTRUE_SKETCH_API const char* trimActionName(TrimPlan::Action a);

CONSTRUE_SKETCH_API std::vector<Point2> curveIntersections(const SketchData& s, const std::string& a, const std::string& b);

CONSTRUE_SKETCH_API Result<TrimPlan> trimPlan(const SketchData& s, const std::string& curve, const Point2& pick);
CONSTRUE_SKETCH_API Result<TrimOutcome> trim(const SketchData& s, const std::string& curve, const Point2& pick,
                         const std::function<std::string(bool entity)>& allocate);

struct ExtendTarget {
    std::string source;
    Projection geometry;
};

struct ExtendPlan {
    std::string curve;
    bool atEnd = true;
    std::string point;
    Point2 from = Point2::Zero(), to = Point2::Zero();
    std::string target;
    bool implicit = false;
    std::optional<std::string> targetPoint;
    TrimPiece added;
    double length = 0;
};

CONSTRUE_SKETCH_API Result<ExtendPlan> extendPlan(const SketchData& s, const std::string& curve, const std::optional<Point2>& pick,
                              const std::vector<ExtendTarget>& implicit = {});

struct ExtendPick {
    std::string curve;
    std::optional<Point2> pick;
};

struct ExtendOutcome {
    SketchData sketch;
    std::vector<std::string> extended;
    std::vector<std::pair<std::string, Error>> skipped;
    std::vector<std::string> removedConstraints;
    std::vector<std::string> created;
};

CONSTRUE_SKETCH_API Result<ExtendOutcome> extend(const SketchData& s, const std::vector<ExtendPick>& picks, const std::vector<ExtendTarget>& implicit,
                             const std::function<std::string(bool entity)>& allocate);

struct SplitOutcome {
    SketchData sketch;
    std::vector<std::string> parts;
    std::vector<std::string> removedConstraints;
    std::vector<std::string> created;
};

CONSTRUE_SKETCH_API Result<SplitOutcome> split(const SketchData& s, const std::string& curve, const std::vector<Point2>& at,
                           const std::function<std::string(bool entity)>& allocate);

CONSTRUE_SKETCH_API std::vector<Point2> cutPoints(const SketchData& s, const std::string& curve);

struct PathCrossing {
    std::string curve;
    Point2 point = Point2::Zero();
};

CONSTRUE_SKETCH_API std::vector<PathCrossing> pathCrossings(const SketchData& s, const std::vector<Point2>& path);

CONSTRUE_SKETCH_API Result<TrimOutcome> trimPath(const SketchData& s, const std::vector<Point2>& path,
                             const std::function<std::string(bool entity)>& allocate);

CONSTRUE_SKETCH_API Result<TrimOutcome> corner(const SketchData& s, const std::string& a, const std::optional<Point2>& pickA, const std::string& b,
                           const std::optional<Point2>& pickB, const std::function<std::string(bool entity)>& allocate);

}
