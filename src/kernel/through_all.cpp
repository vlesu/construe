// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "kernel/algorithms.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_measure.h"
#include "kernel/shape.h"
#include "kernel/tolerances.h"

#include <algorithm>
#include <array>

namespace construe::kernel {

double throughAllDepth(const Kernel& k, const Shape& bounds, const Point3& origin, const Vec3& direction) {
    const BBox3 b = kernel::measure(k).bbox(bounds);
    const Vec3 d = direction.normalized();
    double maxS = 0;
    for (int i = 0; i < 8; ++i) {
        const Point3 c((i & 1) ? b.max().x() : b.min().x(), (i & 2) ? b.max().y() : b.min().y(),
                       (i & 4) ? b.max().z() : b.min().z());
        maxS = std::max(maxS, (c - origin).dot(d));
    }
    const double margin = std::max(KERNEL_THROUGH_ALL_MARGIN_ABS, KERNEL_THROUGH_ALL_MARGIN_REL * (b.max() - b.min()).norm());
    return maxS + margin;
}

}
