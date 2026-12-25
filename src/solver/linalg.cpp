// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "solver/linalg.h"

#include "solver/model.h"

#include <Eigen/OrderingMethods>
#include <Eigen/SparseCore>
#include <Eigen/SparseQR>

#include <cmath>
#include <limits>
#include <optional>

namespace construe::solver {

OrrqrResult orrqr(const Eigen::MatrixXd& Ain) {
    const int n = static_cast<int>(Ain.rows());
    const int m = static_cast<int>(Ain.cols());
    OrrqrResult res;

    std::vector<Eigen::VectorXd> vs;
    std::vector<double> betas;
    Eigen::MatrixXd R = Eigen::MatrixXd::Zero(n, std::max(1, std::min(n, m)));

    auto applyAll = [&](Eigen::VectorXd& w) {
        for (size_t k = 0; k < vs.size(); ++k) {
            const Eigen::Index t = n - Eigen::Index(k);
            const double s = vs[k].tail(t).dot(w.tail(t));
            w.tail(t) -= betas[k] * s * vs[k].tail(t);
        }
    };

    for (int j = 0; j < m; ++j) {
        Eigen::VectorXd a = Ain.col(j);
        const double na = a.norm();
        const bool zero = !(na > TAU_ZERO);
        if (!zero) a /= na;
        const int k = static_cast<int>(vs.size());
        Eigen::VectorXd w = zero ? Eigen::VectorXd::Zero(n) : a;
        if (!zero) applyAll(w);
        const double rho = k < n ? w.tail(n - k).norm() : 0.0;
        if (zero || rho <= TAU_RANK) {
            OrrqrResult::Dependent dep;
            dep.column = j;
            dep.coeffs.assign(k, 0.0);
            if (!zero && k > 0) {
                Eigen::VectorXd c = R.topLeftCorner(k, k).triangularView<Eigen::Upper>().solve(w.head(k));
                for (int t = 0; t < k; ++t) dep.coeffs[t] = c[t];
            }
            res.dependent.push_back(std::move(dep));
            continue;
        }
        Eigen::VectorXd x = w.tail(n - k);
        const double alpha = x[0] >= 0 ? -rho : rho;
        Eigen::VectorXd v = Eigen::VectorXd::Zero(n);
        v.tail(n - k) = x;
        v[k] -= alpha;
        const double vv = v.squaredNorm();
        const double beta = vv > 0 ? 2.0 / vv : 0.0;
        vs.push_back(v);
        betas.push_back(beta);
        if (R.cols() <= k) R.conservativeResize(n, k + 1);
        R.col(k).setZero();
        R.col(k).head(k) = w.head(k);
        R(k, k) = alpha;
        res.independent.push_back(j);
    }
    res.rank = static_cast<int>(vs.size());

    res.Z = Eigen::MatrixXd::Identity(n, n).rightCols(n - res.rank);
    if (res.Z.cols() > 0)
        for (int k = res.rank - 1; k >= 0; --k) {
            const Eigen::Index tl = n - k;
            const Eigen::RowVectorXd t = vs[k].tail(tl).transpose() * res.Z.bottomRows(tl);
            res.Z.bottomRows(tl) -= betas[k] * vs[k].tail(tl) * t;
        }
    return res;
}

Eigen::VectorXd minNormSolve(const Eigen::MatrixXd& A, const Eigen::VectorXd& b) {
    if (A.rows() == 0 || A.cols() == 0) return Eigen::VectorXd::Zero(A.cols());
    Eigen::CompleteOrthogonalDecomposition<Eigen::MatrixXd> cod;
    cod.setThreshold(TAU_RANK);
    cod.compute(A);
    return cod.solve(b);
}

namespace {

std::optional<Eigen::VectorXd> sparseFullRankSolve(const Eigen::MatrixXd& A, const Eigen::VectorXd& b) {
    const Eigen::Index rows = A.rows(), cols = A.cols();
    if (cols < SPARSE_MIN_COLS || rows < cols) return std::nullopt;
    std::vector<Eigen::Triplet<double>> nz;
    for (Eigen::Index c = 0; c < cols; ++c)
        for (Eigen::Index i = 0; i < rows; ++i)
            if (A(i, c) != 0.0) nz.emplace_back(int(i), int(c), A(i, c));
    if (double(nz.size()) > SPARSE_MAX_DENSITY * double(rows) * double(cols)) return std::nullopt;
    Eigen::SparseMatrix<double> S(rows, cols);
    S.setFromTriplets(nz.begin(), nz.end());
    S.makeCompressed();
    Eigen::SparseQR<Eigen::SparseMatrix<double>, Eigen::COLAMDOrdering<int>> qr;
    qr.setPivotThreshold(0.0);
    qr.compute(S);
    if (qr.info() != Eigen::Success || qr.rank() != cols) return std::nullopt;
    const auto& R = qr.matrixR();
    double hi = 0.0, lo = std::numeric_limits<double>::infinity();
    for (Eigen::Index k = 0; k < cols; ++k) {
        const double d = std::abs(R.coeff(k, k));
        hi = std::max(hi, d);
        lo = std::min(lo, d);
    }
    if (!(hi > 0.0) || !(lo > SPARSE_RANK_MARGIN * TAU_RANK * hi)) return std::nullopt;
    Eigen::VectorXd x = qr.solve(b);
    if (qr.info() != Eigen::Success || !x.allFinite()) return std::nullopt;
    return x;
}

}

Eigen::VectorXd minNormStep(const Eigen::MatrixXd& J, const Eigen::VectorXd& r, bool* fullColumnRank) {
    if (fullColumnRank) *fullColumnRank = false;
    Eigen::MatrixXd DJ = J;
    Eigen::VectorXd Dr = r;
    for (Eigen::Index i = 0; i < J.rows(); ++i) {
        const double nrm = J.row(i).norm();
        const double d = nrm > TAU_ZERO ? 1.0 / nrm : 0.0;
        DJ.row(i) *= d;
        Dr[i] *= d;
    }
    if (auto h = sparseFullRankSolve(DJ, Dr)) {
        if (fullColumnRank) *fullColumnRank = true;
        return -*h;
    }
    return -minNormSolve(DJ, Dr);
}

}
