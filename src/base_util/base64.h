// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_util/base_util_export.h"

#include <optional>
#include <string>
#include <string_view>

namespace construe {

CONSTRUE_BASE_UTIL_API std::string base64Encode(std::string_view bytes);
CONSTRUE_BASE_UTIL_API std::optional<std::string> base64Decode(std::string_view text);

}
