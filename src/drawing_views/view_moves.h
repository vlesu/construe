// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "drawing_views/view_edit.h"
#include "base_geom/math.h"
#include "doc/types.h"

#include <string>
#include <utility>
#include <vector>

namespace construe::drawing {

std::vector<std::string> dependentViews(const doc::Sheet& sheet, const std::string& viewId);

}
