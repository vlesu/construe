// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/api_export.h"
#include "base_error/error.h"
#include "base_json/json.h"
#include "doc/types.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "sketch/groups.h"

#include <functional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace construe::api {

using Json = construe::Json;
using Allocate = std::function<std::string(bool entity)>;

CONSTRUE_API_API Result<std::vector<sketch::GroupItem>> generateGroup(
    const sketch::SketchData& s, const std::string& type, const std::vector<std::string>& sources, const Json& params,
    const expr::DocumentUnits& units, const expr::Env& env, const std::string& selfId, const sketch::Group* old);
CONSTRUE_API_API Result<sketch::SketchData> rebuildGroup(
    const sketch::SketchData& s, const std::string& groupId, const std::string& type,
    const std::vector<std::string>& sources, const Json& params, const expr::DocumentUnits& units, const expr::Env& env,
    const Allocate& allocate);
CONSTRUE_API_API sketch::SketchData reconcileGroups(sketch::SketchData s, const expr::DocumentUnits& units,
                                                    const expr::Env& env, const Allocate& allocate,
                                                    const std::set<std::string>& retyped = {});
CONSTRUE_API_API doc::Document rebuildVariableGroups(doc::Document d);
CONSTRUE_API_API std::pair<sketch::SketchData, std::vector<std::string>> deleteGroupsOf(
    sketch::SketchData s, const std::vector<std::string>& ids);

}
