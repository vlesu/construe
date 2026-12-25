// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "sketch/sketch_export.h"

#include "base_geom/math.h"
#include "sketch/data.h"

#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace construe::sketch {

struct SolvedState;

enum class SketchOp {
    Mirror,
    LinearPattern,
    CircularPattern,
    Offset,
    TrimTarget,
    TrimCutter,
    FilletSide,
};

struct CurveKinds {
    std::set<EntityType> entities;
    std::set<Projection::Kind> projections;
};
CONSTRUE_SKETCH_API const CurveKinds& curveKinds(SketchOp op);
CONSTRUE_SKETCH_API bool acceptsElement(const SketchData& s, SketchOp op, const std::string& id);

struct ElementGeometry {
    enum class Kind { Point, Line, Circle, Arc };
    Kind kind = Kind::Point;
    Point2 p = Point2::Zero();
    Point2 a = Point2::Zero();
    Point2 b = Point2::Zero();
    Point2 c = Point2::Zero();
    double r = 0;
    std::string pa, pb, center;
    bool projected = false;
};
CONSTRUE_SKETCH_API std::optional<ElementGeometry> geometryOf(const SketchData& s, const std::string& id, const SolvedState* st = nullptr);

CONSTRUE_SKETCH_API std::vector<Point2> projectionPoints(const Projection& p, int steps);

CONSTRUE_SKETCH_API std::optional<Point2> pointPos(const SketchData& s, const std::string& id, const SolvedState* st = nullptr);

class CONSTRUE_SKETCH_API CoincidenceClusters {
public:
    explicit CoincidenceClusters(const SketchData& s);
    void mergeByPosition(const std::map<std::string, Point2>& positions, double tol);
    std::string root(const std::string& id) const;
    bool same(const std::string& a, const std::string& b) const { return root(a) == root(b); }
    std::vector<std::string> members(const std::string& id) const;

private:
    void unite(const std::string& a, const std::string& b);
    mutable std::map<std::string, std::string> parent_;
};

CONSTRUE_SKETCH_API std::vector<std::string> curveEnds(const Entity& e);

CONSTRUE_SKETCH_API std::optional<Point2> tangentAtEnd(const SketchData& s, const Entity& e, const std::string& end, const SolvedState* st = nullptr);

}
