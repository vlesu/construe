// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "io_sheet/vector_file.h"

#include <Eigen/Core>

namespace construe::exchange::vec {

struct Affine {
    Eigen::Matrix2d A = Eigen::Matrix2d::Identity();
    Point2 t = Point2::Zero();
    Point2 apply(const Point2& p) const { return A * p + t; }
    Affine then(const Affine& next) const { return {next.A * A, next.A * t + next.t}; }
};
Affine translate(double x, double y);
Affine scale(double sx, double sy);
Affine rotate(double rad);

bool transform(VectorCurve& c, const Affine& m);

double norm2pi(double a);

}
