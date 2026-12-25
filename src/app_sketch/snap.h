// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_sketch/app_sketch_export.h"
#include "base_geom/math.h"

#include <optional>
#include <set>
#include <string>
#include <vector>

namespace construe::app::snap {

CONSTRUE_APP_SKETCH_API Point2 nearestOnSegment(const Point2& a, const Point2& b, const Point2& p);
CONSTRUE_APP_SKETCH_API std::optional<Point2> nearestOnCircle(const Point2& c, double r, const Point2& p);
CONSTRUE_APP_SKETCH_API std::optional<Point2> nearestOnArc(const Point2& c, const Point2& start, const Point2& end, const Point2& p);
CONSTRUE_APP_SKETCH_API Point2 nearestOnEllipse(const Point2& c, double rx, double ry, double angle, const Point2& p);

struct Curve {
    enum class Kind { Segment, Circle, Arc };
    Kind kind = Kind::Segment;
    Point2 a = Point2::Zero(), b = Point2::Zero();
    Point2 c = Point2::Zero();
    double r = 0;
    Point2 start = Point2::Zero(), end = Point2::Zero();
};
CONSTRUE_APP_SKETCH_API std::vector<Point2> intersect(const Curve& u, const Curve& v);

CONSTRUE_APP_SKETCH_API bool pointInPlane(const Plane& plane, const Point3& p, double tol);
CONSTRUE_APP_SKETCH_API bool polylineInPlane(const Plane& plane, const std::vector<Point3>& pts, double tol);
CONSTRUE_APP_SKETCH_API std::optional<Point2> nearestOnPolyline(const std::vector<Point2>& pts, const Point2& p);

enum class Direction { None, Horizontal, Vertical, Parallel, Perpendicular, Tangent };
struct DirectionResult {
    Direction kind = Direction::None;
    Point2 end = Point2::Zero();
};
CONSTRUE_APP_SKETCH_API DirectionResult snapDirection(const Point2& a, const Point2& b, double tolRad,
                              const std::optional<Point2>& woken, const std::optional<Point2>& tangent);

CONSTRUE_APP_SKETCH_API Point2 arcContinuation(const Point2& c, const Point2& q, bool atStart);

CONSTRUE_APP_SKETCH_API bool alongTangent(const Point2& dir, const Point2& t, double tolRad);

CONSTRUE_APP_SKETCH_API double arc3RadiusSensitivity(const Point2& a, const Point2& b, const Point2& m);

CONSTRUE_APP_SKETCH_API std::string directionHintKey(const std::string& type, const std::string& other);

CONSTRUE_APP_SKETCH_API std::vector<std::string> orderHintKeys(const std::vector<std::string>& keys);

class CONSTRUE_APP_SKETCH_API DismissedHints {
public:
    bool dismiss(const std::vector<std::string>& shown);
    bool contains(const std::string& key) const;
    void retain(const std::vector<std::string>& offered);
    void clear();
    bool empty() const;
    const std::set<std::string>& keys() const;

private:
    std::set<std::string> keys_;
};

CONSTRUE_APP_SKETCH_API bool polylineInside(const std::vector<Point2>& pts, const Point2& c0, const Point2& c1);
CONSTRUE_APP_SKETCH_API bool polylineTouches(const std::vector<Point2>& pts, const Point2& c0, const Point2& c1);

}
