// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_variables/api_variables_export.h"
#include "api_variables/variables_types.h"

#include "api/session_types.h"
#include "doc/types.h"

#include <optional>
#include <set>
#include <string>
#include <vector>

namespace construe::api {

class Session;

}

namespace construe::api_variables {

using namespace construe::api;

class CONSTRUE_API_VARIABLES_API Variables {
public:
    explicit Variables(Session& s);

    Status setUnits(const std::string& lengthUnit, const std::string& angleUnit);
    Result<std::string> addVariable(const std::string& name, const std::string& expression,
                                    const std::optional<std::string>& comment = std::nullopt, const std::string& type = "float",
                                    const std::vector<std::string>& values = {});
    Status updateVariable(const std::string& id, const std::optional<std::string>& name,
                          const std::optional<std::string>& expression,
                          const std::optional<std::optional<std::string>>& comment = std::nullopt);
    Status renameVariableEverywhere(const std::string& id, const std::string& name);
    Status deleteVariable(const std::string& id);
    Status deleteVariables(const std::vector<std::string>& ids);
    Status setVariableType(const std::string& id, const std::string& type, const std::vector<std::string>& values = {},
                           bool textValues = false);
    Status setVariableParams(const std::string& id, const std::vector<std::string>& params);
    Result<std::string> addVariantTable(const VariantTableDef& def);
    Status updateVariantTable(const std::string& id, const VariantTableDef& def);
    Status setActiveVariant(const std::string& id, const std::string& row);
    Status renameVariantRow(const std::string& id, const std::string& row, const std::string& name);
    Status deleteVariantTable(const std::string& id);
    Result<std::string> variantTableText(const std::string& id, char delimiter = ',') const;
    Result<ParsedVariantTable> parseVariantTableText(const std::string& text) const;
    Status setInstanceVariables(const std::string& id, const std::optional<std::vector<doc::InstanceVariantRow>>& variantRows,
                                const std::optional<std::vector<doc::InstanceOverride>>& overrides);
    Result<InstanceVariables> instanceVariables(const std::string& id) const;
    std::set<std::string> standardVariables(const doc::Instance& in) const;
    Result<ExpressionCheck> checkExpression(const std::string& text, std::optional<expr::Dim> expected) const;
    std::vector<ExpressionName> expressionNames() const;
    expr::DocumentUnits units() const;
    expr::VariableTable variableValues() const;
    int variableReferenceCount(const std::string& variableId) const;
    int variantTableReferenceCount(const std::string& tableId) const;

private:
    Session* s_;
};

CONSTRUE_API_VARIABLES_API Variables of(Session& s);
CONSTRUE_API_VARIABLES_API const Variables of(const Session& s);

}
