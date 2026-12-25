// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_util/base_util_export.h"

#include <string>

namespace construe {

CONSTRUE_BASE_UTIL_API std::string executableDirectory();
CONSTRUE_BASE_UTIL_API std::string assetDirectory(const std::string& exeDir, const std::string& sub, const std::string& fallback);

}
