// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen_assembly/mate_detail.h"
#include "regen_assembly/motion.h"

#include <Eigen/Dense>
#include <Eigen/Geometry>

#include <algorithm>
#include <array>
#include <cmath>

namespace construe::regen {

using namespace mate_detail;

namespace {

double valueAndGradient(const std::function<D(const D*)>& f, const std::vector<int>& params, const std::vector<double>& x, std::vector<double>& g) {
    std::array<D, N> a;
    for (size_t i = 0; i < params.size(); ++i) {
        a[i] = D(x[size_t(params[i])]);
        a[i].d[i] = 1;
    }
    const D r = f(a.data());
    g.assign(params.size(), 0.0);
    for (size_t i = 0; i < params.size(); ++i) g[i] = r.d[i];
    return r.v;
}

double rate(const std::function<D(const D*)>& f, const std::vector<int>& params, const std::vector<double>& x, const std::vector<double>& xi) {
    std::vector<double> g;
    valueAndGradient(f, params, x, g);
    double s = 0;
    for (size_t i = 0; i < params.size(); ++i) s += g[i] * xi[size_t(params[i])];
    return s;
}

}

ConstraintSystem constraintSystem(const kernel::Kernel& k, const doc::Element& asmEl, const expr::VariableTable& vars, const expr::DocumentUnits& units,
                                  const AssemblyState& st0, const std::map<std::string, BodyTwist>& twists, const std::map<std::string, Motion3>& at) {
    ConstraintSystem out;
    AssemblyState st = st0;
    std::map<std::string, double> residuals;
    const MateSolveOptions opts;
    const std::function<void(MateSystem&)> inspect = [&](MateSystem& S) {
        auto sys = S.sys;
        const size_t P = sys.x0.size();
        for (const auto& u : S.unk) {
            if (!u.free) continue;
            const auto a = at.find(u.path);
            if (a == at.end()) continue;
            const Eigen::AngleAxisd aa(Eigen::Matrix3d(a->second.R * u.base.R.transpose()));
            const Vec3 rv = aa.axis() * aa.angle();
            for (int i = 0; i < 3; ++i) {
                sys.x0[size_t(u.first + i)] = a->second.t[i];
                sys.x0[size_t(u.first + 3 + i)] = S.L * rv[i];
            }
        }
        out.L = S.L;
        std::vector<int> col(P, -1);
        std::vector<double> scale(P, 1.0);
        std::vector<double> xi(P, 0.0);
        int c = 0;
        for (const auto& u : S.unk) {
            if (!u.free) continue;
            out.bodies.push_back(u.path);
            const auto tw = twists.find(u.path);
            for (int i = 0; i < 6; ++i) {
                const size_t p = size_t(u.first + i);
                col[p] = c + i;
                scale[p] = i < 3 ? 1.0 : S.L;
                if (tw != twists.end()) xi[p] = i < 3 ? tw->second.v[i] : S.L * tw->second.w[i - 3];
            }
            c += 6;
        }
        const int nb = c;
        for (size_t p = 0; p < P; ++p)
            if (col[p] < 0) col[p] = c++;
        out.extra = c - nb;
        std::vector<const MateEquations::Eq*> eqs;
        for (const auto& eq : sys.equations)
            if (!eq.ineq) eqs.push_back(&eq);
        const int m = int(eqs.size());
        Eigen::MatrixXd G = Eigen::MatrixXd::Zero(m, Eigen::Index(P));
        std::vector<double> resid(static_cast<size_t>(m), 0.0);
        for (int i = 0; i < m; ++i) {
            const auto& eq = *eqs[size_t(i)];
            std::vector<double> x(eq.params.size()), g(eq.params.size());
            for (size_t j = 0; j < eq.params.size(); ++j) x[j] = sys.x0[size_t(eq.params[j])];
            resid[size_t(i)] = eq.fn->value(x.data());
            eq.fn->gradient(x.data(), g.data());
            for (size_t j = 0; j < eq.params.size(); ++j) G(i, eq.params[j]) += g[j];
        }
        if (out.extra > 0 && m > 0) {
            Eigen::MatrixXd Ga(m, out.extra);
            Eigen::VectorXd rhs = Eigen::VectorXd::Zero(m);
            for (size_t p = 0; p < P; ++p) {
                if (col[p] >= nb) Ga.col(col[p] - nb) = G.col(Eigen::Index(p));
                else rhs -= G.col(Eigen::Index(p)) * xi[p];
            }
            const Eigen::VectorXd va = Ga.completeOrthogonalDecomposition().solve(rhs);
            for (size_t p = 0; p < P; ++p)
                if (col[p] >= nb) xi[p] = va[col[p] - nb];
        }
        for (size_t p = 0; p < P; ++p)
            if (col[p] >= nb) out.extraRate.resize(size_t(out.extra)), out.extraRate[size_t(col[p] - nb)] = xi[p];
        double speed = 0;
        for (double v : xi) speed = std::max(speed, std::abs(v));
        const double h = speed > 0 ? 1e-4 * S.L / speed : 0;
        std::vector<double> xp = sys.x0, xm = sys.x0;
        for (size_t p = 0; p < P; ++p) xp[p] += h * xi[p], xm[p] -= h * xi[p];
        auto gammaOf = [&](const std::function<D(const D*)>& f, const std::vector<int>& params) {
            return h > 0 ? -(rate(f, params, xp, xi) - rate(f, params, xm, xi)) / (2 * h) : 0.0;
        };
        const int ncol = c;
        for (int i = 0; i < m; ++i) {
            const auto& eq = *eqs[size_t(i)];
            const RM& r = S.rms[size_t(eq.owner - 1)];
            ConstraintSystem::Row row;
            row.mate = r.orig ? r.orig->id() : r.m->id();
            row.residual = resid[size_t(i)];
            row.J.assign(size_t(ncol), 0.0);
            for (size_t p = 0; p < P; ++p) row.J[size_t(col[p])] += G(i, Eigen::Index(p)) * scale[p];
            const auto fn = eq.fn;
            row.gamma = gammaOf([fn](const D* a) { return fn->f(a); }, eq.params);
            out.rows.push_back(std::move(row));
        }
        for (const auto& r : S.rms) {
            const doc::Mate& dm = r.orig ? *r.orig : *r.m;
            for (const auto& [name, cf] : r.coords) {
                ConstraintSystem::Coordinate co;
                co.mate = dm.id();
                co.name = name;
                co.turn = !cf.length;
                const CoordFn cc = cf;
                const std::function<D(const D*)> f = [cc](const D* a) { return continuous(cc, a); };
                std::vector<double> g;
                co.value = valueAndGradient(f, cf.params, sys.x0, g);
                co.J.assign(size_t(ncol), 0.0);
                for (size_t j = 0; j < cf.params.size(); ++j) {
                    const size_t p = size_t(cf.params[j]);
                    co.J[size_t(col[p])] += g[j] * scale[p];
                    co.rate += g[j] * xi[p];
                }
                co.gamma = gammaOf(f, cf.params);
                if (const auto l = r.limits.find(name); l != r.limits.end()) co.lo = l->second.lo, co.hi = l->second.hi;
                out.coordinates.push_back(std::move(co));
            }
        }
    };
    solveMatesInspect(k, asmEl, vars, units, st, std::nullopt, &residuals, opts, &inspect);
    std::vector<std::string> loose;
    for (const auto& e : st0.instances)
        if (e.depth == 0 && !e.fixed && !e.suppressed && !e.error &&
            std::find(out.bodies.begin(), out.bodies.end(), e.path) == out.bodies.end())
            loose.push_back(e.path);
    if (!loose.empty()) {
        const size_t at = out.bodies.size() * 6, add = loose.size() * 6;
        auto widen = [&](std::vector<double>& J) {
            if (J.empty()) return;
            J.insert(J.begin() + std::ptrdiff_t(at), add, 0.0);
        };
        for (auto& r : out.rows) widen(r.J);
        for (auto& c : out.coordinates) widen(c.J);
        out.bodies.insert(out.bodies.end(), loose.begin(), loose.end());
    }
    return out;
}

}
