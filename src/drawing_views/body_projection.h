// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/cancel.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "drawing_views/drawing_views_export.h"
#include "kernel/kernel_fwd.h"
#include "kernel/operation_params.h"
#include "kernel/projection.h"

#include <memory>
#include <vector>

namespace construe::drawing {

struct ViewFrame {
    double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
    double z0 = -1e300, z1 = 1e300;
    bool empty() const { return x1 < x0; }
};

CONSTRUE_DRAWING_VIEWS_API ViewFrame viewFrame(const BBox3& box, const kernel::Motion& m, const kernel::ViewDirection& view);
CONSTRUE_DRAWING_VIEWS_API std::vector<std::vector<int>> bodyScenes(const std::vector<ViewFrame>& frames);
CONSTRUE_DRAWING_VIEWS_API kernel::HlrProjection assembleProjection(const std::vector<std::shared_ptr<const kernel::HlrProjection>>& parts);
CONSTRUE_DRAWING_VIEWS_API Result<kernel::HlrProjection> projectByBodies(const kernel::Kernel& k, const std::vector<kernel::PlacedShape>& bodies,
                                                                        const kernel::ViewDirection& view, const kernel::HlrParams& params,
                                                                        const Cancel* cancel = nullptr);

}
