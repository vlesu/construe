// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "sketch/sketch_export.h"

#include "base_geom/math.h"
#include "base_geom/spline.h"
#include "sketch/data.h"

#include <functional>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace construe::sketch {

inline constexpr int FILLET_NEWTON_ITER = 60;
inline constexpr double FILLET_TOL = 1e-10;

struct CONSTRUE_SKETCH_API CornerSide {
    bool spline = false;
    Point2 v = Point2::Zero(), far = Point2::Zero();
    spline::Flat f;
    bool fromStart = true;
    double sMax() const;
    Point2 at(double s) const;
    Point2 dir(double s) const;
    double curveParam(double s) const { return fromStart ? f.a + s : f.b - s; }
};

struct FilletContact {
    Point2 t1 = Point2::Zero(), t2 = Point2::Zero(), center = Point2::Zero();
    double s1 = 0, s2 = 0;
};

CONSTRUE_SKETCH_API std::optional<FilletContact> filletContact(const CornerSide& a, const CornerSide& b, double R);

CONSTRUE_SKETCH_API std::optional<double> sideParamAtLength(const CornerSide& side, double l);

CONSTRUE_SKETCH_API std::optional<Point2> cornerVertex(const CornerSide& a, const CornerSide& b, const Point2& v);

struct SplineShortening {
    std::vector<std::string> created;
    std::set<std::string> moved;
    std::set<std::string> gone;
};

CONSTRUE_SKETCH_API SplineShortening shortenSplineEnd(SketchData& s, const std::string& id, bool fromStart, double t,
                                  const std::function<std::string(bool entity)>& allocate);

}
