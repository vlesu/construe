// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "vector_geom.h"
#include "base_geom/constants.h"

#include <Eigen/SVD>

#include <cmath>

namespace construe::exchange::vec {

namespace {

constexpr double CONFORMAL_TOL = 1e-9;

struct EllipseForm {
    double rx = 0, ry = 0, angle = 0, shift = 0;
    int sign = 1;
};

EllipseForm ellipseOf(const Eigen::Matrix2d& M) {
    Eigen::JacobiSVD<Eigen::Matrix2d> svd(M, Eigen::ComputeFullU | Eigen::ComputeFullV);
    Eigen::Matrix2d U = svd.matrixU(), V = svd.matrixV();
    if (U.determinant() < 0) {
        U.col(1) = -U.col(1);
        V.col(1) = -V.col(1);
    }
    EllipseForm f;
    f.rx = svd.singularValues()(0);
    f.ry = svd.singularValues()(1);
    f.angle = std::atan2(U(1, 0), U(0, 0));
    const double phi = std::atan2(V(1, 0), V(0, 0));
    if (V.determinant() > 0) {
        f.shift = -phi, f.sign = 1;
    } else {
        f.shift = phi, f.sign = -1;
    }
    return f;
}

}

double norm2pi(double a) {
    a = std::fmod(a, 2 * PI);
    return a < 0 ? a + 2 * PI : a;
}

Affine translate(double x, double y) { return {Eigen::Matrix2d::Identity(), Point2(x, y)}; }

Affine scale(double sx, double sy) {
    Affine m;
    m.A << sx, 0, 0, sy;
    return m;
}

Affine rotate(double rad) {
    Affine m;
    m.A << std::cos(rad), -std::sin(rad), std::sin(rad), std::cos(rad);
    return m;
}

bool transform(VectorCurve& c, const Affine& m) {
    const double det = m.A.determinant();
    if (!std::isfinite(det) || std::abs(det) < 1e-300) return false;
    for (auto& p : c.points) p = m.apply(p);
    switch (c.kind) {
        case VectorKind::Point:
        case VectorKind::Line:
        case VectorKind::Bezier:
        case VectorKind::BSpline:
        case VectorKind::FitSpline: return true;
        case VectorKind::Text: {
            const Point2 dir = m.A * Point2(std::cos(c.angle), std::sin(c.angle));
            c.angle = norm2pi(std::atan2(dir.y(), dir.x()));
            c.height *= std::sqrt(std::abs(det));
            return true;
        }
        default: break;
    }
    const bool round = c.kind == VectorKind::Arc || c.kind == VectorKind::Circle;
    const bool closed = c.kind == VectorKind::Circle || c.kind == VectorKind::Ellipse;
    Eigen::Matrix2d M;
    if (round) {
        M = m.A * c.r;
    } else {
        Eigen::Matrix2d R, D;
        R << std::cos(c.angle), -std::sin(c.angle), std::sin(c.angle), std::cos(c.angle);
        D << c.rx, 0, 0, c.ry;
        M = m.A * R * D;
    }
    const EllipseForm f = ellipseOf(M);
    c.center = m.apply(c.center);
    double t0 = f.shift + f.sign * c.a0, t1 = f.shift + f.sign * c.a1;
    if (f.sign < 0) std::swap(t0, t1);
    if (std::abs(f.rx - f.ry) <= CONFORMAL_TOL * f.rx) {
        c.kind = closed ? VectorKind::Circle : VectorKind::Arc;
        c.r = f.rx;
        c.rx = c.ry = c.angle = 0;
        c.a0 = norm2pi(f.angle + t0);
        c.a1 = norm2pi(f.angle + t1);
    } else {
        c.kind = closed ? VectorKind::Ellipse : VectorKind::EllipseArc;
        c.rx = f.rx, c.ry = f.ry;
        c.angle = norm2pi(f.angle);
        c.r = 0;
        c.a0 = norm2pi(t0);
        c.a1 = norm2pi(t1);
    }
    if (closed) c.a0 = c.a1 = 0;
    return true;
}

}
