// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "fea/fea_internal.h"

#include <Eigen/Eigenvalues>

#include <algorithm>
#include <cmath>

namespace construe::fea::detail {

void tetShape(double x, double y, double z, double N[10], double dN[10][3]) {
    const double L[4] = {1 - x - y - z, x, y, z};
    static const double dL[4][3] = {{-1, -1, -1}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    for (int a = 0; a < 4; ++a) {
        N[a] = L[a] * (2 * L[a] - 1);
        for (int c = 0; c < 3; ++c) dN[a][c] = (4 * L[a] - 1) * dL[a][c];
    }
    for (int e = 0; e < 6; ++e) {
        const int i = TET_EDGE[e][0], j = TET_EDGE[e][1];
        N[4 + e] = 4 * L[i] * L[j];
        for (int c = 0; c < 3; ++c) dN[4 + e][c] = 4 * (dL[i][c] * L[j] + L[i] * dL[j][c]);
    }
}

void triShape(double s, double t, double N[6], double dN[6][2]) {
    const double L[3] = {1 - s - t, s, t};
    static const double dL[3][2] = {{-1, -1}, {1, 0}, {0, 1}};
    for (int a = 0; a < 3; ++a) {
        N[a] = L[a] * (2 * L[a] - 1);
        for (int c = 0; c < 2; ++c) dN[a][c] = (4 * L[a] - 1) * dL[a][c];
    }
    for (int e = 0; e < 3; ++e) {
        const int i = TRI_EDGE[e][0], j = TRI_EDGE[e][1];
        N[3 + e] = 4 * L[i] * L[j];
        for (int c = 0; c < 2; ++c) dN[3 + e][c] = 4 * (dL[i][c] * L[j] + L[i] * dL[j][c]);
    }
}

Eigen::Matrix<double, 6, 6> elasticity(double E, double nu) {
    Eigen::Matrix<double, 6, 6> D = Eigen::Matrix<double, 6, 6>::Zero();
    const double l = E * nu / ((1 + nu) * (1 - 2 * nu)), m = E / (2 * (1 + nu));
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) D(i, j) = l;
        D(i, i) = l + 2 * m;
        D(3 + i, 3 + i) = m;
    }
    return D;
}

namespace {

double gradients(const std::array<Point3, 10>& x, double px, double py, double pz, double dNdX[10][3]) {
    double N[10], dN[10][3];
    tetShape(px, py, pz, N, dN);
    Eigen::Matrix3d J = Eigen::Matrix3d::Zero();
    for (int a = 0; a < 10; ++a)
        for (int c = 0; c < 3; ++c)
            for (int k = 0; k < 3; ++k) J(c, k) += x[size_t(a)][c] * dN[a][k];
    const double det = J.determinant();
    if (!(det > 0)) return det;
    const Eigen::Matrix3d Ji = J.inverse();
    for (int a = 0; a < 10; ++a)
        for (int c = 0; c < 3; ++c) {
            double v = 0;
            for (int k = 0; k < 3; ++k) v += dN[a][k] * Ji(k, c);
            dNdX[a][c] = v;
        }
    return det;
}

Eigen::Matrix<double, 6, 30> strainMatrix(const double dNdX[10][3]) {
    Eigen::Matrix<double, 6, 30> B = Eigen::Matrix<double, 6, 30>::Zero();
    for (int a = 0; a < 10; ++a) {
        const double gx = dNdX[a][0], gy = dNdX[a][1], gz = dNdX[a][2];
        B(0, 3 * a) = gx;
        B(1, 3 * a + 1) = gy;
        B(2, 3 * a + 2) = gz;
        B(3, 3 * a) = gy, B(3, 3 * a + 1) = gx;
        B(4, 3 * a + 1) = gz, B(4, 3 * a + 2) = gy;
        B(5, 3 * a) = gz, B(5, 3 * a + 2) = gx;
    }
    return B;
}

void gaussPoint(int g, double& x, double& y, double& z) {
    double L[4] = {GB, GB, GB, GB};
    L[g] = GA;
    x = L[1], y = L[2], z = L[3];
}

}

bool tetStiffness(const std::array<Point3, 10>& x, double E, double nu, Eigen::Matrix<double, 30, 30>& K) {
    const Eigen::Matrix<double, 6, 6> D = elasticity(E, nu);
    K.setZero();
    for (int g = 0; g < 4; ++g) {
        double px, py, pz, dNdX[10][3];
        gaussPoint(g, px, py, pz);
        const double det = gradients(x, px, py, pz, dNdX);
        if (!(det > 0)) return false;
        const Eigen::Matrix<double, 6, 30> B = strainMatrix(dNdX);
        K.noalias() += B.transpose() * D * B * (det / 24);
    }
    return true;
}

void tetStresses(const std::array<Point3, 10>& x, const std::array<Vec3, 10>& u, double E, double nu,
                 std::array<std::array<double, 6>, 4>& sigma) {
    const Eigen::Matrix<double, 6, 6> D = elasticity(E, nu);
    Eigen::Matrix<double, 30, 1> ue;
    for (int a = 0; a < 10; ++a)
        for (int c = 0; c < 3; ++c) ue(3 * a + c) = u[size_t(a)][c];
    for (int g = 0; g < 4; ++g) {
        double px, py, pz, dNdX[10][3];
        gaussPoint(g, px, py, pz);
        gradients(x, px, py, pz, dNdX);
        const Eigen::Matrix<double, 6, 1> s = D * (strainMatrix(dNdX) * ue);
        for (int i = 0; i < 6; ++i) sigma[size_t(g)][size_t(i)] = s(i);
    }
}

double vonMises(const std::array<double, 6>& s) {
    const double a = s[0] - s[1], b = s[1] - s[2], c = s[2] - s[0];
    return std::sqrt(0.5 * (a * a + b * b + c * c) + 3 * (s[3] * s[3] + s[4] * s[4] + s[5] * s[5]));
}

std::array<double, 3> principal(const std::array<double, 6>& s) {
    Eigen::Matrix3d m;
    m << s[0], s[3], s[5], s[3], s[1], s[4], s[5], s[4], s[2];
    Eigen::SelfAdjointEigenSolver<Eigen::Matrix3d> es(m, Eigen::EigenvaluesOnly);
    const Eigen::Vector3d ev = es.eigenvalues();
    return {ev(2), ev(1), ev(0)};
}

}
