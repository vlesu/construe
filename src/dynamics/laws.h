// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "dynamics/dynamics.h"

#include <memory>

namespace construe::dynamics {

class CompiledLaw {
public:
    double at(double t, double q, double v) const;
    double q(double t) const { return at(t, 0, 0); }
    double d(double t) const;
    double dd(double t) const;

    Law law;
    std::shared_ptr<const expr::Ast> ast;
    expr::Dim dim;
    bool turn = false;
    double factor = 1;
    const expr::Env* env = nullptr;
    expr::AngleUnit angleUnit = expr::AngleUnit::deg;
};

Result<CompiledLaw> compileLaw(const Law& l, expr::Dim dim, bool turn, const expr::Env& env, expr::AngleUnit angleUnit);

}
