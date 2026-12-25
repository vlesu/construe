// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_geom/math.h"
#include "kernel/kernel_export.h"
#include "kernel/kernel_fwd.h"
#include "kernel/shape.h"

#include <optional>

namespace construe::kernel {

struct RayHit {
    double t = 0;
    int face = -1;
    bool operator==(const RayHit&) const = default;
};

class CONSTRUE_KERNEL_API KernelRay {
public:
    virtual std::optional<RayHit> rayFirstHit(const Shape& s, const Point3& p, const Vec3& d, double tMin) const = 0;

protected:
    ~KernelRay() = default;
};

CONSTRUE_KERNEL_API const KernelRay* rays(const Kernel& k);

}
