// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/geometry_types.h"

#include <string>
#include <vector>

namespace construe::api {
class ThemeHost;
}

namespace construe::api_geometry {

using namespace construe::api;

Result<std::vector<MeasureItem>> measure(const ThemeHost& host, const std::vector<std::string>& refs, const StateRef& ref);
Result<SelectionResult> selectionCandidates(const ThemeHost& host, const std::string& input,
                                            const std::vector<std::string>& picks, const StateRef& ref,
                                            const SelectionFilter& filter);
Result<TangentChain> tangentChain(const ThemeHost& host, const std::string& edge, const StateRef& ref);

}
