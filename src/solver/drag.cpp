// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "solver/algo.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>

namespace construe::solver {

namespace {

struct DragContext {
    const Problem& p;
    const Model& m;
    const Substitution& s;
    std::vector<int> unknowns;
    std::vector<int> eqs;
    std::vector<double> xStart;
    std::vector<DragTarget> targets;
    std::vector<double> rhoT;

    std::vector<double> apply(const Eigen::VectorXd& zt) const {
        std::vector<double> x = xStart;
        for (size_t c = 0; c < unknowns.size(); ++c)
            for (int q : s.members[unknowns[c]]) x[q] = zt[static_cast<Eigen::Index>(c)] * m.L + s.off[q];
        return x;
    }

    void hard(const Eigen::VectorXd& zt, Eigen::VectorXd& r, Eigen::MatrixXd& J) const {
        evalSystem(m, s, eqs, unknowns, apply(zt), r, &J);
    }

    void soft(const Eigen::VectorXd& zt, Eigen::VectorXd& sv, Eigen::MatrixXd& S) const {
        const std::vector<double> x = apply(zt);
        std::vector<int> rows;
        std::vector<double> vals;
        std::vector<int> params;
        for (size_t t = 0; t < targets.size(); ++t) {
            const DragTarget& tg = targets[t];
            const ModelEntity& e = m.entities.at(tg.entity);
            if (tg.kind == DragTarget::Kind::Point) {
                vals.push_back((x[e.px] - tg.x) / m.L);
                params.push_back(e.px);
                vals.push_back((x[e.py] - tg.y) / m.L);
                params.push_back(e.py);
            } else {
                vals.push_back((x[e.pr] - rhoT[t]) / m.L);
                params.push_back(e.pr);
            }
        }
        const Eigen::Index k = static_cast<Eigen::Index>(vals.size());
        sv.resize(k);
        S.setZero(k, static_cast<Eigen::Index>(unknowns.size()));
        std::vector<int> col(s.rootParam.size(), -1);
        for (size_t c = 0; c < unknowns.size(); ++c) col[unknowns[c]] = static_cast<int>(c);
        for (Eigen::Index i = 0; i < k; ++i) {
            sv[i] = vals[static_cast<size_t>(i)];
            const int u = s.unk[params[static_cast<size_t>(i)]];
            if (u >= 0 && col[u] >= 0) S(i, col[u]) = 1.0;
        }
    }

    bool correct(Eigen::VectorXd& z, int maxSteps, int& iterations) const {
        Eigen::VectorXd r;
        Eigen::MatrixXd J;
        for (int k = 0;; ++k) {
            hard(z, r, J);
            if (r.size() == 0 || r.lpNorm<Eigen::Infinity>() <= TOL_CONV) return true;
            if (k >= maxSteps) return false;
            const Eigen::VectorXd zNew = z + minNormStep(J, r);
            ++iterations;
            if (!guardsAccept(m, p, apply(z), apply(zNew))) return false;
            z = zNew;
        }
    }
};

}

double dragLength(const Problem& p, const std::vector<DragTarget>& targets) {
    double L = computeL(p);
    double minx = std::numeric_limits<double>::infinity(), miny = minx, maxx = -minx, maxy = -minx;
    auto add = [&](double x, double y) {
        minx = std::min(minx, x), maxx = std::max(maxx, x);
        miny = std::min(miny, y), maxy = std::max(maxy, y);
    };
    const auto& ents = p.entities();
    for (const auto& [id, e] : ents) {
        if (e.kind == EntityKind::Point) add(e.x, e.y);
        if (e.kind == EntityKind::Circle) {
            const auto& c = ents.at(e.center);
            add(c.x + e.r, c.y), add(c.x - e.r, c.y), add(c.x, c.y + e.r), add(c.x, c.y - e.r);
        }
        if (isEllipseKind(e.kind)) {
            const auto& c = ents.at(e.center);
            const double mr = std::max(std::hypot(e.ux, e.uy), e.b);
            add(c.x + mr, c.y), add(c.x - mr, c.y), add(c.x, c.y + mr), add(c.x, c.y - mr);
        }
    }
    for (const DragTarget& t : targets) {
        if (t.kind == DragTarget::Kind::Point) {
            add(t.x, t.y);
        } else {
            const auto& circle = ents.at(t.entity);
            const auto& c = ents.at(circle.center);
            const double rho = std::hypot(t.x - c.x, t.y - c.y);
            add(c.x + rho, c.y), add(c.x - rho, c.y), add(c.x, c.y + rho), add(c.x, c.y - rho);
        }
    }
    if (minx <= maxx) L = std::max(L, std::hypot(maxx - minx, maxy - miny));
    return L;
}

Result<DragResult> Problem::drag(const std::vector<DragTarget>& targets, const CancelToken* cancel) {
    if (targets.empty()) return Error("SOLVER_INVALID_VALUE").with("name", std::string("targets"));
    std::set<EntityId> seen;
    for (const DragTarget& t : targets) {
        auto it = entities_.find(t.entity);
        if (it == entities_.end())
            return Error("SOLVER_UNKNOWN_ENTITY").with("id", static_cast<double>(t.entity));
        if (!seen.insert(t.entity).second)
            return Error("SOLVER_INVALID_VALUE").with("id", static_cast<double>(t.entity)).with("name", std::string("targets"));
        if (!std::isfinite(t.x) || std::abs(t.x) > COORD_MAX)
            return Error("SOLVER_INVALID_VALUE").with("id", static_cast<double>(t.entity)).with("name", std::string("x"));
        if (!std::isfinite(t.y) || std::abs(t.y) > COORD_MAX)
            return Error("SOLVER_INVALID_VALUE").with("id", static_cast<double>(t.entity)).with("name", std::string("y"));
        if (t.kind == DragTarget::Kind::Point && it->second.kind != EntityKind::Point)
            return Error("SOLVER_WRONG_KIND").with("id", static_cast<double>(t.entity)).with("expected", std::string("Point"));
        if (t.kind == DragTarget::Kind::Radius && it->second.kind != EntityKind::Circle)
            return Error("SOLVER_WRONG_KIND").with("id", static_cast<double>(t.entity)).with("expected", std::string("Circle"));
    }

    const double dragL = dragLength(*this, targets);
    const Model mAll = buildModel(*this, nullptr, dragL);
    const bool ineq = hasInequality(mAll);
    std::vector<int> equal;
    for (size_t i = 0; i < mAll.equations.size(); ++i)
        if (!mAll.equations[i].ineq) equal.push_back(static_cast<int>(i));
    const Model m = ineq ? subsetModel(mAll, equal) : mAll;
    std::vector<int> E(m.equations.size());
    for (size_t i = 0; i < E.size(); ++i) E[i] = static_cast<int>(i);

    std::vector<int> dragParams;
    for (const DragTarget& t : targets) {
        const ModelEntity& e = m.entities.at(t.entity);
        if (t.kind == DragTarget::Kind::Point) {
            dragParams.push_back(e.px);
            dragParams.push_back(e.py);
        } else {
            dragParams.push_back(e.pr);
        }
    }
    const Substitution s = substitute(m, E, m.x0, dragParams);
    const std::vector<Component> comps = components(m, s);

    std::set<int> targetUnk;
    for (int p : dragParams)
        if (s.unk[p] >= 0) targetUnk.insert(s.unk[p]);
    std::set<int> activeUnk;
    std::vector<int> activeEqs;
    for (const Component& c : comps) {
        bool active = false;
        for (int u : c.unknowns) active = active || targetUnk.count(u);
        if (!active) continue;
        activeUnk.insert(c.unknowns.begin(), c.unknowns.end());
        activeEqs.insert(activeEqs.end(), c.eqs.begin(), c.eqs.end());
    }
    activeUnk.insert(targetUnk.begin(), targetUnk.end());
    std::sort(activeEqs.begin(), activeEqs.end());

    DragContext ctx{*this, m, s, std::vector<int>(activeUnk.begin(), activeUnk.end()), activeEqs, m.x0, targets, {}};
    ctx.rhoT.assign(targets.size(), 0.0);
    for (size_t t = 0; t < targets.size(); ++t) {
        if (targets[t].kind != DragTarget::Kind::Radius) continue;
        const ModelEntity& e = m.entities.at(targets[t].entity);
        auto [ox, oy] = m.pointParams(e.center);
        ctx.rhoT[t] = std::hypot(targets[t].x - m.x0[ox], targets[t].y - m.x0[oy]);
    }

    DragResult res;
    const Eigen::Index n = static_cast<Eigen::Index>(ctx.unknowns.size());
    Eigen::VectorXd z(n);
    for (Eigen::Index c = 0; c < n; ++c) z[c] = s.z0[ctx.unknowns[static_cast<size_t>(c)]] / m.L;

    if (!ctx.correct(z, DRAG_INIT_CORR, res.iterations)) {
        res.status = DragStatus::Failed;
        res.maxResidual = maxResidual(m, E, m.x0);
        return res;
    }

    Eigen::VectorXd r, sv, sNew;
    Eigen::MatrixXd J, S, Snew;
    for (int k = 1; k <= DRAG_MAX_OUTER && n > 0; ++k) {
        if (isCancelled(cancel)) {
            res.status = DragStatus::Cancelled;
            return res;
        }
        ++res.iterations;
        ctx.hard(z, r, J);
        ctx.soft(z, sv, S);
        Eigen::VectorXd hp = Eigen::VectorXd::Zero(n);
        Eigen::MatrixXd N = Eigen::MatrixXd::Identity(n, n);
        if (r.size() > 0) {
            hp = minNormStep(J, r);
            const OrrqrResult q = orrqr(J.transpose());
            N = q.Z;
        }
        Eigen::VectorXd h = hp;
        if (N.cols() > 0) {
            const Eigen::VectorXd y = -minNormSolve(S * N, sv + S * hp);
            h += N * y;
        }
        if (h.norm() > DRAG_STEP_CAP) h *= DRAG_STEP_CAP / h.norm();
        const double slope = 2.0 * sv.dot(S * h);
        if (slope >= 0) break;
        bool accepted = false;
        double t = 1.0, tAccepted = 0.0;
        auto candidate = [&](double tt, Eigen::VectorXd& zc, double& err) {
            zc = z + tt * h;
            if (!guardsAccept(m, *this, ctx.apply(z), ctx.apply(zc))) return false;
            if (!ctx.correct(zc, DRAG_MAX_CORR, res.iterations)) return false;
            ctx.soft(zc, sNew, Snew);
            err = sNew.squaredNorm();
            return err <= sv.squaredNorm() + DRAG_ARMIJO * tt * slope;
        };
        for (int b = 0; b < DRAG_BACKTRACK; ++b, t *= 0.5) {
            Eigen::VectorXd z1;
            double e1 = 0;
            if (!candidate(t, z1, e1)) continue;
            if (b == 0) {
                Eigen::VectorXd zh;
                double eh = 0;
                if (candidate(0.5, zh, eh) && eh < e1) {
                    z1 = zh;
                    t = 0.5;
                }
            }
            z = z1;
            accepted = true;
            tAccepted = t;
            break;
        }
        if (!accepted) break;
        ctx.soft(z, sv, S);
        if (sv.lpNorm<Eigen::Infinity>() <= TOL_REACH || (tAccepted * h).norm() <= DRAG_EPS_STEP) break;
    }

    ctx.soft(z, sv, S);
    const std::vector<double> x = ctx.apply(z);
    for (size_t p = 0; p < m.keys.size(); ++p) setParamValue(m.keys[p], x[p]);
    res.targetDistance = sv.size() ? sv.lpNorm<Eigen::Infinity>() : 0.0;
    res.status = res.targetDistance <= TOL_REACH ? DragStatus::Reached : DragStatus::Constrained;
    res.maxResidual = maxResidual(m, E, x);
    if (ineq) {
        bool violated = false;
        for (const Equation& q : mAll.equations) violated = violated || (q.ineq && q.residual(x, mAll.L) < -INEQ_TOL);
        if (violated) {
            const Model mb = buildModel(*this, nullptr, dragL);
            std::vector<int> all(mb.equations.size());
            for (size_t i = 0; i < all.size(); ++i) all[i] = static_cast<int>(i);
            const ActiveResult ar = solveActive(*this, mb, all, mb.x0, cancel);
            if (ar.core.cancelled) {
                for (size_t p = 0; p < m.keys.size(); ++p) setParamValue(m.keys[p], m.x0[p]);
                res.status = DragStatus::Cancelled;
                return res;
            }
            if (ar.core.converged) {
                for (size_t p = 0; p < mb.keys.size(); ++p) setParamValue(mb.keys[p], ar.core.x1[p]);
                res.status = DragStatus::Constrained;
                res.maxResidual = maxResidual(mb, ar.active, ar.core.x1);
            }
        }
    }
    return res;
}

}
