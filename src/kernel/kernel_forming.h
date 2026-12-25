// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/cancel.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "kernel/history.h"
#include "kernel/kernel_export.h"
#include "kernel/kernel_fwd.h"
#include "kernel/shape.h"

#include <vector>

namespace construe::kernel {

inline constexpr int KERNEL_SILHOUETTE_GRID = 48;
inline constexpr double KERNEL_SILHOUETTE_TOL = 1e-9;
inline constexpr double KERNEL_SCALE_MIN = 0.5;
inline constexpr double KERNEL_SCALE_MAX = 2.0;

struct SilhouetteCurve {
    int face = 0;
    std::vector<Point3> points;
    bool closed = false;
};

class CONSTRUE_KERNEL_API KernelForming {
public:
    virtual Result<std::vector<SilhouetteCurve>> silhouette(const Shape& s, const Vec3& dir, const Cancel* cancel = nullptr) const = 0;
    virtual Result<OpResult> scale(const Shape& s, const Point3& center, const Vec3& factors, const Cancel* cancel = nullptr) const = 0;

protected:
    ~KernelForming() = default;
};

CONSTRUE_KERNEL_API const KernelForming* forming(const Kernel& k);

}
