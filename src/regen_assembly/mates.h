// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_json/json.h"
#include "doc/types.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "kernel/kernel_fwd.h"
#include "regen/assembly_model.h"
#include "regen_assembly/assembly_solve.h"

#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace construe::regen {

inline constexpr double MATE_TOL = 1e-6;

}
