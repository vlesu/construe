// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_library/api_library_export.h"

#include <optional>
#include <string>
#include <vector>

namespace construe::api_library {

CONSTRUE_API_LIBRARY_API bool threadToleranceValid(const std::string& t, bool internal);
CONSTRUE_API_LIBRARY_API const std::vector<std::string>& threadRecommendedTolerances(bool internal);
CONSTRUE_API_LIBRARY_API std::optional<std::vector<std::string>> threadUnifiedClasses(const std::string& designation, bool internal);
CONSTRUE_API_LIBRARY_API std::string threadLabel(const std::string& designation, bool left);

}

namespace construe::api {

using api_library::threadLabel;
using api_library::threadRecommendedTolerances;
using api_library::threadToleranceValid;
using api_library::threadUnifiedClasses;

}
