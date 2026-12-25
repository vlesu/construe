// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "fea/fea.h"

#include <Eigen/Dense>

#include <array>

namespace construe::fea::detail {

inline constexpr int FEA_SOLVER_VERSION = 1;
inline constexpr int FEA_DIRECT_MAX_DOF = 5000;
inline constexpr double FEA_PCG_TOL = 1e-10;
inline constexpr int FEA_PCG_MAX_ITER = 20000;
inline constexpr double FEA_CONTACT_TOL = 0.01;
inline constexpr double FEA_LARGE_DISP = 0.05;
inline constexpr double FEA_DEFORM_SCALE = 0.1;
inline constexpr int FEA_CONVERGENCE_STEPS = 3;
inline constexpr double FEA_CONVERGENCE_RATIO = 1.5;
inline constexpr double FEA_CONVERGENCE_TOL = 0.05;
inline constexpr double FEA_G0 = 9.80665;
inline constexpr double FEA_RIGID_TOL = 1e-9;
inline constexpr double FEA_DIR_TOL = 1e-6;
inline constexpr double FEA_TIE_SEARCH = 0.25;
inline constexpr double FEA_SAFETY_INF = 1e30;

inline constexpr double GA = 0.5854101966249685, GB = 0.1381966011250105;

struct TriPoint {
    double l1, l2, w;
};
inline constexpr TriPoint TRI6[6] = {
    {0.445948490915965, 0.445948490915965, 0.223381589678011}, {0.108103018168070, 0.445948490915965, 0.223381589678011},
    {0.445948490915965, 0.108103018168070, 0.223381589678011}, {0.091576213509771, 0.091576213509771, 0.109951743655322},
    {0.816847572980459, 0.091576213509771, 0.109951743655322}, {0.091576213509771, 0.816847572980459, 0.109951743655322}};

inline constexpr int TET_EDGE[6][2] = {{0, 1}, {1, 2}, {2, 0}, {0, 3}, {1, 3}, {2, 3}};
inline constexpr int TRI_EDGE[3][2] = {{0, 1}, {1, 2}, {2, 0}};

void tetShape(double x, double y, double z, double N[10], double dN[10][3]);
void triShape(double s, double t, double N[6], double dN[6][2]);

bool tetStiffness(const std::array<Point3, 10>& x, double E, double nu, Eigen::Matrix<double, 30, 30>& K);
void tetStresses(const std::array<Point3, 10>& x, const std::array<Vec3, 10>& u, double E, double nu,
                 std::array<std::array<double, 6>, 4>& sigma);
Eigen::Matrix<double, 6, 6> elasticity(double E, double nu);

double vonMises(const std::array<double, 6>& s);
std::array<double, 3> principal(const std::array<double, 6>& s);

}
