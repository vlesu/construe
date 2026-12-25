// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_geom/spline.h"

namespace construe::sketch {

struct Projection {
    enum class Kind { Point, Line, Arc, Circle, Ellipse, EllipseArc, Spline };
    Kind kind = Kind::Point;
    double px = 0, py = 0;
    double x1 = 0, y1 = 0, x2 = 0, y2 = 0;
    double cx = 0, cy = 0, r = 0;
    double sx = 0, sy = 0, ex = 0, ey = 0;
    double rx = 0, ry = 0, angle = 0;
    spline::Curve spline;
};
inline bool isEllipseProjection(Projection::Kind k) { return k == Projection::Kind::Ellipse || k == Projection::Kind::EllipseArc; }

}
