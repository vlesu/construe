// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "doc/variants.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"

#include <optional>
#include <set>
#include <string>
#include <vector>

namespace construe::api {

struct ExpressionCheck {
    double value = 0;
    double valueInDocUnits = 0;
    expr::Dim dim;
};

struct VariantTableDef {
    std::optional<std::string> name;
    std::optional<std::vector<std::string>> columns;
    std::optional<std::vector<doc::VariantRow>> variants;
    std::optional<std::string> active;
};

struct ParsedVariantTable {
    std::vector<std::string> columns;
    std::vector<doc::VariantRow> variants;
};

struct InstanceVariables {
    std::string qualifier;
    std::vector<doc::Variable> variables;
    std::vector<doc::VariantTable> tables;
    std::vector<doc::InstanceVariantRow> variantRows;
    std::vector<doc::InstanceOverride> overrides;
    std::set<std::string> standard;
};

struct ExpressionName {
    enum class Kind { Variable, Function, Builtin };
    std::string name;
    Kind kind = Kind::Variable;
    std::vector<std::string> params;
};

}

namespace construe::api_variables {

using api::ExpressionCheck;
using api::ExpressionName;
using api::InstanceVariables;
using api::ParsedVariantTable;
using api::VariantTableDef;

}
