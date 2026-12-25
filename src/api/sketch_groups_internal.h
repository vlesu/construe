// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/sketch_groups.h"
#include "doc/types.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "sketch/groups.h"

#include <map>
#include <string>

namespace construe::api {

std::map<std::string, sketch::GroupParam> groupParamsFromJson(const Json& params);
Json groupParamsToJson(const std::map<std::string, sketch::GroupParam>& params);
std::string offsetValueText(const std::string& text, double value, const expr::DocumentUnits& units, const expr::Env& env);
doc::Document migrateOffsetGroups(doc::Document d, bool* changed = nullptr);

}
