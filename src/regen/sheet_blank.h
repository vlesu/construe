// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "regen/sheet_part.h"

#include "base_error/error.h"
#include "base_json/json.h"
#include "sheet/bodies.h"
#include "sheet/features.h"
#include "sheet/layouts.h"
#include "sheet/model.h"
#include "sheet/sheet_fwd.h"

#include <optional>
#include <vector>

namespace construe::regen {

Result<sheet::Model> blankFromJson(const Json& j);
Json opsToJson(const std::vector<sheet::PieceOp>& ops);
std::optional<std::vector<sheet::PieceOp>> opsFromJson(const Json& j);

}
