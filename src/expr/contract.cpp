// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "expr/variables.h"

namespace construe::expr {

bool VariableEntry::isString() const {
    return (type == VarType::String || (type == VarType::List && textList)) && !function && !value.ok() &&
           value.error().code == "EXPR_TYPE";
}

bool VariableEntry::isFunction() const { return function != nullptr; }

}
