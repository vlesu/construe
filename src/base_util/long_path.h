// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_util/base_util_export.h"

#include "base_error/error.h"

#include <cstddef>
#include <optional>
#include <string>

namespace construe {

CONSTRUE_BASE_UTIL_API std::size_t shortPathLimit();

CONSTRUE_BASE_UTIL_API bool longPathsSupported();

CONSTRUE_BASE_UTIL_API std::optional<Error> pathTooLong(const std::string& path, std::size_t extra = 0);

namespace detail {
CONSTRUE_BASE_UTIL_API void setLongPathsOverride(int value);
}

}
