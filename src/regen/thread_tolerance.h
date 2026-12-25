// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "regen/tables.h"

#include <optional>
#include <string>
#include <vector>

namespace construe::regen {

std::optional<std::string> threadToleranceProblem(const std::string& designation, bool metric, const std::string& t, bool internal);

}
