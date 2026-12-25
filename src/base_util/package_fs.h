// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_util/base_util_export.h"

#include "base_error/error.h"

#include <filesystem>
#include <string>

namespace construe {

CONSTRUE_BASE_UTIL_API bool badPackagePath(const std::string& p);

CONSTRUE_BASE_UTIL_API bool badPackageName(const std::string& name);

CONSTRUE_BASE_UTIL_API Status createPackageFolder(const std::filesystem::path& dir);

}
