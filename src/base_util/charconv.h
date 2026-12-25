// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_util/base_util_export.h"

#include <optional>
#include <string_view>
#include <system_error>

namespace construe {

struct ParseDoubleResult {
    const char* ptr;
    std::errc ec;
};

CONSTRUE_BASE_UTIL_API ParseDoubleResult parseDouble(const char* first, const char* last, double& value);
CONSTRUE_BASE_UTIL_API ParseDoubleResult parseDoubleStrtod(const char* first, const char* last, double& value);
CONSTRUE_BASE_UTIL_API std::optional<double> parseDoublePrefix(std::string_view s);

}
