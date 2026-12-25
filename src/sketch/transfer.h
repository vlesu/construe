// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "sketch/sketch_export.h"

#include "sketch/data.h"

#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace construe::sketch {

struct ExtentStandIn {
    std::string line, from, to;
};

struct ExtentChange {
    EntityType type = EntityType::Line;
    bool closedToArc = false;
    std::optional<ExtentStandIn> standIn;
};

struct ConstraintTransfer {
    std::map<std::string, std::string> points;
    std::map<std::string, ExtentChange> curves;
};

CONSTRUE_SKETCH_API bool isExtentConstraint(const Constraint& c, const std::string& curve, const ExtentChange& change);

CONSTRUE_SKETCH_API std::vector<std::string> transferConstraints(SketchData& s, const ConstraintTransfer& t,
                                             const std::set<std::string>* scope = nullptr);

CONSTRUE_SKETCH_API std::vector<std::string> removeEntitiesWithConstraints(SketchData& s, const std::set<std::string>& gone);

}
