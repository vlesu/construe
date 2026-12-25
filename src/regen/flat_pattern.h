// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "regen/sheet_part.h"

#include "base_error/error.h"
#include "kernel/kernel_fwd.h"
#include "kernel/shape.h"
#include "regen/state.h"
#include "sheet/bodies.h"
#include "sheet/features.h"
#include "sheet/layouts.h"
#include "sheet/model.h"
#include "sheet/sheet_fwd.h"

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace construe::regen {

inline constexpr size_t FLAT_PROVIDER_CACHE = 16;

sheet::BooleanBases sheetBooleanBases(const std::string& F, std::vector<Error>& sink);

inline constexpr double SHEET_ROUND_LOOP_TOL = 1e-3;

}
