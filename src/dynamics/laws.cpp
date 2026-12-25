// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "dynamics/laws.h"

#include <algorithm>
#include <cmath>

namespace construe::dynamics {

namespace {

double siFactor(expr::Dim d) { return std::pow(1e-3, d.L); }

constexpr double DIFF_STEP = 1e-5;

}

double CompiledLaw::at(double t, double qv, double v) const {
    switch (law.kind) {
        case Law::Kind::Constant: return law.value;
        case Law::Kind::Table: {
            const auto& p = law.table;
            if (p.empty()) return 0;
            if (t <= p.front().first) return p.front().second;
            if (t >= p.back().first) return p.back().second;
            const auto it = std::upper_bound(p.begin(), p.end(), t, [](double x, const std::pair<double, double>& a) { return x < a.first; });
            const auto& b = *it;
            const auto& a = *(it - 1);
            return a.second + (b.second - a.second) * (t - a.first) / (b.first - a.first);
        }
        case Law::Kind::Function: return law.function ? law.function(t) : 0.0;
        case Law::Kind::Expression: break;
    }
    const std::map<std::string, expr::Quantity> locals = {
        {"t", {t, expr::TIME}},
        {"q", turn ? expr::Quantity{qv, expr::ANGLE} : expr::Quantity{qv * 1e3, expr::LENGTH}},
        {"v", turn ? expr::Quantity{v, expr::Dim{0, 1, 0, -1}} : expr::Quantity{v * 1e3, expr::Dim{1, 0, 0, -1}}}};
    const auto r = expr::evaluateWithLocals(*ast, *env, locals, angleUnit);
    return r ? r->value * factor : 0.0;
}

double CompiledLaw::d(double t) const {
    if (law.kind == Law::Kind::Constant) return 0;
    const double h = DIFF_STEP;
    return (at(t + h, 0, 0) - at(t - h, 0, 0)) / (2 * h);
}

double CompiledLaw::dd(double t) const {
    if (law.kind != Law::Kind::Expression && law.kind != Law::Kind::Function) return 0;
    const double h = 1e2 * DIFF_STEP;
    return (at(t + h, 0, 0) - 2 * at(t, 0, 0) + at(t - h, 0, 0)) / (h * h);
}

Result<CompiledLaw> compileLaw(const Law& l, expr::Dim dim, bool turn, const expr::Env& env, expr::AngleUnit angleUnit) {
    CompiledLaw c;
    c.law = l;
    c.dim = dim;
    c.turn = turn;
    c.env = &env;
    c.angleUnit = angleUnit;
    c.factor = siFactor(dim);
    if (l.kind == Law::Kind::Table)
        for (size_t i = 1; i < l.table.size(); ++i)
            if (!(l.table[i].first > l.table[i - 1].first)) return Error("EXPR_DOMAIN").with("detail", std::string("table"));
    if (l.kind != Law::Kind::Expression) return c;
    auto ast = expr::parse(l.expression);
    if (!ast) return ast.error();
    c.ast = std::make_shared<const expr::Ast>(std::move(*ast));
    const std::map<std::string, expr::Quantity> locals = {
        {"t", {0, expr::TIME}},
        {"q", turn ? expr::Quantity{0, expr::ANGLE} : expr::Quantity{0, expr::LENGTH}},
        {"v", turn ? expr::Quantity{0, expr::Dim{0, 1, 0, -1}} : expr::Quantity{0, expr::Dim{1, 0, 0, -1}}}};
    auto r = expr::evaluateWithLocals(*c.ast, env, locals, angleUnit);
    if (!r && r.error().code != "EXPR_DOMAIN" && r.error().code != "EXPR_DIV_ZERO") return r.error();
    if (r && !(r->dim == dim) && !(dim == expr::DIMLESS && r->dim.dimensionless()))
        return Error("EXPR_DIMENSION").with("expected", expr::dimToString(dim)).with("actual", expr::dimToString(r->dim));
    return c;
}

}
