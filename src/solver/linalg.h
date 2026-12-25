// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include <Eigen/Dense>

#include <vector>

namespace construe::solver {

struct OrrqrResult {
    int rank = 0;
    std::vector<int> independent;
    struct Dependent {
        int column;
        std::vector<double> coeffs;
    };
    std::vector<Dependent> dependent;
    Eigen::MatrixXd Z;
};

OrrqrResult orrqr(const Eigen::MatrixXd& A);

Eigen::VectorXd minNormStep(const Eigen::MatrixXd& J, const Eigen::VectorXd& r, bool* fullColumnRank = nullptr);

Eigen::VectorXd minNormSolve(const Eigen::MatrixXd& A, const Eigen::VectorXd& b);

}
