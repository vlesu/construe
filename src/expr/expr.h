// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"

#include <memory>
#include <utility>

namespace construe::expr {

struct AstAccess {
    static Ast make(std::shared_ptr<const Node> root) {
        Ast a;
        a.root_ = std::move(root);
        return a;
    }
    static const Node* root(const Ast& a) { return a.root_.get(); }
};

}
