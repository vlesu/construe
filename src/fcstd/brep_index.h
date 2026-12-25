// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "fcstd/fcstd_export.h"

#include <optional>
#include <string>
#include <vector>

namespace construe::fcstd {

struct BrepIndex {
    int faces = 0;
    std::vector<int> edgeKernel;
};

CONSTRUE_FCSTD_API std::optional<BrepIndex> brepIndex(const std::string& text);

}
