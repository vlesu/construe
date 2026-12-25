// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_library/thread_tolerance.h"

#include "regen/tables.h"

namespace construe::api_library {

bool threadToleranceValid(const std::string& t, bool internal) { return regen::threadToleranceValid(t, internal); }

const std::vector<std::string>& threadRecommendedTolerances(bool internal) { return regen::threadRecommendedTolerances(internal); }

std::optional<std::vector<std::string>> threadUnifiedClasses(const std::string& designation, bool internal) {
    return regen::threadUnifiedClasses(designation, internal);
}

std::string threadLabel(const std::string& designation, bool left) { return regen::threadLabel(designation, left); }

}
