// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "solver/model.h"
#include "solver/dual.h"
#include "base_geom/geom2.h"

#include <algorithm>
#include <functional>
#include <cmath>
#include <limits>
#include <set>
#include <type_traits>

namespace construe::solver {

namespace {

template <class T>
struct V2 {
    T x, y;
};

template <class T>
V2<T> sub(const V2<T>& a, const V2<T>& b) {
    return {a.x - b.x, a.y - b.y};
}
template <class T>
T cross(const V2<T>& a, const V2<T>& b) {
    return a.x * b.y - a.y * b.x;
}
template <class T>
T dot(const V2<T>& a, const V2<T>& b) {
    return a.x * b.x + a.y * b.y;
}
template <class T>
T norm(const V2<T>& a) {
    return dsqrt(a.x * a.x + a.y * a.y);
}
template <class T>
T normEta(const V2<T>& a, double L) {
    const double e = ETA_REG * L;
    return dsqrt(a.x * a.x + a.y * a.y + T(e * e));
}
template <class T>
T signedDist(const V2<T>& P, const V2<T>& a, const V2<T>& b, double L) {
    const V2<T> d = sub(b, a);
    return cross(d, sub(P, a)) / normEta(d, L);
}

template <class T>
V2<T> pt(const T* x, int i) {
    return {x[i], x[i + 1]};
}

template <class T>
T ellipsePhi(const V2<T>& P, const V2<T>& o, const V2<T>& u, const T& bb, double L) {
    const auto w = sub(P, o);
    const auto a = normEta(u, L);
    const auto s = dot(w, u) / a;
    const auto t = cross(u, w) / a;
    const auto rho = dsqrt((s / a) * (s / a) + (t / bb) * (t / bb));
    return (rho - T(1.0)) * dsqrt(a * bb);
}

template <class T>
T ellipseResidual(const T* x, double L) {
    return ellipsePhi(pt(x, 0), pt(x, 2), V2<T>{x[4], x[5]}, x[6], L) / L;
}

template <class F>
struct GenImpl final : GenFn {
    F f;
    int n;
    GenImpl(F fn, int count) : f(std::move(fn)), n(count) {}
    double value(const double* x) const override { return f(x); }
    void gradient(const double* x, double* g) const override {
        Dual xs[DUAL_N];
        for (int i = 0; i < n; ++i) xs[i] = Dual::variable(x[i], i);
        const Dual r = f(static_cast<const Dual*>(xs));
        for (int i = 0; i < n; ++i) g[i] = r.d[i];
    }
};

template <class F>
Equation general(uint64_t owner, int k, std::vector<int> params, F f, int group = 1) {
    Equation e;
    e.group = group;
    e.owner = owner;
    e.k = k;
    e.kind = EqKind::General;
    const int n = static_cast<int>(params.size());
    e.params = std::move(params);
    e.fn = std::make_shared<GenImpl<F>>(std::move(f), n);
    return e;
}

Equation subst(uint64_t owner, int k, int i, int j, double c) {
    Equation e;
    e.owner = owner;
    e.k = k;
    e.kind = EqKind::Subst;
    e.i = i;
    e.j = j;
    e.c = c;
    return e;
}

Equation fixation(uint64_t owner, int k, int i, double c) {
    Equation e;
    e.owner = owner;
    e.k = k;
    e.kind = EqKind::Fixation;
    e.i = i;
    e.c = c;
    return e;
}

Equation rayFix(uint64_t owner, int k, std::pair<int, int> p, double cx, double cy, double tx, double ty, double L) {
    const double n = std::max(std::hypot(tx - cx, ty - cy), 1e-300), dx = (tx - cx) / n, dy = (ty - cy) / n;
    return general(owner, k, {p.first, p.second}, [=](const auto* x) { return ((x[0] - cx) * dy - (x[1] - cy) * dx) / L; });
}

struct CurveParams {
    bool arc = false;
    std::vector<int> p;
};

CurveParams curveParams(const Model& m, const ModelEntity& e) {
    CurveParams cp;
    auto [ox, oy] = m.pointParams(e.center);
    if (e.kind == EntityKind::Circle) {
        cp.p = {ox, oy, e.pr};
    } else {
        cp.arc = true;
        auto [sx, sy] = m.pointParams(e.start);
        cp.p = {ox, oy, sx, sy};
    }
    return cp;
}

template <class T>
T curveR(const T* x, int off, bool arc) {
    if (!arc) return x[off + 2];
    return norm(sub(pt(x, off + 2), pt(x, off)));
}

std::vector<int> lineParams(const Model& m, const ModelEntity& l) {
    auto [ax, ay] = m.pointParams(l.p1);
    auto [bx, by] = m.pointParams(l.p2);
    return {ax, ay, bx, by};
}

std::vector<int> ellipseParams(const Model& m, const ModelEntity& e) {
    auto [ox, oy] = m.pointParams(e.center);
    return {ox, oy, e.pux, e.puy, e.pb};
}

std::vector<int> concat(std::vector<int> a, const std::vector<int>& b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

constexpr int ELLIPSE_TANGENT_SAMPLES = 64;
constexpr int ELLIPSE_REFINE_ITER = 60;

struct Carrier {
    enum class Kind { Circle, Arc, Ellipse } kind = Kind::Circle;
    int off = 0;
    int size() const { return kind == Kind::Ellipse ? 5 : kind == Kind::Arc ? 4 : 3; }
};

Carrier carrierOf(const ModelEntity& e, int off) {
    Carrier c;
    c.off = off;
    c.kind = isEllipseKind(e.kind) ? Carrier::Kind::Ellipse : e.kind == EntityKind::Arc ? Carrier::Kind::Arc : Carrier::Kind::Circle;
    return c;
}

std::vector<int> carrierParams(const Model& m, const ModelEntity& e) {
    if (isEllipseKind(e.kind)) {
        auto [ox, oy] = m.pointParams(e.center);
        return {ox, oy, e.pux, e.puy, e.pb};
    }
    return curveParams(m, e).p;
}

template <class T>
T carrierPhi(const T* x, const Carrier& c, const V2<T>& P, double L) {
    const V2<T> o = pt(x, c.off);
    if (c.kind != Carrier::Kind::Ellipse) return norm(sub(P, o)) - curveR(x, c.off, c.kind == Carrier::Kind::Arc);
    return ellipsePhi(P, o, V2<T>{x[c.off + 2], x[c.off + 3]}, x[c.off + 4], L);
}

template <class T>
V2<T> carrierAt(const T* x, const Carrier& c, double tau, double L) {
    const V2<T> o = pt(x, c.off);
    const double ct = std::cos(tau), st = std::sin(tau);
    if (c.kind != Carrier::Kind::Ellipse) {
        const auto r = curveR(x, c.off, c.kind == Carrier::Kind::Arc);
        return {o.x + r * ct, o.y + r * st};
    }
    const V2<T> u{x[c.off + 2], x[c.off + 3]};
    const auto a = normEta(u, L);
    const auto bb = x[c.off + 4];
    return {o.x + u.x * ct - bb * (u.y / a) * st, o.y + u.y * ct + bb * (u.x / a) * st};
}

double extremumTau(const double* x, const Carrier& k, const Carrier& target, bool wantMax, double L) {
    auto f = [&](double tau) {
        const double v = carrierPhi(x, target, carrierAt(x, k, tau, L), L);
        return wantMax ? -v : v;
    };
    const int N = ELLIPSE_TANGENT_SAMPLES;
    int best = 0;
    double bestV = std::numeric_limits<double>::infinity();
    for (int i = 0; i < N; ++i) {
        const double v = f(2 * PI * i / N);
        if (v < bestV) bestV = v, best = i;
    }
    double lo = 2 * PI * (best - 1) / N, hi = 2 * PI * (best + 1) / N;
    const double gr = (std::sqrt(5.0) - 1) / 2;
    double x1 = hi - gr * (hi - lo), x2 = lo + gr * (hi - lo);
    double f1 = f(x1), f2 = f(x2);
    for (int it = 0; it < ELLIPSE_REFINE_ITER; ++it) {
        if (f1 < f2) {
            hi = x2, x2 = x1, f2 = f1;
            x1 = hi - gr * (hi - lo), f1 = f(x1);
        } else {
            lo = x1, x1 = x2, f1 = f2;
            x2 = lo + gr * (hi - lo), f2 = f(x2);
        }
    }
    return f1 < f2 ? x1 : x2;
}

constexpr int CURVE_DIST_SAMPLES = 256;
constexpr int ARC_GL_PANELS = 32;
constexpr int ELLIPSE_GL_POINTS = 8;

double argMin1(const std::function<double(double)>& f, double lo, double hi, bool periodic) {
    const int N = CURVE_DIST_SAMPLES;
    const double step = (hi - lo) / (periodic ? N : N - 1);
    int best = 0;
    double bestV = std::numeric_limits<double>::infinity();
    for (int i = 0; i < N; ++i) {
        const double v = f(lo + i * step);
        if (v < bestV) bestV = v, best = i;
    }
    double a = lo + (best - 1) * step, b = lo + (best + 1) * step;
    if (!periodic) a = std::max(a, lo), b = std::min(b, hi);
    const double gr = (std::sqrt(5.0) - 1) / 2;
    double x1 = b - gr * (b - a), x2 = a + gr * (b - a);
    double f1 = f(x1), f2 = f(x2);
    for (int it = 0; it < ELLIPSE_REFINE_ITER; ++it) {
        if (f1 < f2) {
            b = x2, x2 = x1, f2 = f1;
            x1 = b - gr * (b - a), f1 = f(x1);
        } else {
            a = x1, x1 = x2, f1 = f2;
            x2 = a + gr * (b - a), f2 = f(x2);
        }
    }
    const double t = f1 < f2 ? x1 : x2;
    return f(lo + best * step) < f(t) ? lo + best * step : t;
}

void ellipseTheta(const double* e, double th, Point2& Q, Point2& D) {
    const double ux = e[2], uy = e[3], b = e[4], a = std::max(std::hypot(ux, uy), 1e-300);
    const double wx = -b * uy / a, wy = b * ux / a, c = std::cos(th), s = std::sin(th);
    Q = Point2(e[0] + c * ux + s * wx, e[1] + c * uy + s * wy);
    D = Point2(-s * ux + c * wx, -s * uy + c * wy);
}

template <class T>
T ellipseThetaOf(const T* e, const V2<T>& P) {
    const V2<T> u{e[2], e[3]};
    const auto w = sub(P, pt(e, 0));
    const auto aa = dot(u, u);
    return datan2(cross(u, w) / (dsqrt(aa) * e[4]), dot(w, u) / aa);
}

template <class T>
T ellipseArcLength(const T* x) {
    static const double xi[ELLIPSE_GL_POINTS] = {-0.9602898564975363, -0.7966664774136267, -0.5255324099163290, -0.1834346424956498,
                                                 0.1834346424956498,  0.5255324099163290,  0.7966664774136267,  0.9602898564975363};
    static const double wi[ELLIPSE_GL_POINTS] = {0.1012285362903763, 0.2223810344533745, 0.3137066458778873, 0.3626837833783620,
                                                 0.3626837833783620, 0.3137066458778873, 0.2223810344533745, 0.1012285362903763};
    const T a = dsqrt(x[2] * x[2] + x[3] * x[3]), b = x[4];
    const T ts = ellipseThetaOf(x, pt(x, 5));
    T d = ellipseThetaOf(x, pt(x, 7)) - ts;
    while (value(d) <= 0) d = d + 2 * PI;
    while (value(d) > 2 * PI) d = d - 2 * PI;
    T sum = T(0.0);
    const T h = d / double(ARC_GL_PANELS);
    for (int k = 0; k < ARC_GL_PANELS; ++k)
        for (int i = 0; i < ELLIPSE_GL_POINTS; ++i) {
            const T th = ts + h * (k + (1 + xi[i]) / 2);
            const T sn = dsin(th), cs = dcos(th);
            sum = sum + wi[i] / 2 * dsqrt(a * a * sn * sn + b * b * cs * cs);
        }
    return sum * h;
}

spline::Flat splineWith(const spline::Flat& base, const double* x) {
    spline::Flat f = base;
    for (size_t i = 0; i < f.P.size(); ++i) f.P[i] = Point2(x[2 * i], x[2 * i + 1]);
    return f;
}

double splineLength(const spline::Flat& f) { return spline::length(f, f.a, f.b); }

struct DistRef {
    enum class Kind { Point, Line, Circle, Arc, Ellipse, Spline } kind = Kind::Point;
    int off = 0;
    std::shared_ptr<const spline::Flat> base;
    int size() const {
        switch (kind) {
            case Kind::Point: return 2;
            case Kind::Line: return 4;
            case Kind::Circle: return 3;
            case Kind::Arc: return 4;
            case Kind::Ellipse: return 5;
            case Kind::Spline: return 2 * static_cast<int>(base->P.size());
        }
        return 0;
    }
};

void curvePoint(const double* x, const DistRef& r, double param, Point2& Q, Point2& D) {
    if (r.kind == DistRef::Kind::Ellipse) {
        ellipseTheta(x + r.off, param, Q, D);
        return;
    }
    const spline::Flat f = splineWith(*r.base, x + r.off);
    Point2 dv[3];
    const double t = f.a + param * (f.b - f.a);
    spline::derivs(f, t, dv);
    Q = dv[0], D = dv[1];
}

struct DistForm {
    DistRef r0, r1;
    bool far = false, inside = false;
    double side = 1;
    int curves() const { return (r0.kind == DistRef::Kind::Ellipse ? 1 : 0) + 1; }
    double value(const double* x, const double* par, double L) const {
        Point2 Q1, D1, Q0, D0;
        if (r0.kind == DistRef::Kind::Ellipse) {
            curvePoint(x, r0, par[0], Q0, D0);
            curvePoint(x, r1, par[1], Q1, D1);
            return (Q1 - Q0).norm();
        }
        curvePoint(x, r1, par[0], Q1, D1);
        const double* a = x + r0.off;
        switch (r0.kind) {
            case DistRef::Kind::Point: return (Point2(a[0], a[1]) - Q1).norm();
            case DistRef::Kind::Line: {
                const Point2 A(a[0], a[1]), B(a[2], a[3]), d = B - A;
                const double dl = std::sqrt(d.squaredNorm() + ETA_REG * L * ETA_REG * L);
                return side * (d.x() * (Q1 - A).y() - d.y() * (Q1 - A).x()) / dl;
            }
            default: {
                const Point2 o(a[0], a[1]);
                const double R = r0.kind == DistRef::Kind::Circle ? a[2] : (Point2(a[2], a[3]) - o).norm();
                const double dd = (Q1 - o).norm();
                if (inside && side < 0) return R - dd;
                return far && !inside ? dd + R : dd - R;
            }
        }
    }
    double perp(const double* x, const double* par, int k, double L) const {
        Point2 Q1, D1;
        if (r0.kind == DistRef::Kind::Ellipse) {
            Point2 Q0, D0;
            curvePoint(x, r0, par[0], Q0, D0);
            curvePoint(x, r1, par[1], Q1, D1);
            const Point2 v = Q1 - Q0, D = k == 0 ? D0 : D1;
            return v.dot(D) / (L * std::max(D.norm(), 1e-300));
        }
        curvePoint(x, r1, par[0], Q1, D1);
        const double* a = x + r0.off;
        const double dn = std::max(D1.norm(), 1e-300);
        if (r0.kind == DistRef::Kind::Line) {
            const Point2 d = Point2(a[2], a[3]) - Point2(a[0], a[1]);
            return (d.x() * D1.y() - d.y() * D1.x()) / (std::max(d.norm(), 1e-300) * dn);
        }
        return (Q1 - Point2(a[0], a[1])).dot(D1) / (L * dn);
    }
    std::vector<double> start(const double* x, double L) const {
        const bool wantMax = far;
        auto range = [&](const DistRef& r) { return r.kind == DistRef::Kind::Ellipse ? 2 * PI : 1.0; };
        auto periodic = [&](const DistRef& r) { return r.kind == DistRef::Kind::Ellipse || r.base->periodic; };
        if (r0.kind == DistRef::Kind::Ellipse) {
            double p[2] = {0, 0};
            const int n = CURVE_DIST_SAMPLES / 4;
            double best = std::numeric_limits<double>::infinity();
            for (int i = 0; i < n; ++i)
                for (int j = 0; j < n; ++j) {
                    const double q[2] = {2 * PI * i / n, 2 * PI * j / n};
                    const double v = (wantMax ? -1 : 1) * value(x, q, L);
                    if (v < best) best = v, p[0] = q[0], p[1] = q[1];
                }
            for (int round = 0; round < 6; ++round)
                for (int k = 0; k < 2; ++k) {
                    auto f = [&](double t) {
                        double q[2] = {p[0], p[1]};
                        q[k] = t;
                        return (wantMax ? -1 : 1) * value(x, q, L);
                    };
                    const double span = 2 * PI / n * (round == 0 ? 2 : 0.5);
                    double lo = p[k] - span, hi = p[k] + span;
                    const double gr = (std::sqrt(5.0) - 1) / 2;
                    double x1 = hi - gr * (hi - lo), x2 = lo + gr * (hi - lo), f1 = f(x1), f2 = f(x2);
                    for (int it = 0; it < ELLIPSE_REFINE_ITER; ++it) {
                        if (f1 < f2) hi = x2, x2 = x1, f2 = f1, x1 = hi - gr * (hi - lo), f1 = f(x1);
                        else lo = x1, x1 = x2, f1 = f2, x2 = lo + gr * (hi - lo), f2 = f(x2);
                    }
                    const double t = f1 < f2 ? x1 : x2;
                    if (f(t) < f(p[k])) p[k] = t;
                }
            std::vector<double> out{p[0], p[1]};
            polish(x, L, out, false);
            return out;
        }
        auto f = [&](double t) {
            const double q[2] = {t, 0.0};
            return (wantMax ? -1 : 1) * value(x, q, L);
        };
        std::vector<double> out{argMin1(f, 0, range(r1), periodic(r1))};
        polish(x, L, out, !periodic(r1));
        return out;
    }
    void polish(const double* x, double L, std::vector<double>& out, bool clamp01) const {
        const int n = static_cast<int>(out.size());
        std::vector<double> p = out;
        p.resize(2, 0.0);
        polishSteps(x, L, p, n, clamp01);
        out.assign(p.begin(), p.begin() + n);
    }
    void polishSteps(const double* x, double L, std::vector<double>& p, int n, bool clamp01) const {
        auto norm2 = [&](const std::vector<double>& q) {
            double s = 0;
            for (int k = 0; k < n; ++k) s += perp(x, q.data(), k, L) * perp(x, q.data(), k, L);
            return s;
        };
        double cur = norm2(p);
        for (int it = 0; it < 8 && cur > 0; ++it) {
            const double h = 1e-6;
            double g[2] = {0, 0}, J[2][2] = {{0, 0}, {0, 0}};
            for (int k = 0; k < n; ++k) g[k] = perp(x, p.data(), k, L);
            for (int j = 0; j < n; ++j) {
                std::vector<double> qp = p, qm = p;
                qp[j] += h, qm[j] -= h;
                for (int k = 0; k < n; ++k) J[k][j] = (perp(x, qp.data(), k, L) - perp(x, qm.data(), k, L)) / (2 * h);
            }
            std::vector<double> q = p;
            if (n == 1) {
                if (J[0][0] == 0) return;
                q[0] -= g[0] / J[0][0];
            } else {
                const double det = J[0][0] * J[1][1] - J[0][1] * J[1][0];
                if (det == 0) return;
                q[0] -= (J[1][1] * g[0] - J[0][1] * g[1]) / det;
                q[1] -= (J[0][0] * g[1] - J[1][0] * g[0]) / det;
            }
            if (clamp01) q[0] = std::clamp(q[0], 0.0, 1.0);
            const double nxt = norm2(q);
            if (!(nxt < cur)) return;
            p = q, cur = nxt;
        }
    }
};

double distFormMeasure(const DistForm& f, const double* x, double L) {
    const auto p = f.start(x, L);
    const double par[2] = {p[0], p.size() > 1 ? p[1] : 0.0};
    return f.value(x, par, L);
}

bool distFormOf(const Model& m, const ConstraintSpec& c, DistForm& f, std::vector<int>& params) {
    if (c.type != ConstraintType::Distance || c.refs.size() != 2) return false;
    const auto i0 = m.entities.find(c.refs[0]), i1 = m.entities.find(c.refs[1]);
    if (i0 == m.entities.end() || i1 == m.entities.end()) return false;
    const ModelEntity& a = i0->second;
    const ModelEntity& b = i1->second;
    const bool ell = isEllipseKind(b.kind), spl = b.kind == EntityKind::BSpline;
    if (!(ell && a.kind != EntityKind::Line) && !spl) return false;
    params.clear();
    f.r0.off = 0;
    if (a.kind == EntityKind::Point) {
        f.r0.kind = DistRef::Kind::Point;
        auto [px, py] = m.pointParams(c.refs[0]);
        params = {px, py};
    } else if (a.kind == EntityKind::Line) {
        f.r0.kind = DistRef::Kind::Line;
        params = lineParams(m, a);
    } else if (isEllipseKind(a.kind)) {
        f.r0.kind = DistRef::Kind::Ellipse;
        params = ellipseParams(m, a);
    } else {
        const CurveParams cp = curveParams(m, a);
        f.r0.kind = cp.arc ? DistRef::Kind::Arc : DistRef::Kind::Circle;
        params = cp.p;
    }
    f.r1.off = static_cast<int>(params.size());
    if (ell) {
        f.r1.kind = DistRef::Kind::Ellipse;
        params = concat(params, ellipseParams(m, b));
    } else {
        f.r1.kind = DistRef::Kind::Spline;
        f.r1.base = b.curve;
        const int n = static_cast<int>(b.poles.size());
        for (size_t i = 0; i < b.curve->P.size(); ++i) {
            auto [qx, qy] = m.pointParams(b.poles[i % n]);
            params.push_back(qx);
            params.push_back(qy);
        }
    }
    f.far = c.far;
    f.inside = c.inside;
    f.side = c.branch ? c.branch->side : 1;
    return true;
}

double pathSum(const std::vector<std::pair<int, std::shared_ptr<const spline::Flat>>>& parts, const double* x) {
    double sum = 0;
    int o = 0;
    for (const auto& [k, curve] : parts) {
        if (k == 0) {
            sum += std::hypot(x[o + 2] - x[o], x[o + 3] - x[o + 1]);
            o += 4;
        } else if (k == 1) {
            const V2<double> s{x[o + 2] - x[o], x[o + 3] - x[o + 1]}, e{x[o + 4] - x[o], x[o + 5] - x[o + 1]};
            double al = datan2(cross(s, e), dot(s, e));
            if (al <= 0) al += 2 * PI;
            sum += norm(s) * al;
            o += 6;
        } else if (k == 2) {
            sum += ellipseArcLength(x + o);
            o += 9;
        } else {
            sum += splineLength(splineWith(*curve, x + o));
            o += static_cast<int>(2 * curve->P.size());
        }
    }
    return sum;
}

template <class T>
V2<T> carrierNormal(const T* x, const Carrier& c, const V2<T>& S, double L) {
    const V2<T> o = pt(x, c.off);
    const auto w = sub(S, o);
    if (c.kind != Carrier::Kind::Ellipse) {
        const auto n = normEta(w, L);
        return {w.x / n, w.y / n};
    }
    const V2<T> u{x[c.off + 2], x[c.off + 3]};
    const auto a = normEta(u, L);
    const auto bb = x[c.off + 4];
    const auto s = dot(w, u) / a, t = cross(u, w) / a;
    const auto gs = s / (a * a), gt = t / (bb * bb);
    const V2<T> g{gs * u.x / a - gt * u.y / a, gs * u.y / a + gt * u.x / a};
    const auto n = dsqrt(g.x * g.x + g.y * g.y) + T(1e-300);
    return {g.x / n, g.y / n};
}

struct SplineEnd {
    std::vector<EntityId> poles;
    double w[3] = {1, 1, 1};
    double c1 = 1, c2 = 0, q0 = 1, q1 = 1;
};

SplineEnd splineEnd(const ModelEntity& e, bool atStart) {
    const spline::Flat f = atStart ? *e.curve : spline::reversed(*e.curve);
    SplineEnd se;
    const int p = f.p;
    const int n = static_cast<int>(e.poles.size());
    const int k = std::min(3, n);
    for (int i = 0; i < k; ++i) {
        se.poles.push_back(atStart ? e.poles[i] : e.poles[n - 1 - i]);
        se.w[i] = f.w[i];
    }
    const auto& U = f.U;
    se.c1 = p / (U[p + 1] - U[1]);
    se.q0 = 1 / (U[p + 1] - U[1]);
    if (p >= 2) {
        se.c2 = p * (p - 1) / (U[p + 1] - U[2]);
        se.q1 = 1 / (U[p + 2] - U[2]);
    }
    if (p < 2) se.poles.resize(2);
    return se;
}

std::vector<int> splineEndParams(const Model& m, const SplineEnd& se) {
    std::vector<int> out;
    for (EntityId q : se.poles) {
        auto [qx, qy] = m.pointParams(q);
        out.push_back(qx);
        out.push_back(qy);
    }
    return out;
}

template <class T>
V2<T> leavingTangent(const T* x, int off) {
    return sub(pt(x, off + 2), pt(x, off));
}

template <class T>
T leavingCurvature(const T* x, int off, const SplineEnd& se, double L) {
    if (se.poles.size() < 3) return T(0.0);
    T hx[3], hy[3];
    for (int i = 0; i < 3; ++i) hx[i] = x[off + 2 * i] * se.w[i], hy[i] = x[off + 2 * i + 1] * se.w[i];
    const double W1 = se.c1 * (se.w[1] - se.w[0]);
    const double W2 = se.c2 * (se.q1 * (se.w[2] - se.w[1]) - se.q0 * (se.w[1] - se.w[0]));
    const V2<T> C{x[off], x[off + 1]};
    const V2<T> A1{se.c1 * (hx[1] - hx[0]), se.c1 * (hy[1] - hy[0])};
    const V2<T> A2{se.c2 * (se.q1 * (hx[2] - hx[1]) - se.q0 * (hx[1] - hx[0])), se.c2 * (se.q1 * (hy[2] - hy[1]) - se.q0 * (hy[1] - hy[0]))};
    const double W0 = se.w[0];
    const V2<T> C1{(A1.x - W1 * C.x) / W0, (A1.y - W1 * C.y) / W0};
    const V2<T> C2{(A2.x - 2.0 * W1 * C1.x - W2 * C.x) / W0, (A2.y - 2.0 * W1 * C1.y - W2 * C.y) / W0};
    const auto s = normEta(C1, L);
    return cross(C1, C2) / (s * s * s);
}

struct SplinePointFn final : GenFn {
    std::shared_ptr<const spline::Flat> base;
    int axis = 0;
    double L = 1;
    spline::Flat at(const double* x) const {
        spline::Flat f = *base;
        for (size_t i = 0; i < f.P.size(); ++i) f.P[i] = Point2(x[3 + 2 * i], x[4 + 2 * i]);
        return f;
    }
    double param(const double* x) const { return base->a + x[2] / L * (base->b - base->a); }
    double value(const double* x) const override {
        const Point2 C = spline::eval(at(x), param(x));
        return (C[axis] - x[axis]) / L;
    }
    void gradient(const double* x, double* g) const override {
        const spline::Flat f = at(x);
        const double t = param(x);
        const size_t n = 3 + 2 * f.P.size();
        for (size_t i = 0; i < n; ++i) g[i] = 0.0;
        g[axis] = -1.0 / L;
        Point2 d[3];
        spline::derivs(f, t, d);
        g[2] = d[1][axis] * (base->b - base->a) / (L * L);
        double R[spline::SPLINE_MAX_DEGREE + 1];
        const int i0 = spline::rationalBasis(f, t, R);
        for (int j = 0; j <= f.p; ++j) g[3 + 2 * (i0 + j) + axis] = R[j] / L;
    }
};

constexpr double CONTACT_FD_STEP = 1e-6;

struct NumericFn final : GenFn {
    std::function<double(const double*)> f;
    size_t n = 0;
    double h = 1e-6;
    double value(const double* x) const override { return f(x); }
    void gradient(const double* x, double* g) const override {
        std::vector<double> y(x, x + n);
        for (size_t i = 0; i < n; ++i) {
            const double xi = y[i];
            y[i] = xi + h;
            const double fp = f(y.data());
            y[i] = xi - h;
            const double fm = f(y.data());
            y[i] = xi;
            g[i] = (fp - fm) / (2 * h);
        }
    }
};

struct OffsetCurveFn final : GenFn {
    std::shared_ptr<const spline::Flat> O, S;
    double g = 0, gn = 0, u0 = 0, u1 = 1, d = 0, L = 1, h = 1e-6;
    int axis = 0, h0 = -1, h1 = -1;
    spline::Flat at(const std::shared_ptr<const spline::Flat>& base, const double* x) const {
        spline::Flat f = *base;
        for (size_t i = 0; i < f.P.size(); ++i) f.P[i] = Point2(x[2 * i], x[2 * i + 1]);
        return f;
    }
    double tauOf(const double* x) const {
        const double a = h0 >= 0 ? x[h0] / L : u0, b = h1 >= 0 ? x[h1] / L : u1;
        return S->a + (a + gn * (b - a)) * (S->b - S->a);
    }
    double value(const double* x) const override {
        const double* xs = x + 2 * O->P.size();
        return (spline::eval(at(O, x), g)[axis] - spline::offsetPoint(at(S, xs), tauOf(x), d)[axis]) / L;
    }
    void gradient(const double* x, double* gr) const override {
        const size_t no = 2 * O->P.size(), n = no + 2 * S->P.size() + (h0 >= 0 ? 1 : 0) + (h1 >= 0 ? 1 : 0);
        for (size_t i = 0; i < n; ++i) gr[i] = 0.0;
        const double tau = tauOf(x);
        for (int hk : {h0, h1}) {
            if (hk < 0) continue;
            std::vector<double> y(x, x + n);
            const double v = y[static_cast<size_t>(hk)];
            y[static_cast<size_t>(hk)] = v + h;
            const double fp = value(y.data());
            y[static_cast<size_t>(hk)] = v - h;
            const double fm = value(y.data());
            gr[hk] = (fp - fm) / (2 * h);
        }
        double R[spline::SPLINE_MAX_DEGREE + 1];
        const int i0 = spline::rationalBasis(at(O, x), g, R);
        for (int j = 0; j <= O->p; ++j) gr[2 * (i0 + j) + axis] = R[j] / L;
        std::vector<double> y(x + no, x + n);
        spline::Flat fs = at(S, y.data());
        const int s0 = spline::rationalBasis(fs, tau, R);
        for (int j = 0; j <= S->p; ++j)
            for (int c = 0; c < 2; ++c) {
                const size_t k = static_cast<size_t>(2 * (s0 + j) + c);
                const double v = y[k];
                y[k] = v + h;
                const double fp = spline::offsetPoint(at(S, y.data()), tau, d)[axis];
                y[k] = v - h;
                const double fm = spline::offsetPoint(at(S, y.data()), tau, d)[axis];
                y[k] = v;
                gr[no + k] = -(fp - fm) / (2 * h) / L;
            }
    }
};

struct ContactCurve {
    enum class Kind { Line, Circle, Arc, Ellipse, Spline } kind = Kind::Line;
    int off = 0;
    std::shared_ptr<const spline::Flat> base;
    bool hidden = false;
    double tEnd = 0;
    int size() const {
        switch (kind) {
            case Kind::Line: return 4;
            case Kind::Circle: return 3;
            case Kind::Arc: return 4;
            case Kind::Ellipse: return 5;
            case Kind::Spline: return (hidden ? 1 : 0) + 2 * static_cast<int>(base->P.size());
        }
        return 0;
    }
};

void contactLocal(const double* x, const ContactCurve& c, const Point2& P, double L, Point2& T, Point2& K) {
    const double* y = x + c.off;
    auto unit = [](const Point2& v) {
        const double n = v.norm();
        return n > 0 ? Point2(v / n) : Point2(Point2::Zero());
    };
    auto rot = [](const Point2& v) { return Point2(-v.y(), v.x()); };
    switch (c.kind) {
        case ContactCurve::Kind::Line:
            T = unit(Point2(y[2] - y[0], y[3] - y[1]));
            K = Point2::Zero();
            return;
        case ContactCurve::Kind::Circle:
        case ContactCurve::Kind::Arc: {
            const Point2 w = P - Point2(y[0], y[1]);
            const double r2 = std::max(w.squaredNorm(), 1e-300);
            T = unit(rot(w));
            K = -w / r2;
            return;
        }
        case ContactCurve::Kind::Ellipse: {
            const Point2 o(y[0], y[1]), u(y[2], y[3]);
            const double a = std::max(u.norm(), 1e-300 * L), b = y[4];
            const Point2 uh = u / a, vh = rot(uh);
            const Point2 w = P - o;
            const double sg = w.dot(uh) / a, tg = w.dot(vh) / b;
            const double rho = std::max(std::hypot(sg, tg), 1e-300);
            const double ct = sg / rho, st = tg / rho;
            const Point2 d1 = -a * st * uh + b * ct * vh, d2 = -a * ct * uh - b * st * vh;
            const double s1 = std::max(d1.norm(), 1e-300);
            T = d1 / s1;
            K = (d1.x() * d2.y() - d1.y() * d2.x()) / (s1 * s1 * s1) * rot(T);
            return;
        }
        case ContactCurve::Kind::Spline: {
            spline::Flat f = *c.base;
            const int o = c.hidden ? 1 : 0;
            for (size_t i = 0; i < f.P.size(); ++i) f.P[i] = Point2(y[o + 2 * i], y[o + 2 * i + 1]);
            const double t = c.hidden ? f.a + y[0] / L * (f.b - f.a) : c.tEnd;
            Point2 d[3];
            spline::derivs(f, t, d);
            const double s1 = std::max(d[1].norm(), 1e-300);
            T = d[1] / s1;
            K = (d[1].x() * d[2].y() - d[1].y() * d[2].x()) / (s1 * s1 * s1) * rot(T);
            return;
        }
    }
}

}

double Equation::residual(const std::vector<double>& x, double L) const {
    switch (kind) {
        case EqKind::Subst: return (x[i] - x[j] - c) / L;
        case EqKind::Fixation: return (x[i] - c) / L;
        case EqKind::General: {
            double stack[DUAL_N];
            std::vector<double> heap;
            double* buf = params.size() <= DUAL_N ? stack : (heap.resize(params.size()), heap.data());
            for (size_t s = 0; s < params.size(); ++s) buf[s] = x[params[s]];
            return fn->value(buf);
        }
    }
    return 0.0;
}

void Equation::gradient(const std::vector<double>& x, double L, std::vector<std::pair<int, double>>& out) const {
    out.clear();
    switch (kind) {
        case EqKind::Subst:
            out.push_back({i, 1.0 / L});
            out.push_back({j, -1.0 / L});
            return;
        case EqKind::Fixation: out.push_back({i, 1.0 / L}); return;
        case EqKind::General: {
            double bufS[DUAL_N], gS[DUAL_N];
            std::vector<double> bufH, gH;
            const bool big = params.size() > DUAL_N;
            if (big) bufH.resize(params.size()), gH.resize(params.size());
            double* buf = big ? bufH.data() : bufS;
            double* g = big ? gH.data() : gS;
            for (size_t s = 0; s < params.size(); ++s) buf[s] = x[params[s]];
            fn->gradient(buf, g);
            for (size_t s = 0; s < params.size(); ++s) {
                bool merged = false;
                for (auto& kv : out)
                    if (kv.first == params[s]) {
                        kv.second += g[s];
                        merged = true;
                    }
                if (!merged) out.push_back({params[s], g[s]});
            }
            return;
        }
    }
}

std::vector<int> Equation::allParams() const {
    if (kind == EqKind::Subst) return {i, j};
    if (kind == EqKind::Fixation) return {i};
    std::vector<int> v = params;
    std::sort(v.begin(), v.end());
    v.erase(std::unique(v.begin(), v.end()), v.end());
    return v;
}

double computeL(const Problem& p) {
    double minx = std::numeric_limits<double>::infinity(), miny = minx;
    double maxx = -minx, maxy = -minx;
    auto add = [&](double x, double y) {
        minx = std::min(minx, x);
        maxx = std::max(maxx, x);
        miny = std::min(miny, y);
        maxy = std::max(maxy, y);
    };
    for (const auto& [id, e] : p.entities()) {
        if (e.kind == EntityKind::Point) add(e.x, e.y);
        if (e.kind == EntityKind::Circle) {
            const auto& c = p.entities().at(e.center);
            add(c.x + e.r, c.y);
            add(c.x - e.r, c.y);
            add(c.x, c.y + e.r);
            add(c.x, c.y - e.r);
        }
        if (isEllipseKind(e.kind)) {
            const auto& c = p.entities().at(e.center);
            const double mr = std::max(std::hypot(e.ux, e.uy), e.b);
            add(c.x + mr, c.y);
            add(c.x - mr, c.y);
            add(c.x, c.y + mr);
            add(c.x, c.y - mr);
        }
    }
    double diag = 0.0;
    if (minx <= maxx) diag = std::hypot(maxx - minx, maxy - miny);
    double M = 0.0;
    for (const auto& [id, c] : p.constraints()) {
        if (!c.driving || !c.value) continue;
        switch (c.type) {
            case ConstraintType::Distance:
            case ConstraintType::Length:
            case ConstraintType::Radius:
            case ConstraintType::Diameter:
            case ConstraintType::ArcLength:
            case ConstraintType::SemiMajor:
            case ConstraintType::SemiMinor:
            case ConstraintType::PathLength: M = std::max(M, *c.value); break;
            case ConstraintType::DistanceX:
            case ConstraintType::DistanceY: M = std::max(M, std::abs(*c.value)); break;
            default: break;
        }
    }
    return std::max({L_MIN, diag, M});
}

std::vector<Equation> constraintEquations(const Model& m, const ConstraintSpec& c, const ValueOverrides* ov) {
    std::vector<Equation> eq;
    const double L = m.L;
    const uint64_t id = c.id;
    auto ent = [&](size_t i) -> const ModelEntity& { return m.entities.at(c.refs[i]); };
    auto val = [&]() {
        if (ov) {
            auto it = ov->value.find(id);
            if (it != ov->value.end()) return it->second;
        }
        return c.value.value_or(0.0);
    };
    auto target = [&]() -> const std::vector<double>& {
        if (ov) {
            auto it = ov->target.find(id);
            if (it != ov->target.end()) return it->second;
        }
        return c.target;
    };
    const Branch br = c.branch.value_or(Branch{});

    switch (c.type) {
        case ConstraintType::Coincident: {
            auto [px, py] = m.pointParams(c.refs[0]);
            auto [qx, qy] = m.pointParams(c.refs[1]);
            eq.push_back(subst(id, 0, px, qx, 0.0));
            eq.push_back(subst(id, 1, py, qy, 0.0));
            break;
        }
        case ConstraintType::Horizontal:
        case ConstraintType::Vertical: {
            const int slot = c.type == ConstraintType::Horizontal ? 1 : 0;
            if (c.refs.size() == 2 && ent(1).kind == EntityKind::Line) {
                const ModelEntity& l = ent(1);
                std::vector<int> params = {m.param(c.refs[0], slot), m.param(l.p1, slot), m.param(l.p2, slot)};
                eq.push_back(general(id, 0, params, [L](const auto* x) { return (2.0 * x[0] - x[1] - x[2]) / (2.0 * L); }));
                break;
            }
            EntityId a, b;
            if (c.refs.size() == 1) {
                a = ent(0).p1;
                b = ent(0).p2;
            } else {
                a = c.refs[0];
                b = c.refs[1];
            }
            eq.push_back(subst(id, 0, m.param(a, slot), m.param(b, slot), 0.0));
            break;
        }
        case ConstraintType::Parallel:
        case ConstraintType::Perpendicular: {
            const bool par = c.type == ConstraintType::Parallel;
            auto params = concat(lineParams(m, ent(0)), lineParams(m, ent(1)));
            eq.push_back(general(id, 0, params, [L, par](const auto* x) {
                const auto d1 = sub(pt(x, 2), pt(x, 0));
                const auto d2 = sub(pt(x, 6), pt(x, 4));
                const auto num = par ? cross(d1, d2) : dot(d1, d2);
                return num / (normEta(d1, L) * normEta(d2, L));
            }));
            break;
        }
        case ConstraintType::Tangent:
        case ConstraintType::Curvature:
            if (c.refs.size() == 3) {
                const ModelEntity& a = ent(0);
                const ModelEntity& b = ent(1);
                const EntityId P = c.refs[2];
                auto [px, py] = m.pointParams(P);
                const bool curv = c.type == ConstraintType::Curvature;
                const auto share = m.contactShare.find(id);
                const ConstraintId paramOwner = share != m.contactShare.end() ? share->second : id;
                const bool shared = share != m.contactShare.end();
                std::vector<Equation> onCurve;
                std::vector<int> params{px, py};
                std::vector<ContactCurve> cc(2);
                bool missing = false;
                for (int r = 0; r < 2; ++r) {
                    const ModelEntity& e = r == 0 ? a : b;
                    ContactCurve& k = cc[r];
                    k.off = static_cast<int>(params.size());
                    const auto pointIn = [&](EntityId q) { return q && m.rootOf(q) == m.rootOf(P); };
                    if (e.kind == EntityKind::BSpline) {
                        k.kind = ContactCurve::Kind::Spline;
                        k.base = e.curve;
                        const auto it = m.contactParam.find({paramOwner, r});
                        k.hidden = it != m.contactParam.end();
                        if (!k.hidden) {
                            if (!e.curve->periodic && pointIn(e.poles.front())) k.tEnd = e.curve->a;
                            else if (!e.curve->periodic && pointIn(e.poles.back())) k.tEnd = e.curve->b;
                            else missing = true;
                        }
                        std::vector<int> sp;
                        if (k.hidden) sp.push_back(it->second);
                        const int n = static_cast<int>(e.poles.size());
                        for (size_t i = 0; i < e.curve->P.size(); ++i) {
                            auto [qx, qy] = m.pointParams(e.poles[i % n]);
                            sp.push_back(qx);
                            sp.push_back(qy);
                        }
                        params = concat(params, sp);
                        if (k.hidden) {
                            for (int axis = 0; axis < 2; ++axis) {
                                auto fn = std::make_shared<SplinePointFn>();
                                fn->base = e.curve;
                                fn->axis = axis;
                                fn->L = L;
                                Equation q;
                                q.owner = id;
                                q.kind = EqKind::General;
                                q.params = concat({px, py}, sp);
                                q.fn = fn;
                                onCurve.push_back(q);
                            }
                        }
                        continue;
                    }
                    if (e.kind == EntityKind::Line) {
                        k.kind = ContactCurve::Kind::Line;
                        const auto lp = lineParams(m, e);
                        params = concat(params, lp);
                        if (!pointIn(e.p1) && !pointIn(e.p2))
                            onCurve.push_back(general(id, 0, concat({px, py}, lp),
                                                      [L](const auto* x) { return signedDist(pt(x, 0), pt(x, 2), pt(x, 4), L) / L; }));
                    } else if (isEllipseKind(e.kind)) {
                        k.kind = ContactCurve::Kind::Ellipse;
                        const auto ep = ellipseParams(m, e);
                        params = concat(params, ep);
                        if (e.kind == EntityKind::Ellipse || (!pointIn(e.start) && !pointIn(e.end)))
                            onCurve.push_back(general(id, 0, concat({px, py}, ep), [L](const auto* x) { return ellipseResidual(x, L); }));
                    } else {
                        const CurveParams cp = curveParams(m, e);
                        k.kind = cp.arc ? ContactCurve::Kind::Arc : ContactCurve::Kind::Circle;
                        params = concat(params, cp.p);
                        const bool arc = cp.arc;
                        if (!arc || (!pointIn(e.start) && !pointIn(e.end)))
                            onCurve.push_back(general(id, 0, concat({px, py}, cp.p), [L, arc](const auto* x) {
                                return (norm(sub(pt(x, 0), pt(x, 2))) - curveR(x, 2, arc)) / L;
                            }));
                    }
                }
                if (missing) break;
                auto fn = std::make_shared<NumericFn>();
                fn->n = params.size();
                fn->h = CONTACT_FD_STEP * L;
                fn->f = [cc, curv, L](const double* x) {
                    const Point2 Pp(x[0], x[1]);
                    Point2 T0, K0, T1, K1;
                    contactLocal(x, cc[0], Pp, L, T0, K0);
                    contactLocal(x, cc[1], Pp, L, T1, K1);
                    if (!curv) return T0.x() * T1.y() - T0.y() * T1.x();
                    const Point2 N1(-T1.y(), T1.x());
                    return (K0 - K1).dot(N1) * L;
                };
                Equation q;
                q.owner = id;
                q.k = 0;
                q.kind = EqKind::General;
                q.params = params;
                q.fn = fn;
                eq.push_back(q);
                if (shared) onCurve.clear();
                int kk = 1;
                for (auto& e : onCurve) {
                    e.k = kk++;
                    eq.push_back(e);
                }
                break;
            }
            if (ent(1).kind == EntityKind::BSpline) {
                const ModelEntity& a = ent(0);
                const ModelEntity& b = ent(1);
                auto endsOf = [](const ModelEntity& e) -> std::vector<EntityId> {
                    if (e.kind == EntityKind::Line) return {e.p1, e.p2};
                    if (e.kind == EntityKind::Arc) return {e.start, e.end};
                    return {e.poles.front(), e.poles.back()};
                };
                const auto ea = endsOf(a), eb = endsOf(b);
                int ia = -1, ib = -1;
                for (int i = 0; i < 2 && ia < 0; ++i)
                    for (int j = 0; j < 2 && ia < 0; ++j)
                        if (m.rootOf(ea[i]) == m.rootOf(eb[j])) ia = i, ib = j;
                if (ia < 0) {
                    double best = std::numeric_limits<double>::infinity();
                    for (int i = 0; i < 2; ++i)
                        for (int j = 0; j < 2; ++j) {
                            auto [ax, ay] = m.pointParams(ea[i]);
                            auto [bx, by] = m.pointParams(eb[j]);
                            const double d = std::hypot(m.x0[ax] - m.x0[bx], m.x0[ay] - m.x0[by]);
                            if (d < best) best = d, ia = i, ib = j;
                        }
                }
                const SplineEnd sb = splineEnd(b, ib == 0);
                const auto pb = splineEndParams(m, sb);
                const bool curv = c.type == ConstraintType::Curvature;
                if (a.kind == EntityKind::Line) {
                    if (curv) {
                        eq.push_back(general(id, 0, pb, [L, sb](const auto* x) { return leavingCurvature(x, 0, sb, L) * L; }));
                    } else {
                        auto params = concat(lineParams(m, a), pb);
                        eq.push_back(general(id, 0, params, [L](const auto* x) {
                            const auto d = sub(pt(x, 2), pt(x, 0));
                            const auto t = leavingTangent(x, 4);
                            return cross(d, t) / (normEta(d, L) * normEta(t, L));
                        }));
                    }
                } else if (a.kind == EntityKind::Arc) {
                    auto [ox, oy] = m.pointParams(a.center);
                    auto [sx, sy] = m.pointParams(a.start);
                    auto [jx, jy] = m.pointParams(ea[ia]);
                    if (curv) {
                        const double sign = ia == 0 ? 1.0 : -1.0;
                        auto params = concat({ox, oy, sx, sy}, pb);
                        eq.push_back(general(id, 0, params, [L, sb, sign](const auto* x) {
                            const auto R = normEta(sub(pt(x, 2), pt(x, 0)), L);
                            return (sign / R + leavingCurvature(x, 4, sb, L)) * L;
                        }));
                    } else {
                        auto params = concat({ox, oy, jx, jy}, pb);
                        eq.push_back(general(id, 0, params, [L](const auto* x) {
                            const auto r = sub(pt(x, 2), pt(x, 0));
                            const auto t = leavingTangent(x, 4);
                            return dot(r, t) / (normEta(r, L) * normEta(t, L));
                        }));
                    }
                } else {
                    const SplineEnd sa = splineEnd(a, ia == 0);
                    const auto pa = splineEndParams(m, sa);
                    const int off = static_cast<int>(pa.size());
                    auto params = concat(pa, pb);
                    if (curv) {
                        eq.push_back(general(id, 0, params, [L, sa, sb, off](const auto* x) {
                            return (leavingCurvature(x, 0, sa, L) + leavingCurvature(x, off, sb, L)) * L;
                        }));
                    } else {
                        eq.push_back(general(id, 0, params, [L, off](const auto* x) {
                            const auto t1 = leavingTangent(x, 0);
                            const auto t2 = leavingTangent(x, off);
                            return cross(t1, t2) / (normEta(t1, L) * normEta(t2, L));
                        }));
                    }
                }
                break;
            }
            {
            const ModelEntity& a = ent(0);
            const ModelEntity& b = ent(1);
            if (a.kind == EntityKind::Line && b.kind == EntityKind::Arc) {
                EntityId shared = 0;
                for (EntityId q : {b.start, b.end})
                    for (EntityId lp : {a.p1, a.p2})
                        if (!shared && m.rootOf(q) == m.rootOf(lp)) shared = q;
                if (shared) {
                    auto [ox, oy] = m.pointParams(b.center);
                    auto [sx, sy] = m.pointParams(shared);
                    auto params = concat(lineParams(m, a), std::vector<int>{ox, oy, sx, sy});
                    eq.push_back(general(id, 0, params, [L](const auto* x) {
                        const auto d = sub(pt(x, 2), pt(x, 0));
                        const auto len = norm(d);
                        return dot(sub(pt(x, 6), pt(x, 4)), d) / (len * L + 1e-300);
                    }));
                    break;
                }
            }
            auto endsOf = [](const ModelEntity& e) -> std::vector<EntityId> {
                if (e.kind == EntityKind::Line) return {e.p1, e.p2};
                if (e.kind == EntityKind::Arc || e.kind == EntityKind::EllipseArc) return {e.start, e.end};
                return {};
            };
            if (a.kind == EntityKind::EllipseArc || b.kind == EntityKind::EllipseArc) {
                EntityId shared = 0;
                for (EntityId q : endsOf(a.kind == EntityKind::Line ? b : a))
                    for (EntityId q2 : endsOf(a.kind == EntityKind::Line ? a : b))
                        if (!shared && m.rootOf(q) == m.rootOf(q2)) shared = q;
                if (shared) {
                    auto [sx, sy] = m.pointParams(shared);
                    if (a.kind == EntityKind::Line) {
                        const Carrier cb = carrierOf(b, 4);
                        auto params = concat(concat(lineParams(m, a), carrierParams(m, b)), std::vector<int>{sx, sy});
                        const int so = 4 + cb.size();
                        eq.push_back(general(id, 0, params, [L, cb, so](const auto* x) {
                            const auto d = sub(pt(x, 2), pt(x, 0));
                            const auto n = carrierNormal(x, cb, pt(x, so), L);
                            return dot(n, d) / normEta(d, L);
                        }));
                    } else {
                        const Carrier c1 = carrierOf(a, 0), c2 = carrierOf(b, carrierOf(a, 0).size());
                        auto params = concat(concat(carrierParams(m, a), carrierParams(m, b)), std::vector<int>{sx, sy});
                        const int so = c1.size() + c2.size();
                        eq.push_back(general(id, 0, params, [L, c1, c2, so](const auto* x) {
                            const auto S = pt(x, so);
                            return cross(carrierNormal(x, c1, S, L), carrierNormal(x, c2, S, L));
                        }));
                    }
                    break;
                }
            }
            if (a.kind != EntityKind::Line && (isEllipseKind(a.kind) || isEllipseKind(b.kind))) {
                const Carrier c1 = carrierOf(a, 0), c2 = carrierOf(b, carrierOf(a, 0).size());
                auto params = concat(carrierParams(m, a), carrierParams(m, b));
                const int n = static_cast<int>(params.size());
                const Contact contact = br.contact;
                eq.push_back(general(id, 0, params, [L, c1, c2, n, contact](const auto* x) {
                    double v[DUAL_N];
                    for (int i = 0; i < n; ++i) v[i] = value(x[i]);
                    const bool overK2 = contact == Contact::Internal1;
                    const Carrier& k = overK2 ? c2 : c1;
                    const Carrier& target = overK2 ? c1 : c2;
                    const double tau = extremumTau(v, k, target, contact != Contact::External, L);
                    return carrierPhi(x, target, carrierAt(x, k, tau, L), L) / L;
                }));
                break;
            }
            if (a.kind == EntityKind::Line && isEllipseKind(b.kind)) {
                auto params = concat(lineParams(m, a), ellipseParams(m, b));
                const double side = br.side;
                eq.push_back(general(id, 0, params, [L, side](const auto* x) {
                    using T = std::remove_cv_t<std::remove_reference_t<decltype(x[0])>>;
                    const auto d = sub(pt(x, 2), pt(x, 0));
                    const auto dl = normEta(d, L);
                    const V2<T> n{-d.y / dl, d.x / dl};
                    const V2<T> u{x[6], x[7]};
                    const auto au = normEta(u, L);
                    const auto nu = dot(n, u);
                    const auto nv = x[8] * cross(u, n) / au;
                    const auto h = dsqrt(nu * nu + nv * nv);
                    return (signedDist(pt(x, 4), pt(x, 0), pt(x, 2), L) - side * h) / L;
                }));
                break;
            }
            if (a.kind == EntityKind::Line) {
                const CurveParams cp = curveParams(m, b);
                auto params = concat(lineParams(m, a), cp.p);
                const double side = br.side;
                const bool arc = cp.arc;
                eq.push_back(general(id, 0, params, [L, side, arc](const auto* x) {
                    const auto sd = signedDist(pt(x, 4), pt(x, 0), pt(x, 2), L);
                    return (sd - side * curveR(x, 4, arc)) / L;
                }));
            } else {
                if (a.kind == EntityKind::Arc && b.kind == EntityKind::Arc) {
                    EntityId shared = 0;
                    for (EntityId q : {a.start, a.end})
                        for (EntityId q2 : {b.start, b.end})
                            if (!shared && m.rootOf(q) == m.rootOf(q2)) shared = q;
                    if (shared) {
                        auto [o1x, o1y] = m.pointParams(a.center);
                        auto [sx, sy] = m.pointParams(shared);
                        auto [o2x, o2y] = m.pointParams(b.center);
                        eq.push_back(general(id, 0, {o1x, o1y, sx, sy, o2x, o2y}, [L](const auto* x) {
                            const auto u = sub(pt(x, 2), pt(x, 0));
                            const auto v = sub(pt(x, 4), pt(x, 2));
                            return cross(u, v) / (norm(u) * L + 1e-300);
                        }));
                        break;
                    }
                }
                const CurveParams c1 = curveParams(m, a), c2 = curveParams(m, b);
                const int off2 = static_cast<int>(c1.p.size());
                auto params = concat(c1.p, c2.p);
                const Contact contact = br.contact;
                const bool arc1 = c1.arc, arc2 = c2.arc;
                eq.push_back(general(id, 0, params, [L, contact, arc1, arc2, off2](const auto* x) {
                    const auto delta = norm(sub(pt(x, off2), pt(x, 0)));
                    const auto r1 = curveR(x, 0, arc1);
                    const auto r2 = curveR(x, off2, arc2);
                    if (contact == Contact::External) return (delta - (r1 + r2)) / L;
                    if (contact == Contact::Internal1) return (delta - (r1 - r2)) / L;
                    return (delta - (r2 - r1)) / L;
                }));
            }
            break;
        }
        case ConstraintType::Equal: {
            const ModelEntity& a = ent(0);
            const ModelEntity& b = ent(1);
            if (a.kind == EntityKind::Line) {
                auto params = concat(lineParams(m, a), lineParams(m, b));
                eq.push_back(general(id, 0, params, [L](const auto* x) {
                    return (norm(sub(pt(x, 2), pt(x, 0))) - norm(sub(pt(x, 6), pt(x, 4)))) / L;
                }));
            } else if (a.kind == EntityKind::Circle && b.kind == EntityKind::Circle) {
                eq.push_back(subst(id, 0, a.pr, b.pr, 0.0));
            } else if (isEllipseKind(a.kind)) {
                eq.push_back(subst(id, 0, a.pux, b.pux, 0.0));
                eq.push_back(subst(id, 1, a.puy, b.puy, 0.0));
                eq.push_back(subst(id, 2, a.pb, b.pb, 0.0));
            } else {
                const CurveParams c1 = curveParams(m, a), c2 = curveParams(m, b);
                const int off2 = static_cast<int>(c1.p.size());
                const bool arc1 = c1.arc, arc2 = c2.arc;
                eq.push_back(general(id, 0, concat(c1.p, c2.p), [L, arc1, arc2, off2](const auto* x) {
                    return (curveR(x, 0, arc1) - curveR(x, off2, arc2)) / L;
                }));
            }
            break;
        }
        case ConstraintType::Concentric: {
            auto [ax, ay] = m.pointParams(ent(0).center);
            auto [bx, by] = m.pointParams(ent(1).center);
            eq.push_back(subst(id, 0, ax, bx, 0.0));
            eq.push_back(subst(id, 1, ay, by, 0.0));
            break;
        }
        case ConstraintType::PointOnObject: {
            auto [px, py] = m.pointParams(c.refs[0]);
            const ModelEntity& o = ent(1);
            if (o.kind == EntityKind::BSpline) {
                auto it = m.curveParam.find(id);
                if (it == m.curveParam.end()) break;
                std::vector<int> params{px, py, it->second};
                const int n = static_cast<int>(o.poles.size());
                for (size_t i = 0; i < o.curve->P.size(); ++i) {
                    auto [qx, qy] = m.pointParams(o.poles[i % n]);
                    params.push_back(qx);
                    params.push_back(qy);
                }
                for (int axis = 0; axis < 2; ++axis) {
                    auto fn = std::make_shared<SplinePointFn>();
                    fn->base = o.curve;
                    fn->axis = axis;
                    fn->L = L;
                    Equation e;
                    e.owner = id;
                    e.k = axis;
                    e.kind = EqKind::General;
                    e.params = params;
                    e.fn = fn;
                    eq.push_back(e);
                }
                break;
            }
            if (o.kind == EntityKind::Line) {
                eq.push_back(general(id, 0, concat({px, py}, lineParams(m, o)),
                                     [L](const auto* x) { return signedDist(pt(x, 0), pt(x, 2), pt(x, 4), L) / L; }));
            } else if (isEllipseKind(o.kind)) {
                eq.push_back(general(id, 0, concat({px, py}, ellipseParams(m, o)), [L](const auto* x) {
                    return ellipseResidual(x, L);
                }));
            } else {
                const CurveParams cp = curveParams(m, o);
                const bool arc = cp.arc;
                eq.push_back(general(id, 0, concat({px, py}, cp.p), [L, arc](const auto* x) {
                    return (norm(sub(pt(x, 0), pt(x, 2))) - curveR(x, 2, arc)) / L;
                }));
            }
            break;
        }
        case ConstraintType::CarrierJoint: {
            auto [px, py] = m.pointParams(c.refs[0]);
            auto [qx, qy] = m.pointParams(c.refs[1]);
            auto [zx, zy] = m.pointParams(ent(2).center);
            eq.push_back(general(id, 0, {px, py, qx, qy, zx, zy}, [L](const auto* x) {
                const auto q = sub(pt(x, 2), pt(x, 4));
                return cross(sub(pt(x, 0), pt(x, 4)), q) / (norm(q) * L);
            }));
            break;
        }
        case ConstraintType::Midpoint: {
            auto [px, py] = m.pointParams(c.refs[0]);
            if (ent(1).kind == EntityKind::Arc) {
                const ModelEntity& a = ent(1);
                auto [cx, cy] = m.pointParams(a.center);
                auto [sx, sy] = m.pointParams(a.start);
                auto [ex, ey] = m.pointParams(a.end);
                const std::vector<int> ap{px, py, cx, cy, sx, sy, ex, ey};
                eq.push_back(general(id, 0, ap, [L](const auto* x) { return (norm(sub(pt(x, 0), pt(x, 2))) - norm(sub(pt(x, 4), pt(x, 2)))) / L; }));
                eq.push_back(general(id, 1, ap, [L](const auto* x) { return (norm(sub(pt(x, 0), pt(x, 4))) - norm(sub(pt(x, 0), pt(x, 6)))) / L; }));
                break;
            }
            auto params = concat({px, py}, lineParams(m, ent(1)));
            eq.push_back(general(id, 0, params, [L](const auto* x) { return (2.0 * x[0] - x[2] - x[4]) / (2.0 * L); }));
            eq.push_back(general(id, 1, params, [L](const auto* x) { return (2.0 * x[1] - x[3] - x[5]) / (2.0 * L); }));
            break;
        }
        case ConstraintType::Symmetric: {
            if (isEllipseKind(ent(0).kind)) {
                const ModelEntity& E = ent(0);
                const ModelEntity& F = ent(1);
                auto params = concat({E.pux, E.puy, F.pux, F.puy}, lineParams(m, ent(2)));
                double sigma = 1.0;
                if (!m.x0.empty()) {
                    std::vector<double> x0;
                    for (int i : params) x0.push_back(m.x0[size_t(i)]);
                    const double dx = x0[6] - x0[4], dy = x0[7] - x0[5];
                    const double dd = dx * dx + dy * dy + L * L * 1e-12;
                    const double k = 2.0 * (x0[0] * dx + x0[1] * dy) / dd;
                    const double rx = k * dx - x0[0], ry = k * dy - x0[1];
                    if (x0[2] * rx + x0[3] * ry < 0) sigma = -1.0;
                }
                for (int axis = 0; axis < 2; ++axis)
                    eq.push_back(general(id, axis, params, [L, axis, sigma](const auto* x) {
                        const auto d = sub(pt(x, 6), pt(x, 4));
                        const auto dd = dot(d, d) + L * L * 1e-12;
                        const auto k = 2.0 * (x[0] * d.x + x[1] * d.y) / dd;
                        return axis == 0 ? (x[2] - sigma * (k * d.x - x[0])) / L : (x[3] - sigma * (k * d.y - x[1])) / L;
                    }));
                eq.push_back(subst(id, 2, F.pb, E.pb, 0.0));
                break;
            }
            auto [px, py] = m.pointParams(c.refs[0]);
            auto [qx, qy] = m.pointParams(c.refs[1]);
            auto params = concat({px, py, qx, qy}, lineParams(m, ent(2)));
            eq.push_back(general(id, 0, params, [L](const auto* x) {
                using T = std::remove_cv_t<std::remove_reference_t<decltype(x[0])>>;
                const V2<T> M{(x[0] + x[2]) * 0.5, (x[1] + x[3]) * 0.5};
                return signedDist(M, pt(x, 4), pt(x, 6), L) / L;
            }));
            eq.push_back(general(id, 1, params, [L](const auto* x) {
                const auto d = sub(pt(x, 6), pt(x, 4));
                return dot(d, sub(pt(x, 2), pt(x, 0))) / (normEta(d, L) * L);
            }));
            break;
        }
        case ConstraintType::Fix: {
            const auto& t = target();
            const ModelEntity& e = ent(0);
            if (e.kind == EntityKind::Point) {
                eq.push_back(fixation(id, 0, e.px, t[0]));
                eq.push_back(fixation(id, 1, e.py, t[1]));
            } else if (isEllipseKind(e.kind)) {
                auto [ox, oy] = m.pointParams(e.center);
                eq.push_back(fixation(id, 0, ox, t[0]));
                eq.push_back(fixation(id, 1, oy, t[1]));
                eq.push_back(fixation(id, 2, e.pux, t[2]));
                eq.push_back(fixation(id, 3, e.puy, t[3]));
                eq.push_back(fixation(id, 4, e.pb, t[4]));
                if (e.kind == EntityKind::EllipseArc) {
                    eq.push_back(rayFix(id, 5, m.pointParams(e.start), t[0], t[1], t[5], t[6], L));
                    eq.push_back(rayFix(id, 6, m.pointParams(e.end), t[0], t[1], t[7], t[8], L));
                }
            } else if (e.kind == EntityKind::Line) {
                auto [ax, ay] = m.pointParams(e.p1);
                auto [bx, by] = m.pointParams(e.p2);
                eq.push_back(fixation(id, 0, ax, t[0]));
                eq.push_back(fixation(id, 1, ay, t[1]));
                eq.push_back(fixation(id, 2, bx, t[2]));
                eq.push_back(fixation(id, 3, by, t[3]));
            } else if (e.kind == EntityKind::Arc) {
                auto [ox, oy] = m.pointParams(e.center);
                auto [sx, sy] = m.pointParams(e.start);
                eq.push_back(fixation(id, 0, ox, t[0]));
                eq.push_back(fixation(id, 1, oy, t[1]));
                eq.push_back(fixation(id, 2, sx, t[2]));
                eq.push_back(fixation(id, 3, sy, t[3]));
                eq.push_back(rayFix(id, 4, m.pointParams(e.end), t[0], t[1], t[4], t[5], L));
            } else {
                auto [ox, oy] = m.pointParams(e.center);
                eq.push_back(fixation(id, 0, ox, t[0]));
                eq.push_back(fixation(id, 1, oy, t[1]));
                eq.push_back(fixation(id, 2, e.pr, t[2]));
            }
            break;
        }
        case ConstraintType::Distance: {
            const double v = val();
            const ModelEntity& a0 = ent(0);
            const ModelEntity& o = ent(1);
            const bool far = c.far;
            if (o.kind == EntityKind::Ellipse || o.kind == EntityKind::EllipseArc) {
                if (a0.kind == EntityKind::Line) {
                    const double side = br.side;
                    eq.push_back(general(id, 0, concat(lineParams(m, a0), ellipseParams(m, o)), [L, v, side, far](const auto* x) {
                        using T = std::remove_cv_t<std::remove_reference_t<decltype(x[0])>>;
                        const auto d = sub(pt(x, 2), pt(x, 0));
                        const auto dl = normEta(d, L);
                        const V2<T> n{-d.y / dl, d.x / dl};
                        const V2<T> u{x[6], x[7]};
                        const auto nu = dot(n, u), nv = x[8] * cross(u, n) / normEta(u, L);
                        const auto h = dsqrt(nu * nu + nv * nv);
                        const auto sd = side * signedDist(pt(x, 4), pt(x, 0), pt(x, 2), L);
                        return far ? (sd + h - v) / L : (sd - h - v) / L;
                    }));
                    break;
                }
            }
            {
                DistForm f;
                std::vector<int> params;
                if (distFormOf(m, c, f, params)) {
                    const int nc = f.r0.kind == DistRef::Kind::Ellipse ? 2 : 1;
                    std::vector<int> hidden;
                    for (int r = 0; r < 2; ++r)
                        if (auto it = m.distParam.find({id, r}); it != m.distParam.end()) hidden.push_back(it->second);
                    if (static_cast<int>(hidden.size()) != nc) break;
                    const int nx = static_cast<int>(params.size());
                    params = concat(params, hidden);
                    auto add = [&](int k, std::function<double(const double*)> fn) {
                        auto nf = std::make_shared<NumericFn>();
                        nf->n = params.size();
                        nf->h = CONTACT_FD_STEP * L;
                        nf->f = std::move(fn);
                        Equation q;
                        q.owner = id;
                        q.k = k;
                        q.kind = EqKind::General;
                        q.params = params;
                        q.fn = nf;
                        eq.push_back(q);
                    };
                    add(0, [f, nx, nc, L, v](const double* x) {
                        double par[2] = {x[nx] / L, nc == 2 ? x[nx + 1] / L : 0.0};
                        return (f.value(x, par, L) - v) / L;
                    });
                    for (int k = 0; k < nc; ++k)
                        add(1 + k, [f, nx, nc, L, k](const double* x) {
                            double par[2] = {x[nx] / L, nc == 2 ? x[nx + 1] / L : 0.0};
                            return f.perp(x, par, k, L);
                        });
                    break;
                }
            }
            if (o.kind == EntityKind::Circle || o.kind == EntityKind::Arc) {
                const CurveParams cc = curveParams(m, o);
                const bool arc = cc.arc;
                const double side = br.side;
                if (a0.kind == EntityKind::Point) {
                    auto [px, py] = m.pointParams(c.refs[0]);
                    eq.push_back(general(id, 0, concat({px, py}, cc.p), [L, v, side, arc, far](const auto* x) {
                        const auto d = norm(sub(pt(x, 2), pt(x, 0)));
                        const auto r = curveR(x, 2, arc);
                        return far ? (d + r - v) / L : (side * (d - r) - v) / L;
                    }));
                } else if (a0.kind == EntityKind::Line) {
                    eq.push_back(general(id, 0, concat(lineParams(m, a0), cc.p), [L, v, side, arc, far](const auto* x) {
                        const auto sd = signedDist(pt(x, 4), pt(x, 0), pt(x, 2), L);
                        const auto r = curveR(x, 4, arc);
                        return far ? (side * sd + r - v) / L : (side * sd - r - v) / L;
                    }));
                } else {
                    const CurveParams c1 = curveParams(m, a0);
                    const int off2 = static_cast<int>(c1.p.size());
                    const bool arc1 = c1.arc;
                    const bool inside = c.inside;
                    eq.push_back(general(id, 0, concat(c1.p, cc.p), [L, v, arc1, arc, off2, far, inside, side](const auto* x) {
                        const auto delta = norm(sub(pt(x, off2), pt(x, 0)));
                        const auto r1 = curveR(x, 0, arc1);
                        const auto r2 = curveR(x, off2, arc);
                        if (inside) return far ? (side * (r2 - r1) + delta - v) / L : (side * (r2 - r1) - delta - v) / L;
                        return far ? (delta + r1 + r2 - v) / L : (delta - r1 - r2 - v) / L;
                    }));
                }
                break;
            }
            if (a0.kind == EntityKind::Line) {
                const double side = br.side;
                eq.push_back(general(id, 0, concat(lineParams(m, a0), lineParams(m, o)), [L, v, side](const auto* x) {
                    const auto mid = decltype(pt(x, 0)){(x[0] + x[2]) * 0.5, (x[1] + x[3]) * 0.5};
                    return (signedDist(mid, pt(x, 4), pt(x, 6), L) - side * v) / L;
                }));
                break;
            }
            auto [px, py] = m.pointParams(c.refs[0]);
            if (o.kind == EntityKind::Point) {
                auto [qx, qy] = m.pointParams(c.refs[1]);
                eq.push_back(general(id, 0, {px, py, qx, qy},
                                     [L, v](const auto* x) { return (norm(sub(pt(x, 2), pt(x, 0))) - v) / L; }));
            } else {
                const double side = br.side;
                eq.push_back(general(id, 0, concat({px, py}, lineParams(m, o)), [L, v, side](const auto* x) {
                    return (signedDist(pt(x, 0), pt(x, 2), pt(x, 4), L) - side * v) / L;
                }));
            }
            break;
        }
        case ConstraintType::DistanceX:
        case ConstraintType::DistanceY: {
            const int slot = c.type == ConstraintType::DistanceX ? 0 : 1;
            eq.push_back(subst(id, 0, m.param(c.refs[1], slot), m.param(c.refs[0], slot), val()));
            break;
        }
        case ConstraintType::Length: {
            const double v = val();
            const ModelEntity& e = ent(0);
            if (e.kind == EntityKind::BSpline) {
                std::vector<int> params;
                const int n = static_cast<int>(e.poles.size());
                for (size_t i = 0; i < e.curve->P.size(); ++i) {
                    auto [qx, qy] = m.pointParams(e.poles[i % n]);
                    params.push_back(qx);
                    params.push_back(qy);
                }
                auto nf = std::make_shared<NumericFn>();
                nf->n = params.size();
                nf->h = CONTACT_FD_STEP * L;
                const auto base = e.curve;
                nf->f = [base, L, v](const double* x) { return (splineLength(splineWith(*base, x)) - v) / L; };
                Equation q;
                q.owner = id;
                q.k = 0;
                q.kind = EqKind::General;
                q.params = params;
                q.fn = nf;
                eq.push_back(q);
                break;
            }
            eq.push_back(general(id, 0, lineParams(m, e),
                                 [L, v](const auto* x) { return (norm(sub(pt(x, 2), pt(x, 0))) - v) / L; }));
            break;
        }
        case ConstraintType::Radius:
        case ConstraintType::Diameter: {
            const double v = c.type == ConstraintType::Radius ? val() : val() / 2.0;
            const ModelEntity& e = ent(0);
            if (e.kind == EntityKind::Circle) {
                eq.push_back(fixation(id, 0, e.pr, v));
            } else {
                const CurveParams cp = curveParams(m, e);
                eq.push_back(general(id, 0, cp.p, [L, v](const auto* x) { return (curveR(x, 0, true) - v) / L; }));
            }
            break;
        }
        case ConstraintType::Collinear: {
            auto params = concat(lineParams(m, ent(0)), lineParams(m, ent(1)));
            for (int k = 0; k < 2; ++k)
                eq.push_back(general(id, k, params, [L, k](const auto* x) { return signedDist(pt(x, 4 + 2 * k), pt(x, 0), pt(x, 2), L) / L; }));
            break;
        }
        case ConstraintType::ArcLength: {
            const ModelEntity& a = ent(0);
            if (a.kind == EntityKind::EllipseArc) {
                auto [sx, sy] = m.pointParams(a.start);
                auto [ex, ey] = m.pointParams(a.end);
                const double v = val();
                eq.push_back(general(id, 0, concat(ellipseParams(m, a), {sx, sy, ex, ey}),
                                     [L, v](const auto* x) { return (ellipseArcLength(x) - v) / L; }));
                break;
            }
            auto [cx, cy] = m.pointParams(a.center);
            auto [sx, sy] = m.pointParams(a.start);
            auto [ex, ey] = m.pointParams(a.end);
            const double v = val();
            eq.push_back(general(id, 0, {cx, cy, sx, sy, ex, ey}, [L, v](const auto* x) {
                const auto s = sub(pt(x, 2), pt(x, 0));
                const auto e = sub(pt(x, 4), pt(x, 0));
                auto alpha = datan2(cross(s, e), dot(s, e));
                if (value(alpha) <= 0) alpha = alpha + 2 * PI;
                return (norm(s) * alpha - v) / L;
            }));
            break;
        }
        case ConstraintType::ArcAngle: {
            const ModelEntity& a = ent(0);
            auto [cx, cy] = m.pointParams(a.center);
            auto [sx, sy] = m.pointParams(a.start);
            auto [ex, ey] = m.pointParams(a.end);
            const double v = val();
            eq.push_back(general(id, 0, {cx, cy, sx, sy, ex, ey}, [v](const auto* x) {
                const auto s = sub(pt(x, 2), pt(x, 0));
                const auto e = sub(pt(x, 4), pt(x, 0));
                auto alpha = datan2(cross(s, e), dot(s, e));
                if (value(alpha) <= 0) alpha = alpha + 2 * PI;
                return alpha - v;
            }));
            break;
        }
        case ConstraintType::OffsetCurve: {
            const ModelEntity& src = ent(0);
            const ModelEntity& off = ent(1);
            if (!src.curve || !off.curve) break;
            auto polesOf = [&](const ModelEntity& e) {
                std::vector<int> out;
                const size_t n = e.poles.size();
                for (size_t i = 0; i < e.curve->P.size(); ++i) {
                    auto [qx, qy] = m.pointParams(e.poles[i % n]);
                    out.push_back(qx);
                    out.push_back(qy);
                }
                return out;
            };
            auto params = concat(polesOf(off), polesOf(src));
            const auto& tg = target();
            const double d = tg.empty() ? 0.0 : tg[0];
            const bool piece = tg.size() == 4;
            int h0 = -1, h1 = -1;
            for (int end = 0; end < 2 && piece; ++end) {
                const auto it = m.offsetParam.find({id, end});
                if (it == m.offsetParam.end()) continue;
                (end == 0 ? h0 : h1) = static_cast<int>(params.size());
                params.push_back(it->second);
            }
            const auto gs = spline::greville(*off.curve);
            const spline::Flat& fo = *off.curve;
            for (size_t j = 0; j < gs.size(); ++j)
                for (int axis = 0; axis < 2; ++axis) {
                    auto fn = std::make_shared<OffsetCurveFn>();
                    fn->O = off.curve, fn->S = src.curve;
                    fn->g = gs[j];
                    fn->gn = (gs[j] - fo.a) / (fo.b - fo.a);
                    if (piece) fn->u0 = tg[1], fn->u1 = tg[2], fn->h0 = h0, fn->h1 = h1;
                    fn->d = d, fn->L = L, fn->h = CONTACT_FD_STEP * L, fn->axis = axis;
                    Equation q;
                    q.owner = id;
                    q.k = static_cast<int>(2 * j) + axis;
                    q.kind = EqKind::General;
                    q.params = params;
                    q.fn = fn;
                    eq.push_back(q);
                }
            break;
        }
        case ConstraintType::Translate:
        case ConstraintType::Rotate: {
            const ModelEntity& S = ent(0);
            const ModelEntity& Tt = ent(1);
            const auto& t = target();
            const bool tr = c.type == ConstraintType::Translate;
            int k = 0;
            const double cphi = tr ? 1.0 : std::cos(t[0]), sphi = tr ? 0.0 : std::sin(t[0]);
            auto image = [&](EntityId P, EntityId Q) {
                auto [px, py] = m.pointParams(P);
                auto [qx, qy] = m.pointParams(Q);
                if (tr && c.refs.size() == 3) {
                    const auto lp = lineParams(m, m.entities.at(c.refs[2]));
                    const double vx = t[0], vy = t[1];
                    for (int axis = 0; axis < 2; ++axis)
                        eq.push_back(general(id, k++, concat({px, py, qx, qy}, lp), [L, vx, vy, axis](const auto* x) {
                            const auto d = sub(pt(x, 6), pt(x, 4));
                            const auto n = normEta(d, L);
                            const auto ox = (vx * d.x - vy * d.y) / n, oy = (vx * d.y + vy * d.x) / n;
                            return axis == 0 ? (x[2] - x[0] - ox) / L : (x[3] - x[1] - oy) / L;
                        }));
                    return;
                }
                if (tr) {
                    eq.push_back(subst(id, k++, qx, px, t[0]));
                    eq.push_back(subst(id, k++, qy, py, t[1]));
                    return;
                }
                auto [cx, cy] = m.pointParams(c.refs[2]);
                eq.push_back(general(id, k++, {px, py, qx, qy, cx, cy}, [L, cphi, sphi](const auto* x) {
                    const auto d = sub(pt(x, 0), pt(x, 4));
                    return (x[2] - x[4] - (d.x * cphi - d.y * sphi)) / L;
                }));
                eq.push_back(general(id, k++, {px, py, qx, qy, cx, cy}, [L, cphi, sphi](const auto* x) {
                    const auto d = sub(pt(x, 0), pt(x, 4));
                    return (x[3] - x[5] - (d.x * sphi + d.y * cphi)) / L;
                }));
            };
            switch (S.kind) {
                case EntityKind::Point: image(c.refs[0], c.refs[1]); break;
                case EntityKind::Line:
                    image(S.p1, Tt.p1);
                    image(S.p2, Tt.p2);
                    break;
                case EntityKind::Circle:
                    image(S.center, Tt.center);
                    eq.push_back(subst(id, k++, Tt.pr, S.pr, 0.0));
                    break;
                case EntityKind::Ellipse:
                case EntityKind::EllipseArc: {
                    image(S.center, Tt.center);
                    if (tr) {
                        eq.push_back(subst(id, k++, Tt.pux, S.pux, 0.0));
                        eq.push_back(subst(id, k++, Tt.puy, S.puy, 0.0));
                    } else {
                        eq.push_back(general(id, k++, {S.pux, S.puy, Tt.pux}, [L, cphi, sphi](const auto* x) {
                            return (x[2] - (x[0] * cphi - x[1] * sphi)) / L;
                        }));
                        eq.push_back(general(id, k++, {S.pux, S.puy, Tt.puy}, [L, cphi, sphi](const auto* x) {
                            return (x[2] - (x[0] * sphi + x[1] * cphi)) / L;
                        }));
                    }
                    eq.push_back(subst(id, k++, Tt.pb, S.pb, 0.0));
                    if (S.kind == EntityKind::EllipseArc) {
                        for (auto [sp, tp] : {std::pair{S.start, Tt.start}, std::pair{S.end, Tt.end}}) {
                            auto [sox, soy] = m.pointParams(S.center);
                            auto [spx, spy] = m.pointParams(sp);
                            auto [tox, toy] = m.pointParams(Tt.center);
                            auto [tpx, tpy] = m.pointParams(tp);
                            eq.push_back(general(id, k++, {sox, soy, spx, spy, tox, toy, tpx, tpy}, [L, cphi, sphi](const auto* x) {
                                using T = std::remove_cv_t<std::remove_reference_t<decltype(x[0])>>;
                                const auto w = sub(pt(x, 2), pt(x, 0));
                                const V2<T> rw{w.x * cphi - w.y * sphi, w.x * sphi + w.y * cphi};
                                return cross(rw, sub(pt(x, 6), pt(x, 4))) / (normEta(w, L) * L);
                            }));
                        }
                    }
                    break;
                }
                case EntityKind::BSpline:
                    for (size_t i = 0; i < S.poles.size() && i < Tt.poles.size(); ++i) image(S.poles[i], Tt.poles[i]);
                    break;
                case EntityKind::Arc: {
                    image(S.center, Tt.center);
                    image(S.start, Tt.start);
                    auto [sox, soy] = m.pointParams(S.center);
                    auto [sex, sey] = m.pointParams(S.end);
                    auto [tox, toy] = m.pointParams(Tt.center);
                    auto [tex, tey] = m.pointParams(Tt.end);
                    eq.push_back(general(id, k++, {sox, soy, sex, sey, tox, toy, tex, tey}, [L, cphi, sphi](const auto* x) {
                        using T = std::remove_cv_t<std::remove_reference_t<decltype(x[0])>>;
                        const auto w = sub(pt(x, 2), pt(x, 0));
                        const V2<T> rw{w.x * cphi - w.y * sphi, w.x * sphi + w.y * cphi};
                        return cross(rw, sub(pt(x, 6), pt(x, 4))) / (normEta(w, L) * L);
                    }));
                    break;
                }
            }
            break;
        }
        case ConstraintType::PathLength: {
            bool numeric = false;
            for (size_t i = 0; i < c.refs.size(); ++i) numeric = numeric || ent(i).kind == EntityKind::EllipseArc || ent(i).kind == EntityKind::BSpline;
            if (numeric) {
                std::vector<int> params;
                std::vector<std::pair<int, std::shared_ptr<const spline::Flat>>> parts;
                for (size_t i = 0; i < c.refs.size(); ++i) {
                    const ModelEntity& e = ent(i);
                    if (e.kind == EntityKind::Line) {
                        params = concat(params, lineParams(m, e));
                        parts.push_back({0, nullptr});
                    } else if (e.kind == EntityKind::Arc) {
                        auto [cx, cy] = m.pointParams(e.center);
                        auto [sx, sy] = m.pointParams(e.start);
                        auto [ex, ey] = m.pointParams(e.end);
                        params = concat(params, {cx, cy, sx, sy, ex, ey});
                        parts.push_back({1, nullptr});
                    } else if (e.kind == EntityKind::EllipseArc) {
                        auto [sx, sy] = m.pointParams(e.start);
                        auto [ex, ey] = m.pointParams(e.end);
                        params = concat(params, concat(ellipseParams(m, e), {sx, sy, ex, ey}));
                        parts.push_back({2, nullptr});
                    } else {
                        const int n = static_cast<int>(e.poles.size());
                        for (size_t k = 0; k < e.curve->P.size(); ++k) {
                            auto [qx, qy] = m.pointParams(e.poles[k % n]);
                            params.push_back(qx);
                            params.push_back(qy);
                        }
                        parts.push_back({3, e.curve});
                    }
                }
                const double v = val();
                auto nf = std::make_shared<NumericFn>();
                nf->n = params.size();
                nf->h = CONTACT_FD_STEP * L;
                nf->f = [parts, L, v](const double* x) { return (pathSum(parts, x) - v) / L; };
                Equation q;
                q.owner = id;
                q.k = 0;
                q.kind = EqKind::General;
                q.params = params;
                q.fn = nf;
                eq.push_back(q);
                break;
            }
            std::vector<int> params;
            std::vector<int> kinds;
            for (size_t i = 0; i < c.refs.size(); ++i) {
                const ModelEntity& e = ent(i);
                if (e.kind == EntityKind::Line) {
                    for (int p : lineParams(m, e)) params.push_back(p);
                    kinds.push_back(0);
                } else {
                    auto [cx, cy] = m.pointParams(e.center);
                    auto [sx, sy] = m.pointParams(e.start);
                    auto [ex, ey] = m.pointParams(e.end);
                    for (int p : {cx, cy, sx, sy, ex, ey}) params.push_back(p);
                    kinds.push_back(1);
                }
            }
            const double v = val();
            eq.push_back(general(id, 0, params, [L, v, kinds](const auto* x) {
                using T = std::remove_cv_t<std::remove_reference_t<decltype(x[0])>>;
                T sum = T(0.0);
                int o = 0;
                for (int k : kinds) {
                    if (k == 0) {
                        sum = sum + norm(sub(pt(x, o + 2), pt(x, o)));
                        o += 4;
                    } else {
                        const auto s = sub(pt(x, o + 2), pt(x, o));
                        const auto e = sub(pt(x, o + 4), pt(x, o));
                        auto alpha = datan2(cross(s, e), dot(s, e));
                        if (value(alpha) <= 0) alpha = alpha + 2 * PI;
                        sum = sum + norm(s) * alpha;
                        o += 6;
                    }
                }
                return (sum - v) / L;
            }));
            break;
        }
        case ConstraintType::SemiMajor: {
            const double v = val();
            const ModelEntity& e = ent(0);
            eq.push_back(general(id, 0, {e.pux, e.puy}, [L, v](const auto* x) { return (norm(pt(x, 0)) - v) / L; }));
            break;
        }
        case ConstraintType::SemiMinor: eq.push_back(fixation(id, 0, ent(0).pb, val())); break;
        case ConstraintType::EllipseAngle: {
            const double v = val();
            const double cs = std::cos(v), sn = std::sin(v);
            const ModelEntity& e = ent(0);
            eq.push_back(general(id, 0, {e.pux, e.puy}, [L, cs, sn](const auto* x) {
                return (cs * x[1] - sn * x[0]) / normEta(pt(x, 0), L);
            }));
            break;
        }
        case ConstraintType::Angle: {
            double phi;
            if (ov && ov->phi.count(id)) {
                phi = ov->phi.at(id);
            } else {
                const double v = val();
                phi = br.sign * (br.supplementary ? PI - v : v);
            }
            const double cs = std::cos(phi), sn = std::sin(phi);
            eq.push_back(general(id, 0, concat(lineParams(m, ent(0)), lineParams(m, ent(1))), [cs, sn](const auto* x) {
                using T = std::remove_cv_t<std::remove_reference_t<decltype(x[0])>>;
                const auto d1 = sub(pt(x, 2), pt(x, 0));
                const auto d2 = sub(pt(x, 6), pt(x, 4));
                const V2<T> u{cs * d1.x - sn * d1.y, sn * d1.x + cs * d1.y};
                return datan2(cross(u, d2), dot(u, d2));
            }));
            break;
        }
    }
    return eq;
}

Model buildModel(const Problem& p, const ValueOverrides* overrides, std::optional<double> lengthScale) {
    Model m;
    m.L = lengthScale ? *lengthScale : computeL(p);
    for (const auto& [id, e] : p.entities()) {
        ModelEntity me;
        me.id = id;
        me.kind = e.kind;
        me.p1 = e.p1;
        me.p2 = e.p2;
        me.center = e.center;
        me.start = e.start;
        me.end = e.end;
        if (e.kind == EntityKind::BSpline) {
            me.poles = e.poles;
            spline::Curve sc;
            sc.degree = e.degree;
            sc.poles.assign(e.poles.size(), Point2::Zero());
            sc.knots = e.knots;
            sc.mults = e.mults;
            sc.weights = e.weights;
            sc.periodic = e.periodic;
            me.curve = std::make_shared<const spline::Flat>(spline::expand(sc));
        }
        if (e.kind == EntityKind::Point) {
            m.keys.push_back({id, 0});
            m.x0.push_back(e.x);
            m.fixed.push_back(e.fixed);
            m.keys.push_back({id, 1});
            m.x0.push_back(e.y);
            m.fixed.push_back(e.fixed);
        } else if (e.kind == EntityKind::Circle) {
            m.keys.push_back({id, 0});
            m.x0.push_back(e.r);
            m.fixed.push_back(e.radiusFixed);
        } else if (isEllipseKind(e.kind)) {
            for (int s = 0; s < 3; ++s) {
                m.keys.push_back({id, s});
                m.x0.push_back(s == 0 ? e.ux : s == 1 ? e.uy : e.b);
                m.fixed.push_back(e.shapeFixed);
            }
        }
        m.entities[id] = me;
    }
    {
        std::map<EntityId, EntityId> parent;
        std::function<EntityId(EntityId)> find = [&](EntityId e) -> EntityId {
            auto it = parent.find(e);
            if (it == parent.end() || it->second == e) return e;
            return it->second = find(it->second);
        };
        for (const auto& [cid, c] : p.constraints()) {
            if (c.type != ConstraintType::Coincident || c.refs.size() != 2) continue;
            const EntityId a = find(c.refs[0]), b = find(c.refs[1]);
            if (a == b) continue;
            parent[std::max(a, b)] = std::min(a, b);
            parent.emplace(std::min(a, b), std::min(a, b));
        }
        for (const auto& [e, ignored] : parent) m.coincidentRoot[e] = find(e);
    }
    {
        int k = 0;
        std::vector<std::pair<ConstraintId, std::pair<ParamKey, double>>> hidden;
        for (const auto& [cid, c] : p.constraints()) {
            if (c.type != ConstraintType::PointOnObject || c.refs.size() != 2) continue;
            const auto it = m.entities.find(c.refs[1]);
            if (it == m.entities.end() || it->second.kind != EntityKind::BSpline) continue;
            spline::Flat f = *it->second.curve;
            const int n = static_cast<int>(it->second.poles.size());
            for (size_t i = 0; i < f.P.size(); ++i) {
                const auto q = p.point(it->second.poles[i % n]);
                f.P[i] = Point2(q.first, q.second);
            }
            const auto P = p.point(c.refs[0]);
            const Point2 X(P.first, P.second);
            const double t = spline::closestParamFrom(f, X, spline::closestParam(f, X));
            hidden.push_back({cid, {ParamKey{CURVE_PARAM_ID, k++}, (t - f.a) / (f.b - f.a) * m.L}});
        }
        std::vector<std::pair<std::pair<ConstraintId, int>, ParamKey>> contact;
        for (const auto& [cid, c] : p.constraints()) {
            if (c.type != ConstraintType::Curvature || c.refs.size() != 3) continue;
            for (const auto& [tid, t] : p.constraints())
                if (t.type == ConstraintType::Tangent && t.refs == c.refs) {
                    m.contactShare[cid] = tid;
                    break;
                }
        }
        for (const auto& [cid, c] : p.constraints()) {
            if ((c.type != ConstraintType::Tangent && c.type != ConstraintType::Curvature) || c.refs.size() != 3) continue;
            if (m.contactShare.count(cid)) continue;
            for (int r = 0; r < 2; ++r) {
                const auto it = m.entities.find(c.refs[r]);
                if (it == m.entities.end() || it->second.kind != EntityKind::BSpline) continue;
                const ModelEntity& se = it->second;
                const EntityId root = m.rootOf(c.refs[2]);
                if (!se.curve->periodic && (m.rootOf(se.poles.front()) == root || m.rootOf(se.poles.back()) == root)) continue;
                spline::Flat f = *se.curve;
                const int n = static_cast<int>(se.poles.size());
                for (size_t i = 0; i < f.P.size(); ++i) {
                    const auto q = p.point(se.poles[i % n]);
                    f.P[i] = Point2(q.first, q.second);
                }
                const auto P = p.point(c.refs[2]);
                const double t = spline::closestParam(f, Point2(P.first, P.second));
                const ParamKey key{CURVE_PARAM_ID, k++};
                contact.push_back({{cid, r}, key});
                m.keys.push_back(key);
                m.x0.push_back((t - f.a) / (f.b - f.a) * m.L);
                m.fixed.push_back(false);
            }
        }
        std::vector<std::pair<std::pair<ConstraintId, int>, ParamKey>> offsetEnds;
        for (const auto& [cid, c] : p.constraints()) {
            if (c.type != ConstraintType::OffsetCurve || c.refs.size() != 2 || c.target.size() != 4) continue;
            const auto si = m.entities.find(c.refs[0]), oi = m.entities.find(c.refs[1]);
            if (si == m.entities.end() || oi == m.entities.end() || !si->second.curve || !oi->second.curve) continue;
            spline::Flat f = *si->second.curve;
            const int n = static_cast<int>(si->second.poles.size());
            for (size_t i = 0; i < f.P.size(); ++i) {
                const auto q = p.point(si->second.poles[i % n]);
                f.P[i] = Point2(q.first, q.second);
            }
            const int mask = static_cast<int>(c.target[3]);
            for (int end = 0; end < 2; ++end) {
                if (!(mask & (1 << end))) continue;
                const EntityId pole = end == 0 ? oi->second.poles.front() : oi->second.poles.back();
                const auto q = p.point(pole);
                const double u = c.target[static_cast<size_t>(1 + end)];
                const double t = spline::closestParamFrom(f, Point2(q.first, q.second), f.a + u * (f.b - f.a));
                const ParamKey key{CURVE_PARAM_ID, k++};
                offsetEnds.push_back({{cid, end}, key});
                m.keys.push_back(key);
                m.x0.push_back((t - f.a) / (f.b - f.a) * m.L);
                m.fixed.push_back(false);
            }
        }
        std::vector<std::pair<std::pair<ConstraintId, int>, ParamKey>> distEnds;
        {
            std::map<ParamKey, double> val;
            for (size_t i = 0; i < m.keys.size(); ++i) val[m.keys[i]] = m.x0[i];
            for (const auto& [cid, c] : p.constraints()) {
                if (c.type != ConstraintType::Distance || !c.driving || c.refs.size() != 2) continue;
                const auto i1 = m.entities.find(c.refs[1]), i0 = m.entities.find(c.refs[0]);
                if (i0 == m.entities.end() || i1 == m.entities.end()) continue;
                const bool ell = isEllipseKind(i1->second.kind), spl = i1->second.kind == EntityKind::BSpline;
                if (!(ell && i0->second.kind != EntityKind::Line) && !spl) continue;
                std::vector<double> xs;
                auto pointVal = [&](EntityId id) {
                    const auto q = p.point(id);
                    xs.push_back(q.first), xs.push_back(q.second);
                };
                auto entVal = [&](EntityId id) {
                    const ModelEntity& e = m.entities.at(id);
                    switch (e.kind) {
                        case EntityKind::Point: pointVal(id); break;
                        case EntityKind::Line: pointVal(e.p1), pointVal(e.p2); break;
                        case EntityKind::Circle: pointVal(e.center), xs.push_back(val.at({id, 0})); break;
                        case EntityKind::Arc: pointVal(e.center), pointVal(e.start); break;
                        case EntityKind::Ellipse:
                        case EntityKind::EllipseArc:
                            pointVal(e.center);
                            for (int k2 = 0; k2 < 3; ++k2) xs.push_back(val.at({id, k2}));
                            break;
                        default: {
                            const int n = static_cast<int>(e.poles.size());
                            for (size_t i = 0; i < e.curve->P.size(); ++i) pointVal(e.poles[i % n]);
                        }
                    }
                };
                entVal(c.refs[0]);
                entVal(c.refs[1]);
                DistForm f;
                f.r0.kind = i0->second.kind == EntityKind::Point ? DistRef::Kind::Point
                          : i0->second.kind == EntityKind::Line ? DistRef::Kind::Line
                          : isEllipseKind(i0->second.kind) ? DistRef::Kind::Ellipse
                          : i0->second.kind == EntityKind::Arc ? DistRef::Kind::Arc : DistRef::Kind::Circle;
                f.r1.kind = ell ? DistRef::Kind::Ellipse : DistRef::Kind::Spline;
                f.r1.off = f.r0.size();
                f.r1.base = i1->second.curve;
                f.far = c.far, f.inside = c.inside, f.side = c.branch ? c.branch->side : 1;
                const auto start = f.start(xs.data(), m.L);
                for (size_t r = 0; r < start.size(); ++r) {
                    const int ref = f.r0.kind == DistRef::Kind::Ellipse ? static_cast<int>(r) : 1;
                    const ParamKey key{CURVE_PARAM_ID, k++};
                    distEnds.push_back({{cid, ref}, key});
                    m.keys.push_back(key);
                    m.x0.push_back(start[r] * m.L);
                    m.fixed.push_back(false);
                }
            }
        }
        for (const auto& h : hidden) {
            m.keys.push_back(h.second.first);
            m.x0.push_back(h.second.second);
            m.fixed.push_back(false);
        }
        std::vector<size_t> idx(m.keys.size());
        for (size_t i = 0; i < idx.size(); ++i) idx[i] = i;
        std::sort(idx.begin(), idx.end(), [&](size_t a, size_t b) { return m.keys[a] < m.keys[b]; });
        std::vector<ParamKey> keys;
        std::vector<double> x0;
        std::vector<bool> fixed;
        for (size_t i : idx) keys.push_back(m.keys[i]), x0.push_back(m.x0[i]), fixed.push_back(m.fixed[i]);
        m.keys = std::move(keys), m.x0 = std::move(x0), m.fixed = std::move(fixed);
        for (size_t i = 0; i < m.keys.size(); ++i) m.index[m.keys[i]] = static_cast<int>(i);
        for (const auto& h : hidden) m.curveParam[h.first] = m.index.at(h.second.first);
        for (const auto& h : contact) m.contactParam[h.first] = m.index.at(h.second);
        for (const auto& h : offsetEnds) m.offsetParam[h.first] = m.index.at(h.second);
        for (const auto& h : distEnds) m.distParam[h.first] = m.index.at(h.second);
    }
    for (auto& [id, me] : m.entities) {
        if (me.kind == EntityKind::Point) {
            me.px = m.index.at({id, 0});
            me.py = m.index.at({id, 1});
        } else if (me.kind == EntityKind::Circle) {
            me.pr = m.index.at({id, 0});
        } else if (isEllipseKind(me.kind)) {
            me.pux = m.index.at({id, 0});
            me.puy = m.index.at({id, 1});
            me.pb = m.index.at({id, 2});
        }
    }
    const double L = m.L;
    for (const auto& [id, me] : m.entities) {
        if (me.kind == EntityKind::EllipseArc) {
            auto [ox, oy] = m.pointParams(me.center);
            int k = 0;
            for (EntityId q : {me.start, me.end}) {
                auto [qx, qy] = m.pointParams(q);
                m.equations.push_back(general(id, k++, {qx, qy, ox, oy, me.pux, me.puy, me.pb}, [L](const auto* x) {
                    return ellipseResidual(x, L);
                }, 0));
            }
            continue;
        }
        if (me.kind != EntityKind::Arc) continue;
        auto [ox, oy] = m.pointParams(me.center);
        auto [sx, sy] = m.pointParams(me.start);
        auto [ex, ey] = m.pointParams(me.end);
        m.equations.push_back(general(id, 0, {ox, oy, sx, sy, ex, ey}, [L](const auto* x) {
            return (norm(sub(pt(x, 2), pt(x, 0))) - norm(sub(pt(x, 4), pt(x, 0)))) / L;
        }, 0));
    }
    std::shared_ptr<Model> base;
    auto boundEquation = [&](const ConstraintSpec& c, Bound b, const std::vector<Equation>& eqs) {
        if (!base) {
            base = std::make_shared<Model>(m);
            base->equations.clear();
        }
        std::set<int> ps;
        for (const Equation& e : eqs)
            for (int q : e.allParams()) ps.insert(q);
        const std::vector<int> params(ps.begin(), ps.end());
        double value = c.value.value_or(0.0);
        if (overrides)
            if (auto it = overrides->value.find(c.id); it != overrides->value.end()) value = it->second;
        const bool angle = c.type == ConstraintType::Angle || c.type == ConstraintType::ArcAngle ||
                           c.type == ConstraintType::EllipseAngle;
        const double scale = angle ? 1.0 : m.L, sign = b == Bound::Min ? 1.0 : -1.0;
        auto fn = std::make_shared<NumericFn>();
        fn->n = params.size();
        fn->h = CONTACT_FD_STEP * (angle ? 1.0 : m.L);
        fn->f = [base, c, params, value, scale, sign](const double* x) {
            std::vector<double> full = base->x0;
            for (size_t i = 0; i < params.size(); ++i) full[size_t(params[i])] = x[i];
            return sign * (measureAt(*base, c, full) - value) / scale;
        };
        Equation e;
        e.owner = c.id;
        e.kind = EqKind::General;
        e.params = params;
        e.fn = fn;
        e.ineq = true;
        return e;
    };
    for (const auto& [id, c] : p.constraints()) {
        if (isDimension(c.type) && !c.driving) continue;
        auto eqs = constraintEquations(m, c, overrides);
        if (const Bound b = p.bound(id); b != Bound::None && isDimension(c.type) && !eqs.empty()) {
            m.equations.push_back(boundEquation(c, b, eqs));
            continue;
        }
        m.equations.insert(m.equations.end(), eqs.begin(), eqs.end());
        if (c.type == ConstraintType::Symmetric && c.refs.size() == 3 && m.entities.count(c.refs[0]) &&
            isEllipseKind(m.entities.at(c.refs[0]).kind)) {
            const EntityId a = m.entities.at(c.refs[0]).center, b = m.entities.at(c.refs[1]).center;
            bool related = a == b;
            for (const auto& [oid, o] : p.constraints()) {
                const bool pair = o.refs.size() >= 2 && ((o.refs[0] == a && o.refs[1] == b) || (o.refs[0] == b && o.refs[1] == a));
                if (pair && ((o.type == ConstraintType::Symmetric && o.refs.size() == 3 && o.refs[2] == c.refs[2]) ||
                             o.type == ConstraintType::Coincident))
                    related = true;
            }
            if (!related) {
                ConstraintSpec centers = c;
                centers.refs = {a, b, c.refs[2]};
                for (Equation e : constraintEquations(m, centers, overrides)) {
                    e.k += 3;
                    m.equations.push_back(e);
                }
            }
        }
    }
    return m;
}

double measureAt(const Model& m, const ConstraintSpec& c, const std::vector<double>& x) {
    auto P = [&](EntityId e) {
        auto [ix, iy] = m.pointParams(e);
        return V2<double>{x[ix], x[iy]};
    };
    auto R = [&](const ModelEntity& e) {
        if (e.kind == EntityKind::Circle) return x[e.pr];
        return norm(sub(P(e.start), P(e.center)));
    };
    const Branch br = c.branch.value_or(Branch{});
    switch (c.type) {
        case ConstraintType::Distance: {
            const ModelEntity& a0 = m.entities.at(c.refs[0]);
            const ModelEntity& o = m.entities.at(c.refs[1]);
            {
                DistForm f;
                std::vector<int> ps;
                if (distFormOf(m, c, f, ps)) {
                    std::vector<double> xs;
                    for (int i : ps) xs.push_back(x[i]);
                    return distFormMeasure(f, xs.data(), m.L);
                }
                if (isEllipseKind(o.kind) && a0.kind == EntityKind::Line) {
                    std::vector<double> xs;
                    for (int i : concat(lineParams(m, a0), ellipseParams(m, o))) xs.push_back(x[i]);
                    const V2<double> d{xs[2] - xs[0], xs[3] - xs[1]};
                    const double dl = normEta(d, m.L);
                    const V2<double> n{-d.y / dl, d.x / dl}, u{xs[6], xs[7]};
                    const double nu = dot(n, u), nv = xs[8] * cross(u, n) / normEta(u, m.L), h = std::sqrt(nu * nu + nv * nv);
                    const double sd = br.side * signedDist(V2<double>{xs[4], xs[5]}, V2<double>{xs[0], xs[1]}, V2<double>{xs[2], xs[3]}, m.L);
                    return c.far ? sd + h : sd - h;
                }
            }
            if (o.kind == EntityKind::Point) return norm(sub(P(c.refs[1]), P(c.refs[0])));
            if (o.kind == EntityKind::Line && a0.kind == EntityKind::Line) {
                const V2<double> a = P(a0.p1), b = P(a0.p2);
                return br.side * signedDist(V2<double>{(a.x + b.x) * 0.5, (a.y + b.y) * 0.5}, P(o.p1), P(o.p2), m.L);
            }
            if (o.kind == EntityKind::Line) return br.side * signedDist(P(c.refs[0]), P(o.p1), P(o.p2), m.L);
            const double r = R(o);
            if (a0.kind == EntityKind::Point) {
                const double d = norm(sub(P(o.center), P(c.refs[0])));
                return c.far ? d + r : br.side * (d - r);
            }
            if (a0.kind == EntityKind::Line) {
                const double sd = signedDist(P(o.center), P(a0.p1), P(a0.p2), m.L);
                return c.far ? br.side * sd + r : br.side * sd - r;
            }
            const double delta = norm(sub(P(o.center), P(a0.center)));
            if (c.inside) return c.far ? br.side * (r - R(a0)) + delta : br.side * (r - R(a0)) - delta;
            return c.far ? delta + R(a0) + r : delta - R(a0) - r;
        }
        case ConstraintType::DistanceX: return P(c.refs[1]).x - P(c.refs[0]).x;
        case ConstraintType::DistanceY: return P(c.refs[1]).y - P(c.refs[0]).y;
        case ConstraintType::Length: {
            const ModelEntity& l = m.entities.at(c.refs[0]);
            if (l.kind == EntityKind::BSpline) {
                std::vector<double> xs;
                const int n = static_cast<int>(l.poles.size());
                for (size_t i = 0; i < l.curve->P.size(); ++i) {
                    const auto q = P(l.poles[i % n]);
                    xs.push_back(q.x), xs.push_back(q.y);
                }
                return splineLength(splineWith(*l.curve, xs.data()));
            }
            return norm(sub(P(l.p2), P(l.p1)));
        }
        case ConstraintType::Radius: return R(m.entities.at(c.refs[0]));
        case ConstraintType::Diameter: return 2.0 * R(m.entities.at(c.refs[0]));
        case ConstraintType::ArcLength:
        case ConstraintType::ArcAngle: {
            const ModelEntity& a = m.entities.at(c.refs[0]);
            if (a.kind == EntityKind::EllipseArc && c.type == ConstraintType::ArcLength) {
                std::vector<double> xs;
                for (int i : ellipseParams(m, a)) xs.push_back(x[i]);
                for (EntityId q : {a.start, a.end}) xs.push_back(P(q).x), xs.push_back(P(q).y);
                return ellipseArcLength(xs.data());
            }
            const auto o = P(a.center), s = P(a.start), e = P(a.end);
            const V2<double> vs{s.x - o.x, s.y - o.y}, ve{e.x - o.x, e.y - o.y};
            double al = datan2(cross(vs, ve), dot(vs, ve));
            if (al <= 0) al += 2 * PI;
            return c.type == ConstraintType::ArcAngle ? al : norm(vs) * al;
        }
        case ConstraintType::PathLength: {
            double sum = 0;
            for (EntityId r : c.refs) {
                const ModelEntity& e = m.entities.at(r);
                if (e.kind == EntityKind::EllipseArc || e.kind == EntityKind::BSpline) {
                    std::vector<double> xs;
                    if (e.kind == EntityKind::EllipseArc) {
                        for (int i : ellipseParams(m, e)) xs.push_back(x[i]);
                        for (EntityId q : {e.start, e.end}) xs.push_back(P(q).x), xs.push_back(P(q).y);
                        sum += ellipseArcLength(xs.data());
                    } else {
                        const int n = static_cast<int>(e.poles.size());
                        for (size_t i = 0; i < e.curve->P.size(); ++i) xs.push_back(P(e.poles[i % n]).x), xs.push_back(P(e.poles[i % n]).y);
                        sum += splineLength(splineWith(*e.curve, xs.data()));
                    }
                    continue;
                }
                if (e.kind == EntityKind::Line) {
                    sum += norm(sub(P(e.p2), P(e.p1)));
                } else {
                    const auto o = P(e.center), s = P(e.start), en = P(e.end);
                    const V2<double> vs{s.x - o.x, s.y - o.y}, ve{en.x - o.x, en.y - o.y};
                    double al = datan2(cross(vs, ve), dot(vs, ve));
                    if (al <= 0) al += 2 * PI;
                    sum += norm(vs) * al;
                }
            }
            return sum;
        }
        case ConstraintType::SemiMajor: {
            const ModelEntity& e = m.entities.at(c.refs[0]);
            return std::hypot(x[e.pux], x[e.puy]);
        }
        case ConstraintType::SemiMinor: return x[m.entities.at(c.refs[0]).pb];
        case ConstraintType::EllipseAngle: {
            const ModelEntity& e = m.entities.at(c.refs[0]);
            double a = std::atan2(x[e.puy], x[e.pux]);
            while (a < 0) a += PI;
            while (a >= PI) a -= PI;
            return a;
        }
        case ConstraintType::Angle: {
            const ModelEntity& l1 = m.entities.at(c.refs[0]);
            const ModelEntity& l2 = m.entities.at(c.refs[1]);
            const auto d1 = sub(P(l1.p2), P(l1.p1));
            const auto d2 = sub(P(l2.p2), P(l2.p1));
            const double alpha = datan2(cross(d1, d2), dot(d1, d2));
            return br.supplementary ? geom2::normalizeAngleSym(PI - br.sign * alpha) : geom2::normalizeAngleSym(br.sign * alpha);
        }
        default: return 0.0;
    }
}

namespace {

double arcSweep(double ox, double oy, double sx, double sy, double ex, double ey) {
    const V2<double> s{sx - ox, sy - oy}, e{ex - ox, ey - oy};
    double a = datan2(cross(s, e), dot(s, e));
    if (a <= 0) a += 2 * PI;
    return a;
}

}

bool guardsAccept(const Model& m, const Problem& p, const std::vector<double>& xo, const std::vector<double>& xn) {
    const double L = m.L;
    const double eps = EPS_LEN * L;
    for (size_t i = 0; i < xn.size(); ++i) {
        if (xn[i] == xo[i]) continue;
        if (!std::isfinite(xn[i]) || std::abs(xn[i] - m.x0[i]) > SCALED_MAX * L) return false;
    }
    auto P = [&](const std::vector<double>& x, EntityId e) {
        auto [ix, iy] = m.pointParams(e);
        return V2<double>{x[ix], x[iy]};
    };
    for (const auto& [id, e] : m.entities) {
        switch (e.kind) {
            case EntityKind::Circle:
                if (xo[e.pr] >= eps && xn[e.pr] < eps) return false;
                break;
            case EntityKind::Ellipse:
            case EntityKind::EllipseArc: {
                const double ao = std::hypot(xo[e.pux], xo[e.puy]), an = std::hypot(xn[e.pux], xn[e.puy]);
                if ((ao >= eps && an < eps) || (xo[e.pb] >= eps && xn[e.pb] < eps)) return false;
                if (e.kind == EntityKind::EllipseArc && ao >= eps && xo[e.pb] >= eps) {
                    auto sweepT = [&](const std::vector<double>& x) {
                        const V2<double> o = P(x, e.center);
                        const double a = std::hypot(x[e.pux], x[e.puy]);
                        const V2<double> u{x[e.pux] / a, x[e.puy] / a};
                        auto param = [&](const V2<double>& q) {
                            const auto w = sub(q, o);
                            return std::atan2(cross(u, w) / x[e.pb], dot(w, u) / a);
                        };
                        return geom2::ccwSweepPositive(param(P(x, e.start)), param(P(x, e.end)));
                    };
                    if (an >= eps && xn[e.pb] >= eps && std::abs(sweepT(xn) - sweepT(xo)) > ARC_SWEEP_JUMP) return false;
                }
                break;
            }
            case EntityKind::Line: {
                const auto dOld = sub(P(xo, e.p2), P(xo, e.p1));
                const auto dNew = sub(P(xn, e.p2), P(xn, e.p1));
                if (norm(dOld) >= eps && (norm(dNew) < eps || dot(dNew, dOld) <= 0)) return false;
                break;
            }
            case EntityKind::Arc: {
                const auto o0 = P(xo, e.center), s0 = P(xo, e.start), e0 = P(xo, e.end);
                const auto o1 = P(xn, e.center), s1 = P(xn, e.start), e1 = P(xn, e.end);
                const double rs0 = norm(sub(s0, o0)), re0 = norm(sub(e0, o0));
                const double rs1 = norm(sub(s1, o1)), re1 = norm(sub(e1, o1));
                if ((rs0 >= eps && rs1 < eps) || (re0 >= eps && re1 < eps)) return false;
                const double a0 = arcSweep(o0.x, o0.y, s0.x, s0.y, e0.x, e0.y);
                const double a1 = arcSweep(o1.x, o1.y, s1.x, s1.y, e1.x, e1.y);
                if (std::abs(a1 - a0) > ARC_SWEEP_JUMP) return false;
                break;
            }
            default: break;
        }
    }
    for (const auto& [cid, c] : p.constraints()) {
        if (c.type != ConstraintType::Distance || !c.driving) continue;
        if (m.entities.at(c.refs[1]).kind != EntityKind::Point) continue;
        const auto vOld = sub(P(xo, c.refs[1]), P(xo, c.refs[0]));
        const auto vNew = sub(P(xn, c.refs[1]), P(xn, c.refs[0]));
        if (norm(vOld) >= eps && dot(vNew, vOld) <= 0) return false;
    }
    return true;
}

std::vector<EntityId> degenerateEntities(const Model& m, const std::vector<double>& x) {
    std::vector<EntityId> out;
    const double eps = EPS_LEN * m.L;
    auto P = [&](EntityId e) {
        auto [ix, iy] = m.pointParams(e);
        return V2<double>{x[ix], x[iy]};
    };
    for (const auto& [id, e] : m.entities) {
        if (e.kind == EntityKind::Line && norm(sub(P(e.p2), P(e.p1))) <= eps) out.push_back(id);
        if (e.kind == EntityKind::Circle && x[e.pr] <= eps) out.push_back(id);
        if (e.kind == EntityKind::Arc && norm(sub(P(e.start), P(e.center))) <= eps) out.push_back(id);
        if (isEllipseKind(e.kind) && (std::hypot(x[e.pux], x[e.puy]) <= eps || x[e.pb] <= eps)) out.push_back(id);
    }
    return out;
}

std::vector<EntityId> underconstrained(const Model& m, const std::vector<bool>& free) {
    std::vector<EntityId> out;
    auto pointFree = [&](EntityId e) {
        auto [ix, iy] = m.pointParams(e);
        return free[ix] || free[iy];
    };
    for (const auto& [id, e] : m.entities) {
        bool f = false;
        switch (e.kind) {
            case EntityKind::Point: f = pointFree(id); break;
            case EntityKind::Line: f = pointFree(e.p1) || pointFree(e.p2); break;
            case EntityKind::Circle: f = free[e.pr] || pointFree(e.center); break;
            case EntityKind::Arc: f = pointFree(e.center) || pointFree(e.start) || pointFree(e.end); break;
            case EntityKind::Ellipse: f = pointFree(e.center) || free[e.pux] || free[e.puy] || free[e.pb]; break;
            case EntityKind::EllipseArc:
                f = pointFree(e.center) || pointFree(e.start) || pointFree(e.end) || free[e.pux] || free[e.puy] || free[e.pb];
                break;
            case EntityKind::BSpline:
                for (EntityId q : e.poles) f = f || pointFree(q);
                break;
        }
        if (f) out.push_back(id);
    }
    return out;
}

}
