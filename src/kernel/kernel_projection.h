// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/cancel.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "kernel/kernel_export.h"
#include "kernel/kernel_fwd.h"
#include "kernel/projection.h"
#include "kernel/queries.h"
#include "kernel/shape.h"

#include <vector>

namespace construe::kernel {

class KernelProjection {
public:

    virtual Result<Curve2> projectEdge(const Shape& s, int logicalEdge, const Plane& plane, bool ellipses = false) const = 0;
    virtual Result<HlrProjection> hiddenLineProjection(const std::vector<PlacedShape>& items, const ViewDirection& view,
                                                       const HlrParams& params, const Cancel* cancel = nullptr) const = 0;
    virtual Result<SectionCut> sectionCut(const std::vector<PlacedShape>& items, const ViewDirection& view, const Point3& origin,
                                          const HlrParams& params, const Cancel* cancel = nullptr) const = 0;
    virtual Result<std::vector<Curve2>> planeSection(const Shape& s, const Plane& plane, bool splines = false) const = 0;

protected:
    ~KernelProjection() = default;
};

CONSTRUE_KERNEL_API const KernelProjection& projection(const Kernel& k);

}
