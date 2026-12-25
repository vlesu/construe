// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen_assembly/mate_detail.h"
#include "kernel/operation_params.h"
#include "kernel/queries.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/types.h"

#include <Eigen/Geometry>

#include <algorithm>

namespace construe::regen::mate_detail {

namespace {

constexpr double DIST_ZERO = 1e-9;
constexpr int START_PROJECTIONS = 12;
constexpr double GENERAL_MIN_SCALE = 1e-6;

enum class Src { Kernel, Point, Line, Plane, Circle, Cylinder, Cone, Sphere, Torus, None };

struct GGeo {
    Src src = Src::None;
    int dim = 0;
    Prim prim;
    Vec3 e1 = Vec3::UnitX(), e2 = Vec3::UnitY();
    double orient = 1;
};

bool isGeneral(const Prim& p, const std::string& type, const std::string& mode) {
    using S = Prim::Surface;
    if (p.surface == S::Freeform || p.surface == S::FreeCurve) return true;
    return p.surface == S::Revolution && p.freeform && (type == "tangent" || mode == "surface");
}

GGeo geoOf(const std::string& type, const Prim& p, const std::string& mode) {
    using S = Prim::Surface;
    GGeo g;
    g.prim = p;
    const auto [e1, e2] = orthoPair(p.w.normalized());
    g.e1 = e1, g.e2 = e2;
    if (isGeneral(p, type, mode)) {
        g.src = Src::Kernel;
        g.dim = p.freeform && p.freeform->eval ? p.freeform->eval->dim : 0;
        g.orient = p.freeform && p.freeform->eval ? p.freeform->eval->orient : 1.0;
        if (!p.freeform || !p.freeform->eval) g.src = Src::None;
        return g;
    }
    const bool surface = type == "tangent" ? p.surface != S::None : (mateRefHasMode(type, p) && mode == "surface");
    if (surface) {
        g.orient = p.convex ? 1.0 : -1.0;
        switch (p.surface) {
            case S::Cylinder: g.src = Src::Cylinder, g.dim = 2; break;
            case S::Circle: g.src = type == "tangent" ? Src::Cylinder : Src::Circle, g.dim = type == "tangent" ? 2 : 1, g.orient = 1; break;
            case S::Cone: g.src = Src::Cone, g.dim = 2; break;
            case S::Sphere: g.src = Src::Sphere, g.dim = 2; break;
            case S::Torus: g.src = Src::Torus, g.dim = 2; break;
            default: g.src = Src::None;
        }
        return g;
    }
    switch (p.kind) {
        case Prim::Kind::Plane: g.src = Src::Plane, g.dim = 2; break;
        case Prim::Kind::Axis:
        case Prim::Kind::Line: g.src = Src::Line, g.dim = 1; break;
        case Prim::Kind::Point: g.src = Src::Point, g.dim = 0; break;
    }
    return g;
}

bool evalLocal(const GGeo& g, const double* t, Vec3& P, std::array<Vec3, 2>& d1, std::array<Vec3, 3>& d2) {
    d1 = {Vec3::Zero(), Vec3::Zero()};
    d2 = {Vec3::Zero(), Vec3::Zero(), Vec3::Zero()};
    const Prim& p = g.prim;
    const Vec3 w = p.w.normalized();
    auto radial = [&](double th) { return Vec3(std::cos(th) * g.e1 + std::sin(th) * g.e2); };
    auto tangential = [&](double th) { return Vec3(-std::sin(th) * g.e1 + std::cos(th) * g.e2); };
    switch (g.src) {
        case Src::Kernel: {
            Point3 q;
            if (!p.freeform->eval->eval(t, q, d1, d2)) return false;
            const Motion3& m = p.freeform->place;
            P = m.apply(q);
            for (auto& v : d1) v = m.R * v;
            for (auto& v : d2) v = m.R * v;
            return true;
        }
        case Src::Point: P = p.p; return true;
        case Src::Line: P = p.p + t[0] * w, d1[0] = w; return true;
        case Src::Plane: P = p.p + t[0] * g.e1 + t[1] * g.e2, d1 = {g.e1, g.e2}; return true;
        case Src::Circle:
            P = p.p + p.R * radial(t[0]), d1[0] = p.R * tangential(t[0]), d2[0] = -p.R * radial(t[0]);
            return true;
        case Src::Cylinder:
            P = p.p + p.R * radial(t[0]) + t[1] * w;
            d1 = {Vec3(p.R * tangential(t[0])), w};
            d2[0] = -p.R * radial(t[0]);
            return true;
        case Src::Sphere: {
            const double c = std::cos(t[1]), s = std::sin(t[1]);
            const Vec3 r = radial(t[0]), th = tangential(t[0]);
            P = p.p + p.R * (c * r + s * w);
            d1 = {Vec3(p.R * c * th), Vec3(p.R * (-s * r + c * w))};
            d2 = {Vec3(-p.R * c * r), Vec3(-p.R * s * th), Vec3(-p.R * (c * r + s * w))};
            return true;
        }
        case Src::Cone: {
            const double k = std::tan(p.alpha), h = t[1];
            const Vec3 r = radial(t[0]), th = tangential(t[0]);
            P = p.p + h * w + h * k * r;
            d1 = {Vec3(h * k * th), Vec3(w + k * r)};
            d2 = {Vec3(-h * k * r), Vec3(k * th), Vec3::Zero()};
            return true;
        }
        case Src::Torus: {
            const double c = std::cos(t[1]), s = std::sin(t[1]);
            const Vec3 r = radial(t[0]), th = tangential(t[0]);
            const double a = p.R + p.rho * c;
            P = p.p + a * r + p.rho * s * w;
            d1 = {Vec3(a * th), Vec3(p.rho * (-s * r + c * w))};
            d2 = {Vec3(-a * r), Vec3(-p.rho * s * th), Vec3(-p.rho * (c * r + s * w))};
            return true;
        }
        case Src::None: return false;
    }
    return false;
}

bool nearestLocal(const GGeo& g, const Vec3& X, double* t) {
    const Prim& p = g.prim;
    const Vec3 w = p.w.normalized();
    const Vec3 d = X - p.p;
    const double a = std::atan2(d.dot(g.e2), d.dot(g.e1));
    const double h0 = d.dot(w), t0 = (d - h0 * w).norm();
    switch (g.src) {
        case Src::Kernel: {
            const Motion3& m = p.freeform->place;
            return p.freeform->eval->nearest(Point3(m.R.transpose() * (X - m.t)), t);
        }
        case Src::Point: return true;
        case Src::Line: t[0] = h0; return true;
        case Src::Plane: t[0] = d.dot(g.e1), t[1] = d.dot(g.e2); return true;
        case Src::Circle: t[0] = a; return true;
        case Src::Cylinder: t[0] = a, t[1] = h0; return true;
        case Src::Sphere: t[0] = a, t[1] = std::atan2(h0, t0); return true;
        case Src::Cone: {
            const double s = std::max(0.0, t0 * std::sin(p.alpha) + h0 * std::cos(p.alpha));
            t[0] = a, t[1] = s * std::cos(p.alpha);
            return true;
        }
        case Src::Torus: t[0] = a, t[1] = std::atan2(h0, t0 - p.R); return true;
        case Src::None: return false;
    }
    return false;
}

void startParams(const GGeo& g, double* t) {
    t[0] = t[1] = 0;
    if (g.src == Src::Kernel) {
        const auto& ev = *g.prim.freeform->eval;
        t[0] = (ev.lo[0] + ev.hi[0]) / 2, t[1] = (ev.lo[1] + ev.hi[1]) / 2;
    } else if (g.src == Src::Cone) {
        t[1] = 1;
    }
}

bool worldPointAt(const GGeo& g, const Motion3& M, const double* t, Vec3& X) {
    Vec3 P;
    std::array<Vec3, 2> d1;
    std::array<Vec3, 3> d2;
    if (!evalLocal(g, t, P, d1, d2)) return false;
    X = M.apply(P);
    return true;
}

bool closestStart(const GGeo& A, const Motion3& MA, const GGeo& B, const Motion3& MB, double* ta, double* tb) {
    startParams(A, ta), startParams(B, tb);
    Vec3 XA, XB;
    if (!worldPointAt(A, MA, ta, XA)) return false;
    if (A.dim > 0 && B.dim == 0) {
        if (!worldPointAt(B, MB, tb, XB) || !nearestLocal(A, MA.R.transpose() * (XB - MA.t), ta)) return false;
        return true;
    }
    for (int it = 0; it < START_PROJECTIONS; ++it) {
        if (B.dim > 0 && !nearestLocal(B, MB.R.transpose() * (XA - MB.t), tb)) return false;
        if (!worldPointAt(B, MB, tb, XB)) return false;
        if (A.dim == 0) break;
        if (!nearestLocal(A, MA.R.transpose() * (XB - MA.t), ta)) return false;
        if (!worldPointAt(A, MA, ta, XA)) return false;
    }
    return true;
}

struct GD {
    V X;
    std::array<V, 2> T;
    V N;
};

bool geomAt(const MateSystem& S, const GGeo& g, const std::array<double, 2>& k, int ui, const D* x, int off, int poff, GD& out) {
    double t[2] = {0, 0};
    for (int i = 0; i < g.dim; ++i) t[i] = x[poff + i].v / k[size_t(i)];
    Vec3 P;
    std::array<Vec3, 2> d1;
    std::array<Vec3, 3> d2;
    if (!evalLocal(g, t, P, d1, d2)) return false;
    std::array<D, 2> dt;
    for (int i = 0; i < 2; ++i) dt[size_t(i)] = i < g.dim ? (x[poff + i] - D(x[poff + i].v)) / D(k[size_t(i)]) : D(0.0);
    auto lift = [&](const Vec3& v0, const Vec3& a, const Vec3& b) {
        V r = vec(v0);
        if (g.dim > 0) r = add(r, mul(vec(a), dt[0]));
        if (g.dim > 1) r = add(r, mul(vec(b), dt[1]));
        return r;
    };
    const int o = std::max(off, 0);
    out.X = S.worldDual(ui, lift(P, d1[0], d1[1]), x, o, false);
    if (g.dim >= 1) out.T[0] = S.worldDual(ui, lift(d1[0], d2[0], d2[1]), x, o, true);
    if (g.dim == 2) {
        out.T[1] = S.worldDual(ui, lift(d1[1], d2[1], d2[2]), x, o, true);
        const V n = cross(out.T[0], out.T[1]);
        out.N = mul(n, D(g.orient) / norm(n));
    }
    return true;
}

struct Plan {
    GeneralPair pair;
    GGeo A, B;
    bool swap = false;
};

Plan plan(const std::string& type, const Prim& a, const std::string& modeA, const Prim& b, const std::string& modeB) {
    Plan out;
    using S = Prim::Surface;
    const bool freeA = a.surface == S::Freeform || a.surface == S::FreeCurve, freeB = b.surface == S::Freeform || b.surface == S::FreeCurve;
    if (type == "lock" || type == "gear" || type == "csys") return out;
    const bool generalA = isGeneral(a, type, modeA), generalB = isGeneral(b, type, modeB);
    const bool handled = type == "distance" || type == "tangent" || type == "coincident";
    if (!handled) {
        out.pair.general = freeA || freeB;
        return out;
    }
    if (!generalA && !generalB) return out;
    out.pair.general = true;
    GGeo A = geoOf(type, a, modeA), B = geoOf(type, b, modeB);
    if (A.src == Src::None || B.src == Src::None) return out;
    out.swap = A.dim != 2 && B.dim == 2;
    if (out.swap) std::swap(A, B);
    out.A = A, out.B = B;
    if (type == "distance") {
        out.pair.supported = true;
        out.pair.usesSide = A.dim == 2;
    } else if (type == "tangent") {
        out.pair.supported = A.dim == 2 && B.dim >= 1;
    } else {
        out.pair.supported = (A.dim == 0 && B.src == Src::Kernel) || (B.dim == 0 && A.src == Src::Kernel);
    }
    return out;
}

}

GeneralPair generalPair(const std::string& type, const Prim& a, const std::string& modeA, const Prim& b, const std::string& modeB) {
    return plan(type, a, modeA, b, modeB).pair;
}

std::optional<std::pair<int, double>> generalSideValue(const std::string& type, const Prim& a, const std::string& modeA, const Prim& b,
                                                       const std::string& modeB) {
    const Plan pl = plan(type, a, modeA, b, modeB);
    if (!pl.pair.supported || type != "distance") return std::nullopt;
    double ta[2], tb[2];
    if (!closestStart(pl.A, Motion3{}, pl.B, Motion3{}, ta, tb)) return std::nullopt;
    Vec3 XA, XB, PA;
    std::array<Vec3, 2> d1;
    std::array<Vec3, 3> d2;
    if (!worldPointAt(pl.A, Motion3{}, ta, XA) || !worldPointAt(pl.B, Motion3{}, tb, XB)) return std::nullopt;
    const Vec3 q = XB - XA;
    if (!pl.pair.usesSide) return std::make_pair(0, q.norm());
    if (!evalLocal(pl.A, ta, PA, d1, d2)) return std::nullopt;
    const Vec3 n = pl.A.orient * d1[0].cross(d1[1]).normalized();
    const double s = q.dot(n);
    return std::make_pair(s >= 0 ? 1 : -1, std::abs(s));
}

bool addGeneralEquations(MateSystem& S, size_t ri, std::vector<int> params, int offA, int offB) {
    RM& r = S.rms[ri];
    const auto& m = *r.m;
    const Plan pl = plan(m.type(), r.a.prim, m.refModes()[0], r.b.prim, m.refModes()[1]);
    if (!pl.pair.general) return false;
    auto setError = [&](Error e) {
        for (auto& ms : S.st.mates)
            if (ms.id == m.id()) ms.error = std::move(e);
    };
    if (!pl.pair.supported) {
        setError(Error("ASM_MATE_BAD_REF").with("id", m.id()).with("ref", m.refs()[1]));
        return true;
    }
    const bool sw = pl.swap;
    const Ref& RA = sw ? r.b : r.a;
    const Ref& RB = sw ? r.a : r.b;
    const int ia = sw ? r.ib : r.ia, ib = sw ? r.ia : r.ib, oa = sw ? offB : offA, ob = sw ? offA : offB;
    const GGeo A = pl.A, B = pl.B;
    (void)RA, (void)RB;
    auto startMotion = [&](int ui) { return ui < 0 ? Motion3{} : S.unk[size_t(ui)].base; };
    double ta[2] = {0, 0}, tb[2] = {0, 0};
    if (!closestStart(A, startMotion(ia), B, startMotion(ib), ta, tb)) {
        setError(Error("ASM_MATE_BAD_REF").with("id", m.id()).with("ref", m.refs()[1]));
        return true;
    }
    auto scales = [&](const GGeo& g, const double* t) {
        std::array<double, 2> k{1.0, 1.0};
        Vec3 P;
        std::array<Vec3, 2> d1;
        std::array<Vec3, 3> d2;
        if (g.dim > 0 && evalLocal(g, t, P, d1, d2))
            for (int i = 0; i < g.dim; ++i) k[size_t(i)] = std::max(d1[size_t(i)].norm(), GENERAL_MIN_SCALE);
        return k;
    };
    const std::array<double, 2> ka = scales(A, ta), kb = scales(B, tb);
    const int pa = int(params.size());
    for (int i = 0; i < A.dim; ++i) {
        params.push_back(int(S.sys.x0.size()));
        S.sys.x0.push_back(ta[i] * ka[size_t(i)]);
        S.sys.fixed.push_back(false);
    }
    const int pb = int(params.size());
    for (int i = 0; i < B.dim; ++i) {
        params.push_back(int(S.sys.x0.size()));
        S.sys.x0.push_back(tb[i] * kb[size_t(i)]);
        S.sys.fixed.push_back(false);
    }
    const double L = S.L;
    const D Ld(L);
    const bool side = pl.pair.usesSide;
    double sigma = 1;
    if (side) {
        if (m.side()) {
            sigma = double(*m.side());
        } else {
            Vec3 XA, XB, P;
            std::array<Vec3, 2> d1;
            std::array<Vec3, 3> d2;
            const Motion3 MA = startMotion(ia);
            if (worldPointAt(A, MA, ta, XA) && worldPointAt(B, startMotion(ib), tb, XB) && evalLocal(A, ta, P, d1, d2)) {
                const Vec3 n = MA.R * (A.orient * d1[0].cross(d1[1]).normalized());
                sigma = (XB - XA).dot(n) >= 0 ? 1.0 : -1.0;
            }
        }
    }
    r.sigma = sigma;
    const double Dv = m.type() == "distance" ? (side ? std::abs(r.value) : r.value) : 0.0;
    if (!side && Dv < -DIST_ZERO) {
        if (!S.check) setError(Error("ASM_MATE_CONFLICT").with("ids", std::vector<std::string>{m.id()}).with("suggested", m.id()));
        return true;
    }
    const MateSystem* sp = &S;
    const int oac = std::max(oa, 0), obc = std::max(ob, 0);
    using G = std::function<D(const GD&, const GD&)>;
    auto add = [&](G g) {
        auto fn = std::make_shared<MateFn>();
        fn->n = int(params.size());
        fn->f = [=](const D* x) {
            GD a, b;
            if (!geomAt(*sp, A, ka, ia, x, oac, pa, a) || !geomAt(*sp, B, kb, ib, x, obc, pb, b)) return D(1.0);
            return g(a, b);
        };
        S.sys.equations.push_back({uint64_t(ri + 1), params, fn, false});
    };
    const bool contact = std::abs(Dv) <= DIST_ZERO;
    if (contact) {
        for (int c = 0; c < 3; ++c) add([Ld, c](const GD& a, const GD& b) { return (b.X[size_t(c)] - a.X[size_t(c)]) / Ld; });
        if (A.dim == 2 && m.type() != "coincident")
            for (int j = 0; j < B.dim; ++j) add([j](const GD& a, const GD& b) { return dot(b.T[size_t(j)], a.N) / norm(b.T[size_t(j)]); });
        return true;
    }
    for (int j = 0; j < A.dim; ++j)
        add([Ld, j](const GD& a, const GD& b) { return dot(sub(b.X, a.X), a.T[size_t(j)]) / (norm(a.T[size_t(j)]) * Ld); });
    for (int j = 0; j < B.dim; ++j)
        add([Ld, j](const GD& a, const GD& b) { return dot(sub(b.X, a.X), b.T[size_t(j)]) / (norm(b.T[size_t(j)]) * Ld); });
    if (side) {
        const double T = sigma * Dv;
        add([Ld, T](const GD& a, const GD& b) { return (dot(sub(b.X, a.X), a.N) - D(T)) / Ld; });
    } else {
        add([Ld, Dv](const GD& a, const GD& b) { return (norm(sub(b.X, a.X)) - D(Dv)) / Ld; });
    }
    return true;
}

}
