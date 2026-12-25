// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen_assembly/mate_detail.h"

#include <Eigen/Dense>

#include <algorithm>

namespace construe::regen::mate_detail {

solver::EquationsResult pullSolve(MateSystem& S, const MatePull& pull) {
    auto& unk = S.unk;
    const auto& unkOf = S.unkOf;
    const auto& rms = S.rms;
    const auto& sys = S.sys;
    const double L = S.L;
    const MateSystem* sp = &S;
    auto worldPrim = [sp](const Ref& r, int ui, const D* x, int off, V& p, V& w) { sp->worldPrim(r, ui, x, off, p, w); };
    const auto pit = unkOf.find(pull.instance);
    if (pit == unkOf.end() || !unk[size_t(pit->second)].free) return solveMateSystem(sys);
    const int pu = pit->second;
    std::vector<int> parent(unk.size());
    for (size_t i = 0; i < unk.size(); ++i) parent[i] = int(i);
    std::function<int(int)> root = [&](int i) { return parent[size_t(i)] == i ? i : parent[size_t(i)] = root(parent[size_t(i)]); };
    std::vector<int> ownerOf(sys.x0.size(), -1);
    for (size_t i = 0; i < unk.size(); ++i)
        if (unk[i].free)
            for (int j = 0; j < 6; ++j) ownerOf[size_t(unk[i].first + j)] = int(i);
    for (const auto& eq : sys.equations) {
        int first = -1;
        for (int p : eq.params) {
            const int o = ownerOf[size_t(p)];
            if (o < 0) continue;
            if (first < 0) first = o;
            else parent[size_t(root(o))] = root(first);
        }
    }
    MateEquations sc = sys;
    sc.equations.erase(std::remove_if(sc.equations.begin(), sc.equations.end(), [](const MateEquations::Eq& e) { return e.ineq; }),
                       sc.equations.end());
    for (size_t p = 0; p < sc.x0.size(); ++p)
        if (ownerOf[p] >= 0 && root(ownerOf[p]) != root(pu)) sc.fixed[p] = true;
    sc.skipDiagnosis = true;
    std::vector<int> fp;
    for (size_t p = 0; p < sc.x0.size(); ++p)
        if (!sc.fixed[p]) fp.push_back(int(p));
    const int n = int(fp.size());
    std::vector<int> col(sc.x0.size(), -1);
    for (int c = 0; c < n; ++c) col[size_t(fp[size_t(c)])] = c;
    std::vector<bool> isRot = std::vector<bool>(size_t(n), false);
    std::vector<int> auxCols;
    for (int c = 0; c < n; ++c) {
        const int o = ownerOf[size_t(fp[size_t(c)])];
        if (o < 0) auxCols.push_back(c);
        else isRot[size_t(c)] = fp[size_t(c)] - unk[size_t(o)].first >= 3;
    }
    const Unknown& U = unk[size_t(pu)];
    Ref gref;
    gref.inst = pu;
    gref.top = U.path;
    gref.prim = {Prim::Kind::Point, pull.grab, Vec3::UnitZ(), 0};
    auto soft = [&](const std::vector<double>& x, Eigen::Vector3d& r, Eigen::MatrixXd* J) {
        std::array<D, N> a;
        for (int i = 0; i < 6; ++i) {
            a[size_t(i)] = D(x[size_t(U.first + i)]);
            a[size_t(i)].d[size_t(i)] = 1;
        }
        V P, W;
        worldPrim(gref, pu, a.data(), 0, P, W);
        for (int c = 0; c < 3; ++c) r[c] = (P[size_t(c)].v - pull.target[c]) / L;
        if (!J) return;
        J->setZero(3, n);
        for (int i = 0; i < 6; ++i)
            if (const int cc = col[size_t(U.first + i)]; cc >= 0)
                for (int c = 0; c < 3; ++c) (*J)(c, cc) = P[size_t(c)].d[size_t(i)] / L;
    };
    const int grp = root(pu);
    std::vector<int> part(unk.size());
    for (size_t i = 0; i < unk.size(); ++i) part[i] = int(i);
    std::function<int(int)> proot = [&](int i) { return part[size_t(i)] == i ? i : part[size_t(i)] = proot(part[size_t(i)]); };
    std::vector<bool> grounded(unk.size(), false);
    for (const auto& eq : sc.equations) {
        std::vector<int> owners;
        for (int p : eq.params) {
            const int o = ownerOf[size_t(p)];
            if (o >= 0 && root(o) == grp && std::find(owners.begin(), owners.end(), o) == owners.end()) owners.push_back(o);
        }
        const RM& rm = rms[size_t(eq.owner - 1)];
        if (owners.size() == 1 && rm.ia != rm.ib) grounded[size_t(owners[0])] = true;
        for (size_t j = 1; j < owners.size(); ++j)
            if (owners[0] != pu && owners[j] != pu) part[size_t(proot(owners[j]))] = proot(owners[0]);
    }
    std::set<int> supportParts;
    for (size_t i = 0; i < unk.size(); ++i)
        if (int(i) != pu && unk[i].free && root(int(i)) == grp && grounded[i]) supportParts.insert(proot(int(i)));
    std::vector<int> riders;
    for (size_t i = 0; i < unk.size(); ++i)
        if (int(i) != pu && unk[i].free && root(int(i)) == grp && !supportParts.count(proot(int(i)))) riders.push_back(int(i));
    const int na = int(auxCols.size());
    Eigen::MatrixXd B1 = Eigen::MatrixXd::Zero(n, 3 + na);
    for (int c = 0; c < 3; ++c) {
        if (const int cc = col[size_t(U.first + c)]; cc >= 0) B1(cc, c) = 1;
        for (int rd : riders)
            if (const int cc = col[size_t(unk[size_t(rd)].first + c)]; cc >= 0) B1(cc, c) = 1;
    }
    for (int j = 0; j < na; ++j) B1(auxCols[size_t(j)], 3 + j) = 1;
    int nt = 0;
    for (int c = 0; c < n; ++c) nt += !isRot[size_t(c)];
    Eigen::MatrixXd B2 = Eigen::MatrixXd::Zero(n, nt);
    for (int c = 0, k = 0; c < n; ++c)
        if (!isRot[size_t(c)]) B2(c, k++) = 1;
    const Eigen::MatrixXd B3 = Eigen::MatrixXd::Identity(n, n);
    auto mateJacobian = [&](const std::vector<double>& x) {
        Eigen::MatrixXd Jh = Eigen::MatrixXd::Zero(Eigen::Index(sc.equations.size()), n);
        for (size_t e = 0; e < sc.equations.size(); ++e) {
            const auto& eq = sc.equations[e];
            std::vector<double> xe, g(eq.params.size());
            for (int p : eq.params) xe.push_back(x[size_t(p)]);
            eq.fn->gradient(xe.data(), g.data());
            for (size_t j = 0; j < eq.params.size(); ++j)
                if (const int cc = col[size_t(eq.params[j])]; cc >= 0) Jh(Eigen::Index(e), cc) += g[j];
        }
        return Jh;
    };
    auto nullSpace = [&](const Eigen::MatrixXd& Jh, const Eigen::MatrixXd& B) {
        if (B.cols() == 0) return Eigen::MatrixXd(n, 0);
        if (Jh.rows() == 0) return Eigen::MatrixXd(B);
        const Eigen::MatrixXd Jc = Jh * B;
        Eigen::JacobiSVD<Eigen::MatrixXd> svd(Jc, Eigen::ComputeFullV);
        const auto& sv = svd.singularValues();
        const double thr = PULL_NULL_TOL * std::max(1.0, sv.size() ? sv[0] : 0.0);
        Eigen::Index rank = 0;
        for (Eigen::Index i = 0; i < sv.size(); ++i) rank += sv[i] > thr;
        return Eigen::MatrixXd(B * svd.matrixV().rightCols(B.cols() - rank));
    };
    auto rankOf = [](const Eigen::MatrixXd& M) {
        if (M.cols() == 0 || M.rows() == 0) return 0;
        Eigen::JacobiSVD<Eigen::MatrixXd> svd(M);
        const auto& sv = svd.singularValues();
        const double thr = PULL_NULL_TOL * std::max(1.0, sv.size() ? sv[0] : 0.0);
        int rank = 0;
        for (Eigen::Index i = 0; i < sv.size(); ++i) rank += sv[i] > thr;
        return rank;
    };
    auto lsq = [](const Eigen::MatrixXd& M, const Eigen::Vector3d& b) {
        Eigen::CompleteOrthogonalDecomposition<Eigen::MatrixXd> cod(M.rows(), M.cols());
        cod.setThreshold(PULL_NULL_TOL);
        cod.compute(M);
        return Eigen::VectorXd(cod.solve(b));
    };
    std::vector<int> turned;
    for (size_t i = 0; i < unk.size(); ++i)
        if (unk[i].free && root(int(i)) == grp && col[size_t(unk[i].first + 3)] >= 0) turned.push_back(int(i));
    auto turnOf = [&](const std::vector<double>& x, const std::vector<double>& x0, int ui) {
        const int f = unk[size_t(ui)].first + 3;
        return Eigen::Vector3d(x[size_t(f)] - x0[size_t(f)], x[size_t(f + 1)] - x0[size_t(f + 1)], x[size_t(f + 2)] - x0[size_t(f + 2)]);
    };
    solver::EquationsResult cur = solveMateSystem(sc);
    std::vector<double> x = cur.x;
    const std::vector<double> x0 = x;
    const double turnCap = PULL_TURN_MAX * L;
    const Eigen::MatrixXd* tierB = nullptr;
    {
        Eigen::Vector3d r;
        Eigen::MatrixXd Js;
        soft(x, r, &Js);
        const Eigen::MatrixXd Jh = mateJacobian(x);
        for (const Eigen::MatrixXd* B : std::initializer_list<const Eigen::MatrixXd*>{&B1, &B2, &B3})
            if (rankOf(Js * nullSpace(Jh, *B)) > 0) {
                tierB = B;
                break;
            }
    }
    const bool turning = tierB == &B3;
    for (int it = 0; tierB && it < PULL_ITER_MAX; ++it) {
        Eigen::Vector3d r;
        Eigen::MatrixXd Js;
        soft(x, r, &Js);
        const Eigen::MatrixXd Z = nullSpace(mateJacobian(x), *tierB);
        if (Z.cols() == 0) break;
        Eigen::VectorXd delta = Z * lsq(Js * Z, -r);
        const double dn = delta.norm();
        if (dn > PULL_STEP_MAX * L) delta *= PULL_STEP_MAX * L / dn;
        if (turning) {
            double s = 1;
            for (int ui : turned) {
                const Eigen::Vector3d a = turnOf(x, x0, ui);
                Eigen::Vector3d b;
                for (int c = 0; c < 3; ++c) b[c] = delta[col[size_t(unk[size_t(ui)].first + 3 + c)]];
                const double bb = b.squaredNorm();
                if (bb < 1e-300) continue;
                const double ab = a.dot(b), cc = a.squaredNorm() - turnCap * turnCap;
                if (cc >= 0) {
                    s = 0;
                    break;
                }
                s = std::min(s, (-ab + std::sqrt(ab * ab - bb * cc)) / bb);
            }
            delta *= s;
        }
        if (delta.norm() < PULL_STOP * L) break;
        bool accepted = false;
        for (int h = 0; h <= PULL_HALVINGS && !accepted; ++h, delta *= 0.5) {
            MateEquations t = sc;
            t.x0 = x;
            for (int c = 0; c < n; ++c) t.x0[size_t(fp[size_t(c)])] += delta[c];
            const solver::EquationsResult tr = solveMateSystem(t);
            if (tr.status != solver::EquationsStatus::Converged && tr.status != solver::EquationsStatus::Redundant) continue;
            Eigen::Vector3d r2;
            soft(tr.x, r2, nullptr);
            if (!(r2.norm() < r.norm() - 1e-15)) continue;
            bool within = true;
            if (turning)
                for (int ui : turned) within = within && turnOf(tr.x, x0, ui).norm() <= 1.01 * turnCap;
            if (!within) continue;
            x = tr.x;
            accepted = true;
        }
        if (!accepted) break;
    }
    MateEquations fin = sys;
    fin.x0 = x;
    return solveMateSystem(fin);
}

}
