// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "regen/assembly.h"
#include "base_geom/approx.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "base_json/json.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "kernel/operation_params.h"
#include "kernel/projection.h"
#include "kernel/shape.h"
#include "regen/naming.h"
#include "sheet/sheet_fwd.h"
#include "sketch/projection.h"
#include "sketch/result.h"
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <utility>
#include <vector>
#include "regen/part_model.h"

#include <string>

namespace construe::regen {

struct SheetHoleForm {
    std::string kind;
    double rTop = 0, depth = 0;
    std::string designation;
    double d = 0, pitch = 0;
};

inline constexpr double DRAWING_CUT_CHORD = 0.02;
inline constexpr double DRAWING_CUT_ANGLE = 0.2;

bool bodyIdLess(const std::string& a, const std::string& b);

}
