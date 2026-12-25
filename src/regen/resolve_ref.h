// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_json/json.h"
#include "doc/types.h"
#include "regen/refs.h"
#include "regen/state.h"

#include <optional>
#include <string>
#include <vector>

namespace construe::regen {

void dropRefCause(Error& e);

inline constexpr double NAMING_HINT_TOL = 1e-5;
inline constexpr double NAMING_GEO_TOL = 1e-6;
inline constexpr double NAMING_HINT_MAX_SCORE = 1.0;
inline constexpr double NAMING_HINT_MARGIN = 0.1;
inline constexpr double NAMING_HINT_ROUND = 1e-9;

bool regionContains(const sketch::Region& r, const Point2& p);

using RefHintScope = RefHintsScope;
const Json* currentRefHints();
const doc::Feature* currentRefFeature();

}
