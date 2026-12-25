// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_util/base_util_export.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

namespace construe {

CONSTRUE_BASE_UTIL_API std::string trim(const std::string& s, std::string_view chars);
CONSTRUE_BASE_UTIL_API std::string trim(const std::string& s);

CONSTRUE_BASE_UTIL_API std::pair<int, int> lineColumn(const std::string& text, size_t pos);

CONSTRUE_BASE_UTIL_API size_t codePointCount(std::string_view s);

CONSTRUE_BASE_UTIL_API void appendUtf8(std::string& out, std::uint64_t cp);
CONSTRUE_BASE_UTIL_API std::string utf8Of(std::uint64_t cp);

}
