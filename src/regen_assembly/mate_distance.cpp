// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen_assembly/mate_detail.h"
#include "kernel/tolerances.h"
#include "regen/refs.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/types.h"

#include <Eigen/Geometry>

#include <algorithm>

namespace construe::regen::mate_detail {

namespace {

constexpr double DIST_ZERO = 1e-9;

enum class Q {
    PP,
    PL,
    Plane,
    Skew,
    Cone,
    Curve,
    HSin,
    Planes,
    PlaneTorus,
    None,
};
enum class X { Orient2, Perp, ConePlane, Axis2, ConeCone };
enum class Radial { None, PP, PL, Curve };

struct Spec {
    Q q = Q::PP;
    std::vector<X> extras;
    double bPlus = 0, bMinus = 0;
    Radial radial = Radial::None;
    bool signedQ = false;
    double R = 0, alpha = 0;
    double cosAB = 1;
    double sideSign = 1;
    bool tilt = false;
};

struct Geo {
    DGeom g = DGeom::None;
    double R = 0, r = 0, rho = 0, alpha = 0;
    bool circleAxis = false;
};

int rankOf(DGeom g) {
    switch (g) {
        case DGeom::Plane: return 0;
        case DGeom::Line:
        case DGeom::Circle: return 1;
        case DGeom::Cylinder:
        case DGeom::Cone:
        case DGeom::Torus: return 2;
        case DGeom::Sphere: return 3;
        case DGeom::Point: return 4;
        default: return 5;
    }
}

Geo geoOf(const std::string& type, const Prim& p, const std::string& mode) {
    using S = Prim::Surface;
    Geo g;
    const bool surface = type == "tangent" ? p.surface != S::None : (mateRefHasMode(type, p) && mode == "surface");
    if (surface) {
        switch (p.surface) {
            case S::Cylinder: g = {DGeom::Cylinder, p.R, p.r}; break;
            case S::Circle:
                if (type == "tangent") g = {DGeom::Cylinder, p.R, p.r != 0 ? p.r : p.R};
                else g = {DGeom::Circle, p.R};
                break;
            case S::Cone: g.g = DGeom::Cone, g.alpha = p.alpha; break;
            case S::Sphere: g = {DGeom::Sphere, p.R}; break;
            case S::Torus: g = {DGeom::Torus, p.R, 0, p.rho}; break;
            default: g.g = DGeom::None;
        }
        return g;
    }
    if (p.kind == Prim::Kind::Plane) g.g = DGeom::Plane;
    else if (p.kind == Prim::Kind::Point) g.g = DGeom::Point;
    else g.g = DGeom::Line, g.circleAxis = p.surface == S::Circle;
    return g;
}

bool specOf(const std::string& type, const Geo& A, const Geo& B, const DistOptions& o, Spec& sp, DistPair& P) {
    using G = DGeom;
    auto is = [&](G a, G b) { return A.g == a && B.g == b; };
    const bool axial = [&] {
        auto ax = [](G g) { return g == G::Line || g == G::Cylinder; };
        return ax(A.g) && ax(B.g);
    }();
    P.nonParallelOption = axial;
    const bool skew = axial && o.nonParallel && !(type == "tangent" && is(G::Line, G::Line));
    P.skew = skew;
    auto set = [&](Q q, double bp, double bm, bool side, bool signedQ = false, Radial radial = Radial::None, std::vector<X> extras = {}) {
        sp.q = q, sp.bPlus = bp, sp.bMinus = bm, sp.signedQ = signedQ, sp.radial = radial, sp.extras = std::move(extras);
        P.usesSide = side;
        return true;
    };
    if (type == "distance") {
        if (is(G::Point, G::Point)) return set(Q::PP, 0, 0, false, false, Radial::PP);
        if (is(G::Line, G::Point)) return set(Q::PL, 0, 0, false, false, Radial::PL);
        if (is(G::Circle, G::Point)) return sp.R = A.R, set(Q::Curve, 0, 0, false, false, Radial::Curve);
        if (is(G::Cylinder, G::Point)) return set(Q::PL, A.R, A.R, true, false, Radial::PL);
        if (is(G::Cone, G::Point)) return sp.alpha = A.alpha, set(Q::Cone, 0, 0, true, true);
        if (is(G::Sphere, G::Point)) return set(Q::PP, A.R, A.R, true, false, Radial::PP);
        if (is(G::Torus, G::Point)) return sp.R = A.R, set(Q::Curve, A.rho, A.rho, true, false, Radial::Curve);
        if (is(G::Plane, G::Plane)) return P.turn = P.planes = true, set(Q::Planes, 0, 0, false, true, Radial::None, {X::Orient2});
        if (is(G::Plane, G::Point)) return set(Q::Plane, 0, 0, true, true);
        if (is(G::Plane, G::Line)) return set(Q::Plane, 0, 0, true, true, Radial::None, {X::Perp});
        if (is(G::Plane, G::Circle)) return set(Q::Plane, 0, 0, true, true, Radial::None, {X::Orient2});
        if (is(G::Plane, G::Cylinder)) return set(Q::Plane, B.R, -B.R, true, true, Radial::None, {X::Perp});
        if (is(G::Plane, G::Cone)) return sp.alpha = B.alpha, set(Q::Plane, 0, 0, true, true, Radial::None, {X::ConePlane});
        if (is(G::Plane, G::Sphere)) return set(Q::Plane, B.R, -B.R, true, true);
        if (is(G::Plane, G::Torus)) return set(Q::Plane, B.rho, -B.rho, true, true, Radial::None, {X::Orient2});
        if (is(G::Line, G::Line)) {
            if (skew) return set(Q::Skew, 0, 0, true, true);
            return P.turn = true, set(Q::PL, 0, 0, false, false, Radial::PL, {X::Orient2});
        }
        if (is(G::Line, G::Cylinder)) {
            if (skew) return set(Q::Skew, B.R, -B.R, true, true);
            return set(Q::PL, B.R, B.R, true, false, Radial::PL, {X::Orient2});
        }
        if (is(G::Line, G::Sphere)) return set(Q::PL, B.R, B.R, true, false, Radial::PL);
        if (is(G::Circle, G::Circle)) return set(Q::Plane, 0, 0, true, true, Radial::None, {X::Orient2});
        if (is(G::Cylinder, G::Cylinder)) {
            if (skew) return set(Q::Skew, A.R + B.R, -(A.R + B.R), true, true);
            return set(Q::PL, A.R + B.R, std::abs(A.R - B.R), true, false, Radial::PL, {X::Orient2});
        }
        if (is(G::Cylinder, G::Sphere)) return set(Q::PL, A.R + B.R, std::abs(A.R - B.R), true, false, Radial::PL);
        if (is(G::Sphere, G::Sphere)) return set(Q::PP, A.R + B.R, std::abs(A.R - B.R), true, false, Radial::PP);
        return false;
    }
    if (is(G::Plane, G::Cylinder)) return set(Q::Plane, B.R, -B.R, true, true, Radial::None, {X::Perp});
    if (is(G::Cylinder, G::Cylinder)) {
        if (skew) return set(Q::Skew, A.R + B.R, -(A.R + B.R), true, true);
        if (A.r == 0 || B.r == 0 || (A.r < 0 && B.r < 0) || std::abs(A.r + B.r) <= kernel::KERNEL_MIN_DIMENSION) return false;
        return set(Q::PL, std::abs(A.r + B.r), std::abs(std::abs(A.r) - std::abs(B.r)), true, false, Radial::PL, {X::Orient2});
    }
    if (is(G::Plane, G::Sphere)) return set(Q::Plane, B.R, -B.R, true, true);
    if (is(G::Sphere, G::Sphere)) return set(Q::PP, A.R + B.R, std::abs(A.R - B.R), true, false, Radial::PP);
    if (is(G::Cylinder, G::Sphere)) return set(Q::PL, A.R + B.R, std::abs(A.R - B.R), true, false, Radial::PL);
    if (is(G::Plane, G::Cone)) return sp.alpha = B.alpha, set(Q::Plane, 0, 0, true, true, Radial::None, {X::ConePlane});
    if (is(G::Cone, G::Sphere)) {
        P.contactOption = true;
        sp.alpha = A.alpha;
        if (o.pointContact) return set(Q::Cone, B.R, -B.R, true, true);
        return set(Q::HSin, B.R, B.R, false, false, Radial::None, {X::Axis2});
    }
    if (is(G::Plane, G::Torus)) {
        P.contactOption = true;
        if (o.pointContact) return sp.R = B.R, sp.tilt = true, set(Q::PlaneTorus, B.rho, -B.rho, true, true);
        return set(Q::Plane, B.rho, -B.rho, true, true, Radial::None, {X::Orient2});
    }
    if (is(G::Line, G::Cylinder)) {
        if (skew) return set(Q::Skew, B.R, -B.R, true, true);
        return set(Q::PL, B.R, B.R, false, false, Radial::PL, {X::Orient2});
    }
    if (is(G::Cylinder, G::Cone) || is(G::Cone, G::Cylinder)) return set(Q::None, 0, 0, false, false, Radial::None, {X::Orient2, X::Axis2});
    if (is(G::Cone, G::Cone)) {
        if (std::abs(std::abs(A.alpha) - std::abs(B.alpha)) <= NAMING_SPLIT_TOL) return set(Q::PP, 0, 0, false, false, Radial::PP, {X::Orient2});
        sp.cosAB = std::cos(std::abs(A.alpha) + std::abs(B.alpha));
        sp.tilt = true;
        return set(Q::PP, 0, 0, false, false, Radial::PP, {X::ConeCone});
    }
    if (is(G::Line, G::Sphere)) return set(Q::PL, B.R, B.R, false, false, Radial::PL);
    return false;
}

struct Planned {
    DistPair pair;
    Spec spec;
};

Planned plan(const std::string& type, const Prim& a, const std::string& modeA, const Prim& b, const std::string& modeB, const DistOptions& o) {
    Planned out;
    DistPair& P = out.pair;
    if (type != "distance" && type != "tangent") return out;
    P.handled = true;
    Geo A = geoOf(type, a, modeA), B = geoOf(type, b, modeB);
    if (type == "distance") {
        auto axisLike = [](DGeom g) { return g == DGeom::Line || g == DGeom::Cylinder || g == DGeom::Cone; };
        if (A.g == DGeom::Circle && axisLike(B.g)) A.g = DGeom::Line;
        if (B.g == DGeom::Circle && axisLike(A.g)) B.g = DGeom::Line;
        if (A.circleAxis && B.g == DGeom::Point) A.g = DGeom::Point;
        if (B.circleAxis && A.g == DGeom::Point) B.g = DGeom::Point;
    }
    if (A.g == DGeom::None || B.g == DGeom::None) return out;
    P.swap = rankOf(A.g) > rankOf(B.g);
    if (P.swap) std::swap(A, B);
    P.a = A.g, P.b = B.g;
    P.supported = specOf(type, A, B, o, out.spec, P);
    if (!P.supported) P.usesSide = P.turn = P.planes = P.skew = false;
    if (type == "tangent" && P.usesSide && !out.spec.signedQ && out.spec.bMinus <= kernel::KERNEL_MIN_DIMENSION) P.usesSide = false;
    P.insideOutside = P.usesSide && !out.spec.signedQ;
    return out;
}

D measure(const Spec& sp, const V& PA, const V& WA, const V& PB, const V& WB) {
    const V d = sub(PB, PA);
    switch (sp.q) {
        case Q::PP: return norm(d);
        case Q::PL: return norm(cross(d, WA));
        case Q::Plane:
        case Q::Planes: return dot(d, WA);
        case Q::Skew: {
            const V n = cross(WA, WB);
            return dot(d, n) / norm(n);
        }
        case Q::Cone: return norm(cross(d, WA)) * D(std::cos(sp.alpha)) - dot(d, WA) * D(std::sin(sp.alpha));
        case Q::Curve: {
            const D e = norm(cross(d, WA)) - D(sp.R), h = dot(d, WA);
            return dsqrt(e * e + h * h);
        }
        case Q::HSin: return dot(d, WA) * D(std::sin(sp.alpha));
        case Q::PlaneTorus: return dot(d, WA) - D(sp.sideSign * sp.R) * dsqrt(dot(cross(WA, WB), cross(WA, WB)));
        case Q::None: return D(0.0);
    }
    return D(0.0);
}

double measureAt(const Spec& sp, const Vec3& pa, const Vec3& wa, const Vec3& pb, const Vec3& wb) {
    return measure(sp, vec(pa), vec(wa.normalized()), vec(pb), vec(wb.normalized())).v;
}

int sideByPlacement(const Spec& sp, const Vec3& pa, const Vec3& wa, const Vec3& pb, const Vec3& wb) {
    const double q = measureAt(sp, pa, wa, pb, wb);
    if (sp.signedQ) {
        if (std::abs(q) <= DIST_ZERO && std::find(sp.extras.begin(), sp.extras.end(), X::ConePlane) != sp.extras.end())
            return wb.normalized().dot(wa.normalized()) >= 0 ? 1 : -1;
        return q >= 0 ? 1 : -1;
    }
    return q < (sp.bPlus + sp.bMinus) / 2 ? -1 : 1;
}

double targetOf(const Spec& sp, const DistPair& P, double sigma, double value, const std::string& type) {
    const double dv = type == "tangent" ? 0.0 : (P.usesSide ? std::abs(value) : value);
    if (!P.usesSide) return sp.bPlus + dv;
    return (sigma > 0 ? sp.bPlus : sp.bMinus) + sigma * dv;
}

}

DistPair distancePair(const std::string& type, const Prim& a, const std::string& modeA, const Prim& b, const std::string& modeB,
                      const DistOptions& o) {
    return plan(type, a, modeA, b, modeB, o).pair;
}

std::optional<std::pair<int, double>> distanceSideValue(const std::string& type, const Prim& a, const std::string& modeA, const Prim& b,
                                                        const std::string& modeB, const DistOptions& o) {
    const Planned pl = plan(type, a, modeA, b, modeB, o);
    if (!pl.pair.supported) return std::nullopt;
    const Prim& A = pl.pair.swap ? b : a;
    const Prim& B = pl.pair.swap ? a : b;
    const Spec& sp = pl.spec;
    if (sp.q == Q::Skew && A.w.normalized().cross(B.w.normalized()).norm() < MATE_ANGLE_START_SIN) return std::nullopt;
    const double q = measureAt(sp, A.p, A.w, B.p, B.w);
    if (sp.q == Q::Planes) {
        const double c = A.w.normalized().dot(B.w.normalized());
        const int s = std::abs(c) < MATE_SIDE_EPS ? -1 : (c > 0 ? 1 : -1);
        const int sigma = q > DIST_ZERO ? 1 : (q < -DIST_ZERO ? -1 : -s);
        return std::make_pair(sigma, sigma * q);
    }
    if (!pl.pair.usesSide) return std::make_pair(0, q - sp.bPlus);
    const int sigma = sideByPlacement(sp, A.p, A.w, B.p, B.w);
    return std::make_pair(sigma, sigma * (q - (sigma > 0 ? sp.bPlus : sp.bMinus)));
}

void startDistance(MateSystem& S) {
    auto& unk = S.unk;
    const double L = S.L;
    for (auto& r : S.rms) {
        const auto& m = *r.m;
        const Planned pl = plan(m.type(), r.a.prim, m.refModes()[0], r.b.prim, m.refModes()[1], distOptions(m));
        if (!pl.pair.supported) continue;
        const Ref& A = pl.pair.swap ? r.b : r.a;
        const Ref& B = pl.pair.swap ? r.a : r.b;
        const int ia = pl.pair.swap ? r.ib : r.ia, ib = pl.pair.swap ? r.ia : r.ib;
        const Spec& sp = pl.spec;
        if (!S.check && !S.opts.translationOnly) {
            const bool ort = std::find(sp.extras.begin(), sp.extras.end(), X::Orient2) != sp.extras.end();
            const bool perp = std::find(sp.extras.begin(), sp.extras.end(), X::Perp) != sp.extras.end() ||
                              std::find(sp.extras.begin(), sp.extras.end(), X::ConePlane) != sp.extras.end();
            const Vec3 wa0 = S.startDir(A, ia).normalized(), wb0 = S.startDir(B, ib).normalized();
            std::optional<Vec3> axis;
            if (ort && std::abs(wa0.dot(wb0)) < MATE_PARALLEL_START_COS) axis = wb0.cross(wa0).normalized();
            if ((perp || sp.tilt) && wa0.cross(wb0).norm() < MATE_ANGLE_START_SIN) axis = orthoPair(wa0).first;
            const int target = S.freeUnknown(ib) ? ib : (S.freeUnknown(ia) && ia != ib ? ia : -1);
            if (axis && target >= 0 && S.claims[target].empty()) {
                const Vec3 c = S.bboxCenter(unk[size_t(target)].path);
                const Eigen::Matrix3d Rq = Eigen::AngleAxisd((target == ib ? 1.0 : -1.0) * PI / 2, *axis).toRotationMatrix();
                S.moveStart(target, Motion3{Rq, c - Rq * c});
            }
        }
        if (pl.pair.usesSide)
            r.sigma = m.side() ? double(*m.side()) : double(sideByPlacement(sp, S.startPoint(A, ia), S.startDir(A, ia), S.startPoint(B, ib), S.startDir(B, ib)));
        else if (pl.pair.planes)
            r.sigma = m.side() ? double(*m.side()) : (r.value == 0 ? -r.side : (-r.side * r.value > 0 ? 1.0 : -1.0));
        else
            r.sigma = 1;
        if (S.check) continue;
        const double T = targetOf(sp, pl.pair, r.sigma, r.value, m.type());
        const Vec3 pa = S.startPoint(A, ia), wa = S.startDir(A, ia).normalized(), pb = S.startPoint(B, ib);
        const Vec3 dd = pb - pa;
        double shift = 0;
        if (sp.radial == Radial::PP || sp.radial == Radial::PL) {
            const double q = sp.radial == Radial::PP ? dd.norm() : dd.cross(wa).norm();
            if (q <= 1e-9 * L && T > DIST_ZERO) shift = T;
        } else if (sp.q == Q::Cone) {
            const double t = dd.cross(wa).norm(), h = dd.dot(wa);
            const double ts = (T + h * std::sin(sp.alpha)) / std::cos(sp.alpha);
            if (t <= 1e-9 * L && ts > DIST_ZERO) shift = ts;
        } else if (sp.q == Q::Curve) {
            const double t = dd.cross(wa).norm();
            if (t <= 1e-9 * L) shift = sp.R + T;
        }
        if (shift == 0) continue;
        const bool bFree = S.freeUnknown(ib);
        const int target = bFree ? ib : (S.freeUnknown(ia) ? ia : -1);
        if (target < 0) continue;
        S.moveStart(target, Motion3{Eigen::Matrix3d::Identity(), orthoPair(wa).first * (bFree ? shift : -shift)});
    }
}

bool addDistanceEquations(MateSystem& S, size_t ri, const std::vector<int>& params, int offA, int offB) {
    const RM& r = S.rms[ri];
    const auto& m = *r.m;
    if (m.type() != "distance" && m.type() != "tangent") return false;
    const Planned pl = plan(m.type(), r.a.prim, m.refModes()[0], r.b.prim, m.refModes()[1], distOptions(m));
    auto setError = [&](Error e) {
        for (auto& ms : S.st.mates)
            if (ms.id == m.id()) ms.error = std::move(e);
    };
    auto conflict = [&] { setError(Error("ASM_MATE_CONFLICT").with("ids", std::vector<std::string>{m.id()}).with("suggested", m.id())); };
    if (!pl.pair.supported) {
        setError(Error("ASM_MATE_BAD_REF").with("id", m.id()).with("ref", m.refs()[1]));
        return true;
    }
    const bool sw = pl.pair.swap;
    const Ref A = sw ? r.b : r.a, B = sw ? r.a : r.b;
    const int ia = sw ? r.ib : r.ia, ib = sw ? r.ia : r.ib, oa = sw ? offB : offA, ob = sw ? offA : offB;
    const Spec& sp = pl.spec;
    const double L = S.L;
    const double sigma = r.sigma != 0 ? r.sigma : 1.0;
    const double T = targetOf(sp, pl.pair, sigma, r.value, m.type());
    if (sp.q == Q::Skew && S.startDir(A, ia).normalized().cross(S.startDir(B, ib).normalized()).norm() < MATE_ANGLE_START_SIN) {
        if (!S.check) conflict();
        return true;
    }
    const bool norm0 = sp.radial != Radial::None && std::abs(T) <= DIST_ZERO;
    if (sp.radial != Radial::None && T < -DIST_ZERO) {
        if (!S.check) conflict();
        return true;
    }
    const MateSystem* spS = &S;
    const auto [uA, vA] = orthoPair(A.prim.w);
    auto add = [&](std::function<D(const V& PA, const V& WA, const V& UA, const V& VA, const V& PB, const V& WB)> g, bool aux = false) {
        auto fn = std::make_shared<MateFn>();
        fn->n = int(params.size());
        const Ref Ac = A, Bc = B;
        const int iac = ia, ibc = ib, oac = std::max(oa, 0), obc = std::max(ob, 0);
        const Vec3 uAc = uA, vAc = vA;
        fn->f = [=](const D* x) {
            V PA, WA, PB, WB, UA, VA, dummy;
            spS->worldPrim(Ac, iac, x, oac, PA, WA);
            spS->worldPrim(Bc, ibc, x, obc, PB, WB);
            Ref ru = Ac;
            ru.prim.w = uAc;
            spS->worldPrim(ru, iac, x, oac, dummy, UA);
            ru.prim.w = vAc;
            spS->worldPrim(ru, iac, x, oac, dummy, VA);
            return g(PA, WA, UA, VA, PB, WB);
        };
        S.sys.equations.push_back({uint64_t(ri + 1), params, fn, aux});
    };
    const D Ld(L);
    for (const X x : sp.extras) {
        switch (x) {
            case X::Orient2:
                add([](const V&, const V&, const V& UA, const V&, const V&, const V& WB) { return dot(WB, UA); }, true);
                add([](const V&, const V&, const V&, const V& VA, const V&, const V& WB) { return dot(WB, VA); }, true);
                break;
            case X::Perp: add([](const V&, const V& WA, const V&, const V&, const V&, const V& WB) { return dot(WB, WA); }); break;
            case X::ConePlane: {
                const double k = sigma * std::sin(sp.alpha);
                add([k](const V&, const V& WA, const V&, const V&, const V&, const V& WB) { return dot(WB, WA) - D(k); });
                break;
            }
            case X::Axis2:
                add([Ld](const V& PA, const V&, const V& UA, const V&, const V& PB, const V&) { return dot(sub(PB, PA), UA) / Ld; });
                add([Ld](const V& PA, const V&, const V&, const V& VA, const V& PB, const V&) { return dot(sub(PB, PA), VA) / Ld; });
                break;
            case X::ConeCone: {
                const double k = sp.cosAB;
                add([k](const V&, const V& WA, const V&, const V&, const V&, const V& WB) { return dot(WB, WA) - D(k); });
                break;
            }
        }
    }
    if (sp.q == Q::None) return true;
    if (sp.q == Q::Planes) {
        const double t = sigma * std::abs(r.value);
        add([Ld, t](const V& PA, const V& WA, const V&, const V&, const V& PB, const V&) { return (dot(sub(PB, PA), WA) - D(t)) / Ld; });
        return true;
    }
    if (norm0) {
        if (sp.radial == Radial::PP) {
            for (int c = 0; c < 3; ++c)
                add([Ld, c](const V& PA, const V&, const V&, const V&, const V& PB, const V&) { return (PB[size_t(c)] - PA[size_t(c)]) / Ld; });
        } else if (sp.radial == Radial::PL) {
            add([Ld](const V& PA, const V&, const V& UA, const V&, const V& PB, const V&) { return dot(sub(PB, PA), UA) / Ld; });
            add([Ld](const V& PA, const V&, const V&, const V& VA, const V& PB, const V&) { return dot(sub(PB, PA), VA) / Ld; });
        } else {
            const double R = sp.R;
            add([Ld](const V& PA, const V& WA, const V&, const V&, const V& PB, const V&) { return dot(sub(PB, PA), WA) / Ld; });
            add([Ld, R](const V& PA, const V& WA, const V&, const V&, const V& PB, const V&) { return (norm(cross(sub(PB, PA), WA)) - D(R)) / Ld; });
        }
        return true;
    }
    Spec spc = sp;
    spc.sideSign = sigma;
    add([Ld, T, spc](const V& PA, const V& WA, const V&, const V&, const V& PB, const V& WB) { return (measure(spc, PA, WA, PB, WB) - D(T)) / Ld; });
    return true;
}

}
