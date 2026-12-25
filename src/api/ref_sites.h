// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_json/json.h"
#include "doc/types.h"
#include "base_error/error.h"
#include "regen/names.h"
#include "kernel/history.h"
#include "kernel/kernel_fwd.h"
#include "kernel/shape.h"
#include "base_geom/math.h"
#include "regen/assembly_model.h"
#include "base_geom/approx.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "kernel/operation_params.h"
#include "kernel/projection.h"
#include "sheet/sheet_fwd.h"
#include "sketch/projection.h"
#include "sketch/result.h"
#include "regen/part_model.h"

#include <map>
#include <string>
#include <vector>

namespace construe::api::refsites {

struct NameSite {
    std::string stored, name;
    naming::EntityKind kind = naming::EntityKind::Face;
};

std::vector<NameSite> nameSites(const doc::Feature& f);

struct RegionSite {
    std::string sketch, region;
};
std::vector<RegionSite> regionSites(const doc::Feature& f);

void collectPaths(const Json& j, const std::string& at, const std::string& value, std::vector<std::string>& out);

std::map<std::string, regen::StatePtr> contextStates(const doc::Element& el, const regen::PartResult& r);

}
