// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "drive/curve.h"
#include "drive/drive_export.h"

#include "base_error/error.h"

#include <functional>
#include <vector>

namespace construe::drive {

inline constexpr double DRIVE_LENGTH_TOL = 1e-9;

enum class Side { Outer, Inner };
struct Wheel {
    Point2 c = Point2::Zero();
    double r = 0;
    Side side = Side::Outer;
};

struct DrivePath {
    std::vector<Seg> arcs, tangents;
    std::vector<double> wrap;
    double length = 0;
    CONSTRUE_DRIVE_API Loop loop() const;
};

CONSTRUE_DRIVE_API Result<DrivePath> drivePath(const std::vector<Wheel>& wheels);

CONSTRUE_DRIVE_API double openLength(double a, double d1, double d2);
CONSTRUE_DRIVE_API double beltLength(double a, double d1, double d2);
CONSTRUE_DRIVE_API Result<double> beltCentreDistance(double Lp, double d1, double d2);
CONSTRUE_DRIVE_API double chainLinks(double a, double t, int z1, int z2);
CONSTRUE_DRIVE_API Result<double> chainCentreDistance(double links, double t, int z1, int z2);
CONSTRUE_DRIVE_API int linksFor(double length, double t, bool even);

CONSTRUE_DRIVE_API Result<double> solveLength(const std::function<std::vector<Wheel>(double)>& wheels, double lo, double hi,
                                              double length);

CONSTRUE_DRIVE_API std::vector<Point2> rollersAlong(const DrivePath& path, double t, int count = 0);

struct Sag {
    double a = 0, f = 0, length = 0;
};
CONSTRUE_DRIVE_API Sag catenarySag(double span, double length);

struct VariatorSetting {
    double d1 = 0, d2 = 0;
};
CONSTRUE_DRIVE_API Result<VariatorSetting> variatorSetting(double a, double Lp, double i, double d1min, double d1max);

struct RopePath {
    std::vector<Seg> arcs, tangents;
    std::vector<double> wrap;
    double length = 0;
    CONSTRUE_DRIVE_API Loop segments() const;
};
CONSTRUE_DRIVE_API Result<RopePath> ropePath(const Point2& start, const std::vector<Wheel>& wheels, const Point2& end);
CONSTRUE_DRIVE_API int ropeMultiplicity(const std::vector<bool>& moving, bool startMoves, bool endMoves);

}
