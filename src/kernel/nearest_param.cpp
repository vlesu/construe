// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "kernel/algorithms.h"
#include "kernel/kernel_fwd.h"
#include "kernel/queries.h"
#include "kernel/tolerances.h"

#include <algorithm>
#include <cmath>

namespace construe::kernel {

namespace {

double sqDist(const GeometryEvaluator& g, const Point3& q, const double* prm, bool& ok) {
    Point3 p;
    std::array<Vec3, 2> d1;
    std::array<Vec3, 3> d2;
    ok = g.eval(prm, p, d1, d2);
    return ok ? (p - q).squaredNorm() : 0.0;
}

}

bool nearestParameters(const GeometryEvaluator& g, const Point3& q, double* prm) {
    const int n = g.dim == 1 ? 1 : 2;
    const int grid = n == 1 ? KERNEL_NEAREST_GRID * KERNEL_NEAREST_GRID / 4 : KERNEL_NEAREST_GRID;
    double best = std::numeric_limits<double>::infinity();
    double x[2] = {g.lo[0], n == 2 ? g.lo[1] : 0.0};
    double b[2] = {x[0], x[1]};
    const int nv = n == 2 ? grid : 0;
    for (int i = 0; i <= grid; ++i)
        for (int j = 0; j <= nv; ++j) {
            x[0] = g.lo[0] + (g.hi[0] - g.lo[0]) * i / grid;
            if (n == 2) x[1] = g.lo[1] + (g.hi[1] - g.lo[1]) * j / grid;
            bool ok = false;
            const double d = sqDist(g, q, x, ok);
            if (ok && d < best) best = d, b[0] = x[0], b[1] = x[1];
        }
    if (!std::isfinite(best)) return false;
    for (int it = 0; it < KERNEL_NEAREST_ITER; ++it) {
        Point3 p;
        std::array<Vec3, 2> d1;
        std::array<Vec3, 3> d2;
        if (!g.eval(b, p, d1, d2)) break;
        const Vec3 r = p - q;
        double step[2] = {0, 0};
        if (n == 1) {
            const double gr = r.dot(d1[0]);
            double h = d1[0].squaredNorm() + r.dot(d2[0]);
            if (!(h > 0)) h = d1[0].squaredNorm();
            if (!(h > 0)) break;
            step[0] = -gr / h;
        } else {
            const double g0 = r.dot(d1[0]), g1 = r.dot(d1[1]);
            double a = d1[0].squaredNorm() + r.dot(d2[0]), c = d1[0].dot(d1[1]) + r.dot(d2[1]), e = d1[1].squaredNorm() + r.dot(d2[2]);
            if (!(a > 0 && a * e - c * c > 0)) a = d1[0].squaredNorm(), c = d1[0].dot(d1[1]), e = d1[1].squaredNorm();
            const double det = a * e - c * c;
            if (!(det > 0)) break;
            step[0] = -(e * g0 - c * g1) / det;
            step[1] = -(a * g1 - c * g0) / det;
        }
        const double f0 = r.squaredNorm();
        bool moved = false;
        for (int h = 0; h < 30; ++h) {
            double y[2];
            for (int k = 0; k < n; ++k) y[k] = std::clamp(b[k] + step[k], g.lo[size_t(k)], g.hi[size_t(k)]);
            if (n == 1) y[1] = 0;
            bool ok = false;
            const double f = sqDist(g, q, y, ok);
            if (ok && f <= f0) {
                moved = std::abs(y[0] - b[0]) + std::abs(y[1] - b[1]) > 0;
                const double span = std::abs(g.hi[0] - g.lo[0]) + (n == 2 ? std::abs(g.hi[1] - g.lo[1]) : 0.0);
                const bool small = std::abs(y[0] - b[0]) + std::abs(y[1] - b[1]) <= 1e-14 * std::max(1.0, span);
                b[0] = y[0], b[1] = y[1];
                if (small) moved = false;
                break;
            }
            step[0] /= 2, step[1] /= 2;
        }
        if (!moved) break;
    }
    prm[0] = b[0];
    if (n == 2) prm[1] = b[1];
    return true;
}

}
