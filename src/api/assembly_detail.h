// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/api_export.h"
#include "api/assembly_state_types.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "base_json/json.h"
#include "doc/model.h"
#include "library/package.h"
#include "regen/assembly_model.h"

#include <array>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace construe::api::assembly_detail {

CONSTRUE_API_API Result<std::vector<Json>> libraryCutDefs(const library::Package& p, const library::Cut& c, const std::string& size, const regen::Motion3& F0,
                                         const std::map<std::string, std::string>& formulas = {});

CONSTRUE_API_API std::optional<regen::Motion3> atPlaceMotion(const regen::Motion3& M, const Vec3& p, const Vec3& n);

CONSTRUE_API_API Placement placementOf(const regen::Motion3& m);

CONSTRUE_API_API bool samePlacement(const std::array<double, 3>& p1, const std::array<double, 4>& q1, const std::array<double, 3>& p2,
                   const std::array<double, 4>& q2);

CONSTRUE_API_API std::vector<doc::Section> sectionsOfDefs(const std::vector<Json>& defs, const std::string& top);

}
