// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "solver/algo.h"

#include <algorithm>
#include <set>

namespace construe::solver {

bool hasInequality(const Model& m) {
    return std::any_of(m.equations.begin(), m.equations.end(), [](const Equation& q) { return q.ineq; });
}

Model subsetModel(const Model& m, const std::vector<int>& eqs) {
    Model out = m;
    out.equations.clear();
    out.origin.clear();
    for (int e : eqs) {
        out.equations.push_back(m.equations[size_t(e)]);
        out.origin.push_back(m.origin.empty() ? e : m.origin[size_t(e)]);
    }
    return out;
}

Model bindingModel(const Model& m, const std::vector<double>& x) {
    if (!hasInequality(m)) return m;
    std::vector<int> eqs;
    for (size_t i = 0; i < m.equations.size(); ++i) {
        const Equation& q = m.equations[i];
        if (!q.ineq || (!x.empty() && q.residual(x, m.L) < -INEQ_TOL)) eqs.push_back(static_cast<int>(i));
    }
    return subsetModel(m, eqs);
}

ActiveResult solveActive(const Problem& p, const Model& m, const std::vector<int>& eqs, const std::vector<double>& x0,
                         const CancelToken* cancel, bool allowHomotopy, bool limitMove) {
    std::vector<int> equal, ineqs;
    for (int e : eqs) (m.equations[size_t(e)].ineq ? ineqs : equal).push_back(e);
    std::set<int> active;
    auto solveWith = [&](const std::set<int>& act, std::vector<int>& used) {
        used = equal;
        used.insert(used.end(), act.begin(), act.end());
        std::sort(used.begin(), used.end());
        if (used.empty()) {
            CoreResult c;
            c.converged = true;
            c.x1 = x0;
            c.xBest = x0;
            return c;
        }
        return solveCore(p, m, used, x0, cancel, allowHomotopy, limitMove);
    };
    auto g = [&](int e, const std::vector<double>& x) { return m.equations[size_t(e)].residual(x, m.L); };
    ActiveResult out;
    const int passes = INEQ_MAX_PASSES * (int(ineqs.size()) + 1);
    for (int pass = 0; pass < passes; ++pass) {
        std::vector<int> used;
        CoreResult core = solveWith(active, used);
        out.core = core;
        out.active = used;
        if (core.cancelled || ineqs.empty()) return out;
        if (!core.converged) {
            bool dropped = false;
            for (int a : std::vector<int>(active.begin(), active.end())) {
                std::set<int> without = active;
                without.erase(a);
                std::vector<int> u2;
                const CoreResult c2 = solveWith(without, u2);
                if (c2.cancelled) {
                    out.core = c2;
                    return out;
                }
                if (c2.converged && g(a, c2.x1) >= -INEQ_TOL) {
                    active = std::move(without);
                    dropped = true;
                    break;
                }
            }
            if (!dropped) return out;
            continue;
        }
        int worst = -1;
        double gw = -INEQ_TOL;
        for (int e : ineqs)
            if (!active.count(e)) {
                const double v = g(e, core.x1);
                if (v < gw) gw = v, worst = e;
            }
        if (worst >= 0) {
            active.insert(worst);
            continue;
        }
        bool released = false;
        for (int a : std::vector<int>(active.begin(), active.end())) {
            std::set<int> without = active;
            without.erase(a);
            std::vector<int> u2;
            const CoreResult c2 = solveWith(without, u2);
            if (c2.cancelled) {
                out.core = c2;
                return out;
            }
            if (c2.converged && g(a, c2.x1) > INEQ_TOL) {
                active = std::move(without);
                released = true;
                break;
            }
        }
        if (!released) return out;
    }
    return out;
}

}
