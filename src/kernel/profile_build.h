// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "kernel/kernel_export.h"
#include "kernel/profile.h"

#include <string>
#include <vector>

namespace construe::kernel {

CONSTRUE_KERNEL_API Profile polygonProfile(const Plane& pl, const std::vector<Point3>& pts, int firstId = 1,
                                       bool skipDegenerate = false);

}
