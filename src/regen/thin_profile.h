// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_geom/math.h"
#include "kernel/profile.h"
#include "regen/state.h"

#include <optional>
#include <string>
#include <vector>

namespace construe::regen::thin {

inline constexpr double THIN_JOINT_TOL = 1e-6;
inline constexpr double THIN_MIN_RADIUS = 1e-6;
inline constexpr double THIN_TANGENT_SIN = 1e-9;

struct Seg {
    enum class Kind { Line, Arc, Circle };
    std::string id;
    Kind kind = Kind::Line;
    Point2 a = Point2::Zero(), b = Point2::Zero(), c = Point2::Zero();
    double r = 0;
    bool ccw = true;
};

struct Chain {
    std::vector<Seg> segs;
    bool closed = false;
};

struct Failure {
    std::string detail;
    std::vector<std::string> ids;
};

std::optional<std::vector<Chain>> chainsOf(const std::vector<WorldCurve>& curves, const Plane& frame, Failure& fail);

Vec2 startTangent(const Seg& s);
Vec2 endTangent(const Seg& s);

std::optional<std::vector<Seg>> offsetChain(const Chain& ch, double d, const std::string& prefix, const std::string& joint,
                                            Failure& fail);

Chain extended(const Chain& ch, double L);

std::optional<kernel::Profile> bandProfile(const Chain& ch, double left, double right, const Plane& frame, Failure& fail);

kernel::Segment3 toSegment3(const Seg& s, const Plane& frame);

std::vector<Point2> samplePoints(const Chain& ch, int n);

}
