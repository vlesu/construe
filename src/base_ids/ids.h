// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_ids/base_ids_export.h"

#include <string_view>

namespace construe {

CONSTRUE_BASE_IDS_API bool isNumberedId(std::string_view id);

CONSTRUE_BASE_IDS_API bool isSegmentId(std::string_view id);

CONSTRUE_BASE_IDS_API int compareIds(std::string_view a, std::string_view b);

struct IdLess {
    bool operator()(std::string_view a, std::string_view b) const { return compareIds(a, b) < 0; }
};

}
