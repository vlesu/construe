// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "kernel/history.h"
#include "kernel/kernel_export.h"

#include <vector>

namespace construe::kernel {

CONSTRUE_KERNEL_API void sortOrigins(std::vector<Origin>& v);

CONSTRUE_KERNEL_API History composeUnionFallbackHistory(const History& cut, const History& u, int targetFaces, int toolFaces);

}
