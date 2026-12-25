// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "base_geom/approx.h"

#include "base_util/charconv.h"

#include <algorithm>
#include <cmath>
#include <optional>

namespace construe::approx {

namespace {

int findSpan(const std::vector<double>& U, int p, int n, double t) {
    if (t >= U[size_t(n)]) return n - 1;
    if (t <= U[size_t(p)]) {
        int k = p;
        while (k + 1 < n && U[size_t(k + 1)] <= t) ++k;
        return k;
    }
    int lo = p, hi = n;
    while (hi - lo > 1) {
        const int mid = (lo + hi) / 2;
        if (t < U[size_t(mid)]) hi = mid;
        else lo = mid;
    }
    return lo;
}

void basisFuns(const std::vector<double>& U, int p, int k, double t, double* N) {
    double left[8], right[8];
    N[0] = 1.0;
    for (int j = 1; j <= p; ++j) {
        left[j] = t - U[size_t(k + 1 - j)];
        right[j] = U[size_t(k + j)] - t;
        double saved = 0.0;
        for (int r = 0; r < j; ++r) {
            const double den = right[r + 1] + left[j - r];
            const double tmp = den != 0.0 ? N[r] / den : 0.0;
            N[r] = saved + right[r + 1] * tmp;
            saved = left[j - r] * tmp;
        }
        N[j] = saved;
    }
}

std::vector<double> averagedKnots(const std::vector<double>& t, int p) {
    const int m = int(t.size()) - 1;
    std::vector<double> U;
    for (int i = 0; i <= p; ++i) U.push_back(t.front());
    for (int j = 1; j <= m - p; ++j) {
        double s = 0;
        for (int i = j; i <= j + p - 1; ++i) s += t[size_t(i)];
        U.push_back(s / p);
    }
    for (int i = 0; i <= p; ++i) U.push_back(t.back());
    return U;
}

bool solveBanded(int n, int w, std::vector<double>& a, std::vector<Point3>& X) {
    const int W = 2 * w + 1;
    auto at = [&](int i, int j) -> double& { return a[size_t(i) * size_t(W) + size_t(j - i + w)]; };
    for (int k = 0; k < n; ++k) {
        const double piv = at(k, k);
        if (!(std::abs(piv) > 1e-300)) return false;
        for (int i = k + 1; i <= std::min(n - 1, k + w); ++i) {
            const double f = at(i, k) / piv;
            if (f == 0.0) continue;
            for (int j = k; j <= std::min(n - 1, k + w); ++j) at(i, j) -= f * at(k, j);
            X[size_t(i)] -= f * X[size_t(k)];
        }
    }
    for (int k = n - 1; k >= 0; --k) {
        Point3 s = X[size_t(k)];
        for (int j = k + 1; j <= std::min(n - 1, k + w); ++j) s -= at(k, j) * X[size_t(j)];
        X[size_t(k)] = s / at(k, k);
    }
    return true;
}

std::vector<Point3> collocate(const std::vector<double>& t, const std::vector<double>& U, int p,
                              const std::vector<Point3>& Q) {
    const int n = int(Q.size());
    const int w = p;
    std::vector<double> a(size_t(n) * size_t(2 * w + 1), 0.0);
    double N[8];
    for (int k = 0; k < n; ++k) {
        const int sp = findSpan(U, p, n, t[size_t(k)]);
        basisFuns(U, p, sp, t[size_t(k)], N);
        for (int j = 0; j <= p; ++j) {
            const int col = sp - p + j;
            if (std::abs(col - k) <= w) a[size_t(k) * size_t(2 * w + 1) + size_t(col - k + w)] = N[j];
        }
    }
    std::vector<Point3> X = Q;
    if (!solveBanded(n, w, a, X)) return {};
    X.front() = Q.front();
    X.back() = Q.back();
    return X;
}

Curve3 interpolateAt(const std::vector<double>& t, const std::vector<Point3>& Q) {
    Curve3 c;
    const int m = int(t.size()) - 1;
    c.p = std::min(3, m);
    c.U = averagedKnots(t, c.p);
    c.P = collocate(t, c.U, c.p, Q);
    return c;
}

Error withParam(Error e, const char* name, double v) {
    e.with(name, v);
    return e;
}

Error evalError(const Error& cause, std::initializer_list<std::pair<const char*, double>> at) {
    Error e("PARAM_EVAL");
    e.with("cause", cause.code);
    for (const auto& [k, v] : at) e.with(k, v);
    if (const std::string* n = cause.stringParam("name")) e.with("name", *n);
    return e;
}

double chordLength(const std::vector<Point3>& Q) {
    double L = 0;
    for (size_t i = 1; i < Q.size(); ++i) L += (Q[i] - Q[i - 1]).norm();
    return L;
}

bool badTolerance(double tol) { return !(tol >= PARAM_TOL_MIN && tol <= PARAM_TOL_MAX); }

inline constexpr double JUMP_RATIO = 0.9;

template <class Fn>
Result<std::optional<double>> jumpIn(const Fn& f, double a, double b, Point3 qa, Point3 qb, double tol, double minStep) {
    double chord = (qb - qa).norm();
    if (!(chord > tol)) return std::optional<double>();
    while (b - a >= minStep) {
        const double m = a + (b - a) * 0.5;
        auto qm = f(m);
        if (!qm) return qm.error();
        const double c1 = (*qm - qa).norm(), c2 = (qb - *qm).norm();
        const double next = std::max(c1, c2);
        if (next < JUMP_RATIO * chord) return std::optional<double>();
        if (c1 >= c2) b = m, qb = *qm;
        else a = m, qa = *qm;
        chord = next;
    }
    return chord > tol ? std::optional<double>(a) : std::optional<double>();
}

}

Point3 eval(const Curve3& c, double t) {
    const int n = int(c.P.size());
    if (n == 0) return Point3::Zero();
    t = std::clamp(t, c.t0(), c.t1());
    const int sp = findSpan(c.U, c.p, n, t);
    double N[8];
    basisFuns(c.U, c.p, sp, t, N);
    Point3 r = Point3::Zero();
    for (int j = 0; j <= c.p; ++j) r += N[j] * c.P[size_t(sp - c.p + j)];
    return r;
}

Point3 eval(const Surface3& s, double u, double v) {
    if (s.P.empty()) return Point3::Zero();
    u = std::clamp(u, s.Uu.front(), s.Uu.back());
    v = std::clamp(v, s.Uv.front(), s.Uv.back());
    const int su = findSpan(s.Uu, s.pu, s.nu, u), sv = findSpan(s.Uv, s.pv, s.nv, v);
    double Nu[8], Nv[8];
    basisFuns(s.Uu, s.pu, su, u, Nu);
    basisFuns(s.Uv, s.pv, sv, v, Nv);
    Point3 r = Point3::Zero();
    for (int i = 0; i <= s.pu; ++i)
        for (int j = 0; j <= s.pv; ++j) r += Nu[i] * Nv[j] * s.pole(su - s.pu + i, sv - s.pv + j);
    return r;
}

Result<Curve3> approximateCurve(const CurveFn& f, double t0, double t1, double tol) {
    if (!(t0 < t1) || !std::isfinite(t0) || !std::isfinite(t1)) return Error("PARAM_BAD_RANGE");
    if (badTolerance(tol)) return withParam(Error("PARAM_BAD_TOLERANCE"), "value", tol);
    std::vector<double> t;
    std::vector<Point3> Q;
    for (int i = 0; i <= PARAM_INITIAL_SAMPLES; ++i) {
        const double x = i == PARAM_INITIAL_SAMPLES ? t1 : t0 + (t1 - t0) * i / PARAM_INITIAL_SAMPLES;
        auto q = f(x);
        if (!q) return evalError(q.error(), {{"t", x}});
        t.push_back(x);
        Q.push_back(*q);
    }
    if (chordLength(Q) < PARAM_CURVE_MIN_LENGTH) return Error("PARAM_CURVE_DEGENERATE");
    const double minStep = PARAM_MIN_STEP * (t1 - t0);
    static constexpr double FRACTIONS[3] = {0.25, 0.5, 0.75};
    while (true) {
        Curve3 c = interpolateAt(t, Q);
        if (c.P.empty()) return Error("PARAM_CURVE_TOL_NOT_MET").with("deviation", -1.0);
        double worst = 0;
        std::vector<char> split(t.size() - 1, 0);
        std::vector<Point3> mids(t.size() - 1);
        for (size_t i = 0; i + 1 < t.size(); ++i) {
            for (double fr : FRACTIONS) {
                const double x = t[i] + (t[i + 1] - t[i]) * fr;
                auto q = f(x);
                if (!q) return evalError(q.error(), {{"t", x}});
                if (fr == 0.5) mids[i] = *q;
                const double d = (*q - eval(c, x)).norm();
                worst = std::max(worst, d);
                if (d > tol) split[i] = 1;
            }
        }
        if (std::none_of(split.begin(), split.end(), [](char s) { return s != 0; })) {
            if (chordLength(Q) < PARAM_CURVE_MIN_LENGTH) return Error("PARAM_CURVE_DEGENERATE");
            c.deviation = worst;
            if ((Q.front() - Q.back()).norm() <= tol) {
                c.closed = true;
                c.P.back() = c.P.front();
            }
            return c;
        }
        std::vector<double> nt;
        std::vector<Point3> nQ;
        const auto evalAt = [&](double x) -> Result<Point3> {
            auto q = f(x);
            if (!q) return evalError(q.error(), {{"t", x}});
            return q;
        };
        for (size_t i = 0; i + 1 < t.size(); ++i) {
            nt.push_back(t[i]);
            nQ.push_back(Q[i]);
            if (!split[i]) continue;
            auto jump = jumpIn(evalAt, t[i], t[i + 1], Q[i], Q[i + 1], tol, minStep);
            if (!jump) return jump.error();
            if (*jump) return withParam(Error("PARAM_CURVE_DISCONTINUOUS"), "t", **jump);
            if (t[i + 1] - t[i] < minStep) return withParam(Error("PARAM_CURVE_TOL_NOT_MET"), "deviation", worst);
            nt.push_back(t[i] + (t[i + 1] - t[i]) * 0.5);
            nQ.push_back(mids[i]);
        }
        nt.push_back(t.back());
        nQ.push_back(Q.back());
        if (int(nt.size()) > PARAM_CURVE_MAX_POINTS) return withParam(Error("PARAM_CURVE_TOL_NOT_MET"), "deviation", worst);
        t = std::move(nt);
        Q = std::move(nQ);
    }
}

namespace {

Surface3 interpolateTensor(const std::vector<double>& us, const std::vector<double>& vs,
                           const std::vector<std::vector<Point3>>& Q) {
    Surface3 s;
    const int nu = int(us.size()), nv = int(vs.size());
    s.pu = std::min(3, nu - 1);
    s.pv = std::min(3, nv - 1);
    s.Uu = averagedKnots(us, s.pu);
    s.Uv = averagedKnots(vs, s.pv);
    s.nu = nu, s.nv = nv;
    std::vector<std::vector<Point3>> R(static_cast<size_t>(nu), std::vector<Point3>(static_cast<size_t>(nv)));
    for (int j = 0; j < nv; ++j) {
        std::vector<Point3> col(static_cast<size_t>(nu));
        for (int i = 0; i < nu; ++i) col[size_t(i)] = Q[size_t(i)][size_t(j)];
        auto X = collocate(us, s.Uu, s.pu, col);
        if (X.empty()) return {};
        for (int i = 0; i < nu; ++i) R[size_t(i)][size_t(j)] = X[size_t(i)];
    }
    s.P.resize(size_t(nu) * size_t(nv));
    for (int i = 0; i < nu; ++i) {
        auto X = collocate(vs, s.Uv, s.pv, R[size_t(i)]);
        if (X.empty()) return {};
        for (int j = 0; j < nv; ++j) s.P[size_t(i) * size_t(nv) + size_t(j)] = X[size_t(j)];
    }
    return s;
}

double gridArea(const std::vector<std::vector<Point3>>& Q) {
    double A = 0;
    for (size_t i = 0; i + 1 < Q.size(); ++i)
        for (size_t j = 0; j + 1 < Q[i].size(); ++j) {
            const Point3 &a = Q[i][j], &b = Q[i + 1][j], &c = Q[i + 1][j + 1], &d = Q[i][j + 1];
            A += 0.5 * (b - a).cross(c - a).norm() + 0.5 * (c - a).cross(d - a).norm();
        }
    return A;
}

void closure(Surface3& s, const std::vector<std::vector<Point3>>& Q, double tol) {
    const size_t m = Q.size() - 1, n = Q[0].size() - 1;
    s.closedU = s.closedV = true;
    for (size_t j = 0; j <= n; ++j)
        if ((Q[0][j] - Q[m][j]).norm() > tol) s.closedU = false;
    for (size_t i = 0; i <= m; ++i)
        if ((Q[i][0] - Q[i][n]).norm() > tol) s.closedV = false;
    if (s.closedU)
        for (int j = 0; j < s.nv; ++j) s.P[size_t(s.nu - 1) * size_t(s.nv) + size_t(j)] = s.pole(0, j);
    if (s.closedV)
        for (int i = 0; i < s.nu; ++i) s.P[size_t(i) * size_t(s.nv) + size_t(s.nv - 1)] = s.pole(i, 0);
}

}

Result<Surface3> approximateSurface(const SurfaceFn& f, double u0, double u1, double v0, double v1, double tol) {
    if (!(u0 < u1) || !(v0 < v1) || !std::isfinite(u0) || !std::isfinite(u1) || !std::isfinite(v0) || !std::isfinite(v1))
        return Error("PARAM_BAD_RANGE");
    if (badTolerance(tol)) return withParam(Error("PARAM_BAD_TOLERANCE"), "value", tol);
    std::vector<double> us, vs;
    for (int i = 0; i <= PARAM_INITIAL_SAMPLES; ++i) {
        us.push_back(i == PARAM_INITIAL_SAMPLES ? u1 : u0 + (u1 - u0) * i / PARAM_INITIAL_SAMPLES);
        vs.push_back(i == PARAM_INITIAL_SAMPLES ? v1 : v0 + (v1 - v0) * i / PARAM_INITIAL_SAMPLES);
    }
    auto at = [&](double u, double v) -> Result<Point3> {
        auto q = f(u, v);
        if (!q) return evalError(q.error(), {{"u", u}, {"v", v}});
        return q;
    };
    std::vector<std::vector<Point3>> Q(us.size(), std::vector<Point3>(vs.size()));
    for (size_t i = 0; i < us.size(); ++i)
        for (size_t j = 0; j < vs.size(); ++j) {
            auto q = at(us[i], vs[j]);
            if (!q) return q.error();
            Q[i][j] = *q;
        }
    if (gridArea(Q) < PARAM_SURF_MIN_AREA) return Error("PARAM_SURF_DEGENERATE");
    const double minU = PARAM_MIN_STEP * (u1 - u0), minV = PARAM_MIN_STEP * (v1 - v0);
    while (true) {
        Surface3 s = interpolateTensor(us, vs, Q);
        if (s.P.empty()) return withParam(Error("PARAM_SURF_TOL_NOT_MET"), "deviation", -1.0);
        double worst = 0;
        std::vector<char> splitU(us.size() - 1, 0), splitV(vs.size() - 1, 0);
        auto check = [&](double u, double v, int iu, int iv) -> std::optional<Error> {
            auto q = at(u, v);
            if (!q) return q.error();
            const double d = (*q - eval(s, u, v)).norm();
            worst = std::max(worst, d);
            if (d > tol) {
                if (iu >= 0) splitU[size_t(iu)] = 1;
                if (iv >= 0) splitV[size_t(iv)] = 1;
            }
            return std::nullopt;
        };
        for (size_t i = 0; i + 1 < us.size(); ++i) {
            const double um = 0.5 * (us[i] + us[i + 1]);
            for (size_t j = 0; j < vs.size(); ++j)
                if (auto e = check(um, vs[j], int(i), -1)) return *e;
        }
        for (size_t j = 0; j + 1 < vs.size(); ++j) {
            const double vm = 0.5 * (vs[j] + vs[j + 1]);
            for (size_t i = 0; i < us.size(); ++i)
                if (auto e = check(us[i], vm, -1, int(j))) return *e;
        }
        for (size_t i = 0; i + 1 < us.size(); ++i)
            for (size_t j = 0; j + 1 < vs.size(); ++j)
                if (auto e = check(0.5 * (us[i] + us[i + 1]), 0.5 * (vs[j] + vs[j + 1]), int(i), int(j))) return *e;
        const bool anyU = std::any_of(splitU.begin(), splitU.end(), [](char x) { return x != 0; });
        const bool anyV = std::any_of(splitV.begin(), splitV.end(), [](char x) { return x != 0; });
        if (!anyU && !anyV) {
            s.deviation = worst;
            closure(s, Q, tol);
            return s;
        }
        std::vector<double> nus, nvs;
        for (size_t i = 0; i + 1 < us.size(); ++i) {
            nus.push_back(us[i]);
            if (!splitU[i]) continue;
            {
                size_t jm = 0;
                for (size_t j = 1; j < vs.size(); ++j)
                    if ((Q[i + 1][j] - Q[i][j]).norm() > (Q[i + 1][jm] - Q[i][jm]).norm()) jm = j;
                auto jump = jumpIn([&](double u) { return at(u, vs[jm]); }, us[i], us[i + 1], Q[i][jm], Q[i + 1][jm], tol, minU);
                if (!jump) return jump.error();
                if (*jump) return withParam(Error("PARAM_SURF_DISCONTINUOUS"), "u", **jump);
            }
            if (us[i + 1] - us[i] < minU) return withParam(Error("PARAM_SURF_TOL_NOT_MET"), "deviation", worst);
            nus.push_back(0.5 * (us[i] + us[i + 1]));
        }
        nus.push_back(us.back());
        for (size_t j = 0; j + 1 < vs.size(); ++j) {
            nvs.push_back(vs[j]);
            if (!splitV[j]) continue;
            {
                size_t im = 0;
                for (size_t i = 1; i < us.size(); ++i)
                    if ((Q[i][j + 1] - Q[i][j]).norm() > (Q[im][j + 1] - Q[im][j]).norm()) im = i;
                auto jump = jumpIn([&](double v) { return at(us[im], v); }, vs[j], vs[j + 1], Q[im][j], Q[im][j + 1], tol, minV);
                if (!jump) return jump.error();
                if (*jump) return withParam(Error("PARAM_SURF_DISCONTINUOUS"), "v", **jump);
            }
            if (vs[j + 1] - vs[j] < minV) return withParam(Error("PARAM_SURF_TOL_NOT_MET"), "deviation", worst);
            nvs.push_back(0.5 * (vs[j] + vs[j + 1]));
        }
        nvs.push_back(vs.back());
        if (int(nus.size()) > PARAM_SURF_MAX_GRID || int(nvs.size()) > PARAM_SURF_MAX_GRID)
            return withParam(Error("PARAM_SURF_TOL_NOT_MET"), "deviation", worst);
        std::vector<std::vector<Point3>> nQ(nus.size(), std::vector<Point3>(nvs.size()));
        for (size_t i = 0, oi = 0; i < nus.size(); ++i) {
            const bool oldRow = oi < us.size() && nus[i] == us[oi];
            for (size_t j = 0, oj = 0; j < nvs.size(); ++j) {
                const bool oldCol = oj < vs.size() && nvs[j] == vs[oj];
                if (oldRow && oldCol) {
                    nQ[i][j] = Q[oi][oj];
                } else {
                    auto q = at(nus[i], nvs[j]);
                    if (!q) return q.error();
                    nQ[i][j] = *q;
                }
                if (oldCol) ++oj;
            }
            if (oldRow) ++oi;
        }
        us = std::move(nus);
        vs = std::move(nvs);
        Q = std::move(nQ);
    }
}

namespace {

Result<std::vector<double>> chordParams(const std::vector<Point3>& Q) {
    std::vector<double> d(Q.size(), 0.0);
    double D = 0;
    for (size_t k = 1; k < Q.size(); ++k) {
        d[k] = (Q[k] - Q[k - 1]).norm();
        if (!(d[k] > 0)) return withParam(Error("PARAM_TABLE_DUPLICATE"), "index", double(k));
        D += d[k];
    }
    std::vector<double> ub(Q.size(), 0.0);
    for (size_t k = 1; k + 1 < Q.size(); ++k) ub[k] = ub[k - 1] + d[k] / D;
    ub.back() = 1.0;
    return ub;
}

}

Result<Curve3> interpolatePoints(const std::vector<Point3>& points, const std::vector<double>& params) {
    if (points.size() < 2) return Error("PARAM_TABLE_TOO_FEW");
    std::vector<double> t;
    if (params.empty()) {
        auto ub = chordParams(points);
        if (!ub) return ub.error();
        t = *ub;
    } else {
        if (params.size() != points.size()) return Error("PARAM_TABLE_PARAMS");
        for (size_t k = 1; k < params.size(); ++k)
            if (!(params[k] > params[k - 1])) return withParam(Error("PARAM_TABLE_PARAMS"), "index", double(k));
        for (size_t k = 1; k < points.size(); ++k)
            if (!((points[k] - points[k - 1]).norm() > 0)) return withParam(Error("PARAM_TABLE_DUPLICATE"), "index", double(k));
        t = params;
    }
    Curve3 c = interpolateAt(t, points);
    if (c.P.empty()) return Error("PARAM_TABLE_PARAMS");
    if ((points.front() - points.back()).norm() == 0.0) c.closed = true;
    return c;
}

namespace {

std::vector<double> smoothKnots(const std::vector<double>& ub, int p, int n) {
    const int m = int(ub.size()) - 1;
    std::vector<double> U;
    for (int i = 0; i <= p; ++i) U.push_back(0.0);
    const double dd = double(m + 1) / double(n - p);
    for (int j = 1; j <= n - p - 1; ++j) {
        const int i = int(std::floor(j * dd));
        const double al = j * dd - i;
        U.push_back((1 - al) * ub[size_t(i - 1)] + al * ub[size_t(i)]);
    }
    for (int i = 0; i <= p; ++i) U.push_back(1.0);
    return U;
}

std::vector<Point3> leastSquaresPoles(const std::vector<double>& ub, const std::vector<Point3>& points, int p, int n,
                                      const std::vector<double>& U) {
    const int m = int(points.size()) - 1;
    const int ni = n - 2;
    std::vector<Point3> P(size_t(n), Point3::Zero());
    P.front() = points.front();
    P.back() = points.back();
    if (ni > 0) {
        const int w = p;
        std::vector<double> a(size_t(ni) * size_t(2 * w + 1), 0.0);
        std::vector<Point3> rhs(size_t(ni), Point3::Zero());
        double N[8];
        for (int k = 1; k < m; ++k) {
            const int sp = findSpan(U, p, n, ub[size_t(k)]);
            basisFuns(U, p, sp, ub[size_t(k)], N);
            Point3 r = points[size_t(k)];
            for (int j = 0; j <= p; ++j) {
                const int col = sp - p + j;
                if (col == 0) r -= N[j] * points.front();
                if (col == n - 1) r -= N[j] * points.back();
            }
            for (int a1 = 0; a1 <= p; ++a1) {
                const int r1 = sp - p + a1 - 1;
                if (r1 < 0 || r1 >= ni) continue;
                rhs[size_t(r1)] += N[a1] * r;
                for (int a2 = 0; a2 <= p; ++a2) {
                    const int r2 = sp - p + a2 - 1;
                    if (r2 < 0 || r2 >= ni || std::abs(r2 - r1) > w) continue;
                    a[size_t(r1) * size_t(2 * w + 1) + size_t(r2 - r1 + w)] += N[a1] * N[a2];
                }
            }
        }
        if (!solveBanded(ni, w, a, rhs)) return {};
        for (int i = 0; i < ni; ++i) P[size_t(i + 1)] = rhs[size_t(i)];
    }
    return P;
}

}

Result<Curve3> smoothPoints(const std::vector<Point3>& points, double tol) {
    if (badTolerance(tol)) return withParam(Error("PARAM_BAD_TOLERANCE"), "value", tol);
    if (points.size() < 2) return Error("PARAM_TABLE_TOO_FEW");
    auto ubr = chordParams(points);
    if (!ubr) return ubr.error();
    const std::vector<double>& ub = *ubr;
    const int m = int(points.size()) - 1;
    const int p = std::min(3, m);
    for (int n = p + 1;; n = std::min(2 * n, m + 1)) {
        if (n >= m + 1) {
            auto c = interpolatePoints(points);
            if (c && (points.front() - points.back()).norm() <= tol) c->closed = true;
            return c;
        }
        Curve3 c;
        c.p = p;
        c.U = smoothKnots(ub, p, n);
        c.P = leastSquaresPoles(ub, points, p, n, c.U);
        if (c.P.empty()) continue;
        double worst = 0;
        for (int k = 0; k <= m; ++k) worst = std::max(worst, (points[size_t(k)] - eval(c, ub[size_t(k)])).norm());
        if (worst <= tol) {
            c.deviation = worst;
            if ((points.front() - points.back()).norm() <= tol) {
                c.closed = true;
                c.P.back() = c.P.front();
            }
            return c;
        }
    }
}

namespace {

Result<std::pair<std::vector<double>, std::vector<double>>> gridParams(const std::vector<std::vector<Point3>>& rows) {
    if (rows.size() < 2 || rows[0].size() < 2) return Error("PARAM_TABLE_TOO_FEW");
    for (size_t i = 1; i < rows.size(); ++i)
        if (rows[i].size() != rows[0].size()) return withParam(Error("PARAM_TABLE_GRID"), "row", double(i));
    const size_t nu = rows.size(), nv = rows[0].size();
    std::vector<double> us(nu, 0.0), vs(nv, 0.0);
    for (size_t j = 0; j < nv; ++j) {
        std::vector<Point3> col(nu);
        for (size_t i = 0; i < nu; ++i) col[i] = rows[i][j];
        double D = 0;
        for (size_t i = 1; i < nu; ++i) D += (col[i] - col[i - 1]).norm();
        if (D <= 0) continue;
        double acc = 0;
        for (size_t i = 1; i < nu; ++i) acc += (col[i] - col[i - 1]).norm(), us[i] += acc / D;
    }
    for (size_t i = 0; i < nu; ++i) {
        double D = 0;
        for (size_t j = 1; j < nv; ++j) D += (rows[i][j] - rows[i][j - 1]).norm();
        if (D <= 0) continue;
        double acc = 0;
        for (size_t j = 1; j < nv; ++j) acc += (rows[i][j] - rows[i][j - 1]).norm(), vs[j] += acc / D;
    }
    auto normalize = [](std::vector<double>& t) -> size_t {
        if (!(t.back() > 0)) return 1;
        const double s = t.back();
        for (auto& x : t) x /= s;
        t.back() = 1.0;
        for (size_t k = 1; k < t.size(); ++k)
            if (!(t[k] > t[k - 1])) return k;
        return 0;
    };
    if (const size_t k = normalize(us))
        return Error("PARAM_TABLE_DUPLICATE").with("row", double(k)).with("detail", std::string("row"));
    if (const size_t k = normalize(vs))
        return Error("PARAM_TABLE_DUPLICATE").with("index", double(k)).with("detail", std::string("column"));
    return std::make_pair(std::move(us), std::move(vs));
}

std::vector<Point3> fitAlong(const std::vector<double>& t, const std::vector<Point3>& points, int p, int n,
                             const std::vector<double>& U) {
    if (n >= int(points.size())) return collocate(t, U, p, points);
    return leastSquaresPoles(t, points, p, n, U);
}

}

Result<Surface3> interpolateGrid(const std::vector<std::vector<Point3>>& rows) {
    auto params = gridParams(rows);
    if (!params) return params.error();
    const auto& [us, vs] = *params;
    const size_t nu = rows.size(), nv = rows[0].size();
    Surface3 s = interpolateTensor(us, vs, rows);
    if (s.P.empty()) return Error("PARAM_TABLE_GRID");
    s.closedU = s.closedV = true;
    for (size_t j = 0; j < nv; ++j)
        if ((rows[0][j] - rows[nu - 1][j]).norm() > 0) s.closedU = false;
    for (size_t i = 0; i < nu; ++i)
        if ((rows[i][0] - rows[i][nv - 1]).norm() > 0) s.closedV = false;
    return s;
}

Result<Surface3> smoothGrid(const std::vector<std::vector<Point3>>& rows, double tol) {
    if (badTolerance(tol)) return withParam(Error("PARAM_BAD_TOLERANCE"), "value", tol);
    auto params = gridParams(rows);
    if (!params) return params.error();
    const auto& [us, vs] = *params;
    const int mu = int(rows.size()) - 1, mv = int(rows[0].size()) - 1;
    const int pu = std::min(3, mu), pv = std::min(3, mv);
    bool nearU = true, nearV = true;
    for (int j = 0; j <= mv; ++j)
        if ((rows[0][size_t(j)] - rows[size_t(mu)][size_t(j)]).norm() > tol) nearU = false;
    for (int i = 0; i <= mu; ++i)
        if ((rows[size_t(i)][0] - rows[size_t(i)][size_t(mv)]).norm() > tol) nearV = false;
    for (int nU = pu + 1, nV = pv + 1;; nU = std::min(2 * nU, mu + 1), nV = std::min(2 * nV, mv + 1)) {
        if (nU >= mu + 1 && nV >= mv + 1) {
            auto s = interpolateGrid(rows);
            if (s) s->closedU = s->closedU || nearU, s->closedV = s->closedV || nearV;
            return s;
        }
        Surface3 s;
        s.pu = pu, s.pv = pv;
        s.nu = nU, s.nv = nV;
        s.Uu = nU >= mu + 1 ? averagedKnots(us, pu) : smoothKnots(us, pu, nU);
        s.Uv = nV >= mv + 1 ? averagedKnots(vs, pv) : smoothKnots(vs, pv, nV);
        std::vector<std::vector<Point3>> R(size_t(mu + 1));
        bool ok = true;
        for (int i = 0; i <= mu && ok; ++i) {
            R[size_t(i)] = fitAlong(vs, rows[size_t(i)], pv, nV, s.Uv);
            ok = !R[size_t(i)].empty();
        }
        s.P.assign(size_t(nU) * size_t(nV), Point3::Zero());
        for (int j = 0; j < nV && ok; ++j) {
            std::vector<Point3> col(size_t(mu + 1));
            for (int i = 0; i <= mu; ++i) col[size_t(i)] = R[size_t(i)][size_t(j)];
            const auto X = fitAlong(us, col, pu, nU, s.Uu);
            ok = !X.empty();
            for (int i = 0; i < nU && ok; ++i) s.P[size_t(i) * size_t(nV) + size_t(j)] = X[size_t(i)];
        }
        if (!ok) continue;
        double worst = 0;
        for (int i = 0; i <= mu; ++i)
            for (int j = 0; j <= mv; ++j) worst = std::max(worst, (rows[size_t(i)][size_t(j)] - eval(s, us[size_t(i)], vs[size_t(j)])).norm());
        if (worst > tol) continue;
        s.deviation = worst;
        if (nearU) {
            s.closedU = true;
            for (int j = 0; j < nV; ++j) s.P[size_t(nU - 1) * size_t(nV) + size_t(j)] = s.P[size_t(j)];
        }
        if (nearV) {
            s.closedV = true;
            for (int i = 0; i < nU; ++i) s.P[size_t(i) * size_t(nV) + size_t(nV - 1)] = s.P[size_t(i) * size_t(nV)];
        }
        return s;
    }
}

Result<PointTable> parsePointTable(const std::string& text, bool grid) {
    PointTable out;
    std::vector<std::vector<double>> values;
    std::vector<int> valueLines;
    std::vector<size_t> rowStarts{0};
    bool firstContent = true;
    int lineNo = 0;
    size_t pos = 0;
    bool lastEmpty = false;
    while (pos <= text.size()) {
        size_t end = text.find('\n', pos);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(pos, end - pos);
        pos = end + 1;
        ++lineNo;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (lineNo == 1 && line.size() >= 3 && line.compare(0, 3, "\xEF\xBB\xBF") == 0) line.erase(0, 3);
        const bool blank = line.find_first_not_of(" \t") == std::string::npos;
        if (blank) {
            if (grid && !values.empty() && !lastEmpty) rowStarts.push_back(values.size());
            lastEmpty = true;
            if (end == text.size()) break;
            continue;
        }
        lastEmpty = false;
        const bool semicolon = line.find(';') != std::string::npos;
        std::vector<std::string> cells;
        std::string cur;
        bool hadSep = false;
        for (char ch : line) {
            const bool sep = ch == ' ' || ch == '\t' || ch == ';' || (ch == ',' && !semicolon);
            if (sep) {
                if (!cur.empty()) cells.push_back(cur), cur.clear();
                hadSep = true;
            } else {
                cur += ch;
            }
        }
        (void)hadSep;
        if (!cur.empty()) cells.push_back(cur);
        std::vector<double> row;
        int badColumn = 0;
        for (size_t c = 0; c < cells.size(); ++c) {
            std::string s = cells[c];
            if (semicolon) std::replace(s.begin(), s.end(), ',', '.');
            double v = 0;
            const auto r = s.empty() ? ParseDoubleResult{s.data(), std::errc::invalid_argument}
                                     : parseDouble(s.data(), s.data() + s.size(), v);
            if (r.ec != std::errc() || r.ptr != s.data() + s.size() || !std::isfinite(v)) {
                badColumn = int(c) + 1;
                break;
            }
            row.push_back(v);
        }
        if (badColumn) {
            if (firstContent) {
                firstContent = false;
                out.header = true;
                if (end == text.size()) break;
                continue;
            }
            return Error("PARAM_TABLE_SYNTAX").with("line", double(lineNo)).with("column", double(badColumn));
        }
        firstContent = false;
        if (row.size() < 2 || row.size() > 4) return withParam(Error("PARAM_TABLE_COLUMNS"), "line", lineNo);
        if (out.columns == 0) out.columns = int(row.size());
        if (int(row.size()) != out.columns) return withParam(Error("PARAM_TABLE_COLUMNS"), "line", lineNo);
        values.push_back(row);
        valueLines.push_back(lineNo);
        if (int(values.size()) > PARAM_TABLE_MAX_POINTS) return Error("PARAM_TABLE_TOO_MANY");
        if (end == text.size()) break;
    }
    if (grid && out.columns == 4) return withParam(Error("PARAM_TABLE_COLUMNS"), "line", valueLines.empty() ? 0 : valueLines[0]);
    if (values.size() < 2) return Error("PARAM_TABLE_TOO_FEW");
    for (size_t k = 0; k < values.size(); ++k) {
        const auto& r = values[k];
        Point3 p;
        double t = 0;
        if (out.columns == 2) p = Point3(r[0], r[1], 0);
        else if (out.columns == 3) p = Point3(r[0], r[1], r[2]);
        else t = r[0], p = Point3(r[1], r[2], r[3]);
        out.points.push_back(p);
        out.lines.push_back(valueLines[k]);
        if (out.columns == 4) {
            if (!out.params.empty() && !(t > out.params.back())) return withParam(Error("PARAM_TABLE_PARAMS"), "line", valueLines[k]);
            out.params.push_back(t);
        }
    }
    if (grid) {
        if (rowStarts.back() == values.size()) rowStarts.pop_back();
        for (size_t r = 0; r < rowStarts.size(); ++r) {
            const size_t b = rowStarts[r], e = r + 1 < rowStarts.size() ? rowStarts[r + 1] : values.size();
            out.rows.emplace_back(out.points.begin() + long(b), out.points.begin() + long(e));
            if (out.rows.back().size() != out.rows.front().size())
                return withParam(Error("PARAM_TABLE_GRID"), "line", valueLines[b]);
        }
        if (out.rows.size() < 2 || out.rows.front().size() < 2) return Error("PARAM_TABLE_TOO_FEW");
    }
    return out;
}

}
