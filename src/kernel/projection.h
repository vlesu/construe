// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "base_geom/math.h"
#include "kernel/kernel_export.h"
#include "kernel/operation_params.h"
#include "kernel/shape.h"

#include <vector>

namespace construe::kernel {

struct PlacedShape {
    Shape shape;
    Motion motion;
};
struct ViewDirection {
    Vec3 toViewer = Vec3::UnitZ();
    Vec3 up = Vec3::UnitY();
};
struct HlrParams {
    HlrParams(double chord) : chordTol(chord) {}
    double chordTol;
};
struct ViewCurve {
    enum class Kind { Line, Circle, Arc, Polyline };
    Kind kind = Kind::Line;
    Point2 p1 = Point2::Zero(), p2 = Point2::Zero();
    Point2 center = Point2::Zero();
    double radius = 0;
    double start = 0, end = 0;
    std::vector<Point2> points;
};
struct HlrProjection {
    std::vector<ViewCurve> visible, hidden, visibleSmooth, hiddenSmooth;
    std::vector<Error> warnings;
};
CONSTRUE_KERNEL_API void promoteOuterContour(HlrProjection& p);
inline constexpr int KERNEL_HLR_CONTOUR_RASTER = 1024;
inline constexpr double KERNEL_HLR_CONTOUR_SHARE = 0.5;
struct SectionRegion {
    int item = 0;
    std::vector<std::vector<Point2>> loops;
};
struct SectionCut {
    std::vector<PlacedShape> bodies;
    std::vector<SectionRegion> regions;
    std::vector<int> bodyItems;
};

}
