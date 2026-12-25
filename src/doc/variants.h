// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "doc/doc_export.h"

#include <optional>
#include <string>
#include <vector>

namespace construe::doc {

struct Variable {
    std::string id;
    std::string name;
    std::string type = "float";
    std::string expr;
    std::vector<std::string> values;
    std::optional<std::string> comment;
    bool textValues = false;
    std::vector<std::string> params;
};

struct VariantRow {
    std::string name;
    std::vector<std::string> values;
    bool operator==(const VariantRow&) const = default;
};
struct CONSTRUE_DOC_API VariantTable {
    std::string id;
    std::string name;
    std::vector<std::string> columns;
    std::vector<VariantRow> variants;
    std::string active;
    bool operator==(const VariantTable&) const = default;
    const VariantRow* row(const std::string& name) const;
};

struct InstanceVariantRow {
    std::string table;
    std::string row;
    std::string variable = {};
    bool operator==(const InstanceVariantRow&) const = default;
};
struct InstanceOverride {
    std::string variable;
    std::string expr;
    bool operator==(const InstanceOverride&) const = default;
};

}
