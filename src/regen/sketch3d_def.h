// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_json/json.h"
#include "sketch/sketch3d.h"

#include <optional>
#include <string>

namespace construe::regen {

std::optional<sketch3d::ConstraintType> sketch3dConstraintType(const std::string& name);
const char* sketch3dConstraintName(sketch3d::ConstraintType t);
sketch3d::Data sketch3dData(const Json& def);

}
