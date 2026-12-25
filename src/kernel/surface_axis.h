// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include <optional>

#include "kernel/kernel_export.h"
#include "kernel/queries.h"

namespace construe::kernel {

struct AxisLine {
    Point3 point = Point3::Zero();
    Vec3 dir = Vec3::UnitZ();
};

CONSTRUE_KERNEL_API bool hasRevolutionAxis(const SurfaceInfo& s);

CONSTRUE_KERNEL_API std::optional<AxisLine> revolutionAxis(const SurfaceInfo& s);

CONSTRUE_KERNEL_API std::optional<AxisLine> circleAxis(const CurveInfo& c);

CONSTRUE_KERNEL_API const char* noAxisDetail(const SurfaceInfo& s);

}
