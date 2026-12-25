// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen_assembly/mate_detail.h"
#include "regen/refs.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/types.h"

#include <Eigen/Geometry>

#include <algorithm>

namespace construe::regen {

namespace mate_detail {

namespace {

enum class Obj { Plane, Line, Point, Circle, Cylinder, Cone, Sphere, Torus, Revolution };

Obj objectOf(const Prim& p, const std::string& mode) {
    using S = Prim::Surface;
    if (mode == "surface") switch (p.surface) {
            case S::Circle: return Obj::Circle;
            case S::Cylinder: return Obj::Cylinder;
            case S::Cone: return Obj::Cone;
            case S::Sphere: return Obj::Sphere;
            case S::Torus: return Obj::Torus;
            case S::Revolution: return Obj::Revolution;
            case S::None: break;
        }
    if (p.kind == Prim::Kind::Plane) return Obj::Plane;
    if (p.kind == Prim::Kind::Point) return Obj::Point;
    return Obj::Line;
}

bool fromSurface(Obj o) { return o >= Obj::Circle; }

int rankOf(Obj o) {
    switch (o) {
        case Obj::Plane: return 0;
        case Obj::Line:
        case Obj::Circle: return 1;
        case Obj::Cylinder:
        case Obj::Cone:
        case Obj::Torus:
        case Obj::Revolution: return 2;
        case Obj::Sphere: return 3;
        case Obj::Point: return 4;
    }
    return 4;
}

enum class Pair {
    None,
    PlaneCircle,
    CircleCircle,
    LineCylinder,
    CylinderCylinder,
    ConeCone,
    SphereSphere,
    TorusTorus,
    CirclePoint,
    CylinderPoint,
    ConePoint,
    SpherePoint,
    TorusPoint,
};

Pair pairOf(Obj a, Obj b, const Prim& pa, const Prim& pb) {
    if (a == Obj::Plane && b == Obj::Circle) return Pair::PlaneCircle;
    if (a == Obj::Circle && b == Obj::Circle) return Pair::CircleCircle;
    if (a == Obj::Line && b == Obj::Cylinder) return Pair::LineCylinder;
    if (a == Obj::Cylinder && b == Obj::Cylinder) return Pair::CylinderCylinder;
    if (a == Obj::Cone && b == Obj::Cone)
        return std::abs(std::abs(pa.alpha) - std::abs(pb.alpha)) <= NAMING_SPLIT_TOL ? Pair::ConeCone : Pair::None;
    if (a == Obj::Sphere && b == Obj::Sphere) return Pair::SphereSphere;
    if (a == Obj::Torus && b == Obj::Torus) return Pair::TorusTorus;
    if (b == Obj::Point) switch (a) {
            case Obj::Circle: return Pair::CirclePoint;
            case Obj::Cylinder: return Pair::CylinderPoint;
            case Obj::Cone: return Pair::ConePoint;
            case Obj::Sphere: return Pair::SpherePoint;
            case Obj::Torus: return Pair::TorusPoint;
            default: break;
        }
    return Pair::None;
}

struct Ordered {
    Obj a, b;
    Pair pair = Pair::None;
    bool swapped = false;
};

Ordered ordered(const Prim& a, const std::string& modeA, const Prim& b, const std::string& modeB) {
    Ordered o{objectOf(a, modeA), objectOf(b, modeB)};
    const Prim* pa = &a;
    const Prim* pb = &b;
    if (rankOf(o.b) < rankOf(o.a)) {
        std::swap(o.a, o.b);
        std::swap(pa, pb);
        o.swapped = true;
    }
    o.pair = pairOf(o.a, o.b, *pa, *pb);
    return o;
}

using EqFn = std::function<D(const V& PA, const V& WA, const V& UA, const V& VA, const V& PB, const V& WB)>;

void addPairEq(MateSystem& S, size_t ri, const std::vector<int>& params, const Ref& A, int ia, int oa, const Ref& B, int ib, int ob,
               EqFn g, bool aux) {
    auto fn = std::make_shared<MateFn>();
    fn->n = int(params.size());
    const auto [uA, vA] = orthoPair(A.prim.w);
    const MateSystem* sp = &S;
    const int oac = std::max(oa, 0), obc = std::max(ob, 0);
    fn->f = [=](const D* x) {
        V PA, WA, PB, WB, UA, VA, dummy;
        sp->worldPrim(A, ia, x, oac, PA, WA);
        sp->worldPrim(B, ib, x, obc, PB, WB);
        Ref ru = A;
        ru.prim.w = uA;
        sp->worldPrim(ru, ia, x, oac, dummy, UA);
        ru.prim.w = vA;
        sp->worldPrim(ru, ia, x, oac, dummy, VA);
        return g(PA, WA, UA, VA, PB, WB);
    };
    S.sys.equations.push_back({uint64_t(ri + 1), params, fn, aux});
}

void setBadRef(MateSystem& S, const doc::Mate& m) {
    for (auto& ms : S.st.mates)
        if (ms.id == m.id()) ms.error = Error("ASM_MATE_BAD_REF").with("id", m.id()).with("ref", m.refs()[1]);
}

D axisDistance(const V& PA, const V& WA, const V& PB) { return norm(cross(sub(PB, PA), WA)); }

D turnAbout(const V& EA, const V& WA, const V& EB) { return datan2(dot(cross(EA, EB), WA), dot(EA, EB)); }

}

bool readsCentre(const Prim& p, const std::string& mode) { return mode == "center" && p.surface == Prim::Surface::Circle; }

std::optional<int> centrePointCircle(const Prim& a, const std::string& modeA, const Prim& b, const std::string& modeB) {
    if (readsCentre(a, modeA) && b.kind == Prim::Kind::Point && modeB != "surface" && modeB != "center") return 0;
    if (readsCentre(b, modeB) && a.kind == Prim::Kind::Point && modeA != "surface" && modeA != "center") return 1;
    return std::nullopt;
}

bool coincidentReadingSupported(const Prim& a, const std::string& modeA, const Prim& b, const std::string& modeB) {
    if (modeA == "center" || modeB == "center") return centrePointCircle(a, modeA, b, modeB).has_value();
    const Ordered o = ordered(a, modeA, b, modeB);
    if (!fromSurface(o.a) && !fromSurface(o.b)) return true;
    return o.pair != Pair::None;
}

bool coincidentHasSide(const Prim& a, const std::string& modeA, const Prim& b, const std::string& modeB) {
    return ordered(a, modeA, b, modeB).pair == Pair::PlaneCircle;
}

void startCoincident(MateSystem& S) {
    if (S.check) return;
    const double L = S.L;
    for (const RM& r : S.rms) {
        const auto& m = *r.m;
        if (m.type() != "coincident" || r.general) continue;
        const Ordered o = ordered(r.a.prim, m.refModes()[0], r.b.prim, m.refModes()[1]);
        if (o.pair == Pair::None) continue;
        const Ref& A = o.swapped ? r.b : r.a;
        const Ref& B = o.swapped ? r.a : r.b;
        const int ia = o.swapped ? r.ib : r.ia, ib = o.swapped ? r.ia : r.ib;
        const Vec3 pa = S.startPoint(A, ia), pb = S.startPoint(B, ib);
        const Vec3 wa = S.startDir(A, ia).normalized(), wb = S.startDir(B, ib).normalized();
        if (o.pair == Pair::PlaneCircle && std::abs(wa.dot(wb)) < MATE_PARALLEL_START_COS) {
            if (S.opts.translationOnly) continue;
            auto quarter = [&](int ui, const Vec3& w, const Vec3& other) {
                if (!S.freeUnknown(ui)) return false;
                const Vec3 kk = w.cross(other);
                if (kk.norm() < 0.5) return false;
                if (const auto it = S.claims.find(ui); it != S.claims.end())
                    for (const Vec3& c : it->second)
                        if (c.normalized().cross(kk.normalized()).norm() > 1e-9) return false;
                const Vec3 c = S.bboxCenter(S.unk[size_t(ui)].path);
                const Eigen::Matrix3d Rq = Eigen::AngleAxisd(PI / 2, kk.normalized()).toRotationMatrix();
                S.moveStart(ui, Motion3{Rq, c - Rq * c});
                return true;
            };
            if (!quarter(ib, wb, wa) && ia != ib) quarter(ia, wa, wb);
            continue;
        }
        const Vec3 q = pb - pa;
        const double t = q.cross(wa).norm(), h = q.dot(wa);
        double shift = 0;
        Vec3 dir = orthoPair(wa).first;
        const double tiny = 1e-9 * L;
        const Prim& sa = A.prim;
        switch (o.pair) {
            case Pair::LineCylinder:
                if (t <= tiny) shift = B.prim.R;
                break;
            case Pair::CylinderPoint:
            case Pair::CirclePoint:
                if (t <= tiny) shift = sa.R;
                break;
            case Pair::ConePoint:
                if (t <= tiny && std::abs(h) > tiny) shift = std::abs(h) * std::tan(std::abs(sa.alpha));
                break;
            case Pair::SpherePoint:
                if (q.norm() <= tiny) shift = sa.R;
                break;
            case Pair::TorusPoint:
                if (t <= tiny) {
                    shift = sa.R + sa.rho;
                } else if (std::hypot(t - sa.R, h) <= tiny) {
                    shift = sa.rho;
                    dir = wa;
                }
                break;
            default: break;
        }
        if (shift <= 0) continue;
        if (S.freeUnknown(ib)) S.moveStart(ib, Motion3{Eigen::Matrix3d::Identity(), dir * shift});
        else if (S.freeUnknown(ia)) S.moveStart(ia, Motion3{Eigen::Matrix3d::Identity(), -dir * shift});
    }
}

bool addCoincEquations(MateSystem& S, size_t ri, const std::vector<int>& params, int offA, int offB) {
    const RM& r = S.rms[ri];
    const auto& m = *r.m;
    const D Ld(S.L);
    if (m.type() == "concentric") {
        Ref A = r.a, B = r.b;
        int ia = r.ia, ib = r.ib, oa = offA, ob = offB;
        const auto axial = [](const Prim& p) { return p.kind == Prim::Kind::Axis || p.kind == Prim::Kind::Line; };
        if (!axial(A.prim) && axial(B.prim)) std::swap(A, B), std::swap(ia, ib), std::swap(oa, ob);
        const Prim &pa = A.prim, &pb = B.prim;
        auto add = [&](EqFn g, bool aux = false) { addPairEq(S, ri, params, A, ia, oa, B, ib, ob, std::move(g), aux); };
        auto coincidentPoints = [&] {
            for (int c = 0; c < 3; ++c)
                add([Ld, c](const V& PA, const V&, const V&, const V&, const V& PB, const V&) { return (PB[size_t(c)] - PA[size_t(c)]) / Ld; });
        };
        auto onAxis = [&] {
            add([Ld](const V& PA, const V&, const V& UA, const V&, const V& PB, const V&) { return dot(sub(PB, PA), UA) / Ld; });
            add([Ld](const V& PA, const V&, const V&, const V& VA, const V& PB, const V&) { return dot(sub(PB, PA), VA) / Ld; });
        };
        const bool circleA = pa.surface == Prim::Surface::Circle;
        const bool sphereA = pa.surface == Prim::Surface::Sphere, sphereB = pb.surface == Prim::Surface::Sphere;
        if (axial(pa) && axial(pb)) {
            add([](const V&, const V&, const V& UA, const V&, const V&, const V& WB) { return dot(WB, UA); }, true);
            add([](const V&, const V&, const V&, const V& VA, const V&, const V& WB) { return dot(WB, VA); }, true);
            onAxis();
            if (m.noRotation() && !S.opts.translationOnly) {
                const Vec3 eAl = rimReference(pa.w), eBl = rimReference(pb.w);
                const MateSystem* sp = &S;
                const int oac = std::max(oa, 0), obc = std::max(ob, 0);
                auto turnAt = [=](const D* x) {
                    V PA, WA, PB, WB, EA, EB;
                    sp->worldPrim(A, ia, x, oac, PA, WA);
                    Ref ra = A;
                    ra.prim.w = eAl;
                    sp->worldPrim(ra, ia, x, oac, PB, EA);
                    Ref rb = B;
                    rb.prim.w = eBl;
                    sp->worldPrim(rb, ib, x, obc, PB, EB);
                    return turnAbout(EA, WA, EB);
                };
                double ref = 0;
                if (m.rotationAngle()) {
                    ref = *m.rotationAngle();
                } else {
                    std::vector<D> x0;
                    for (int pi : params) x0.push_back(D(S.sys.x0[size_t(pi)]));
                    ref = turnAt(x0.data()).v;
                }
                auto fn = std::make_shared<MateFn>();
                fn->n = int(params.size());
                fn->f = [turnAt, ref](const D* x) { return wrapPi(turnAt(x) - D(ref)); };
                S.sys.equations.push_back({uint64_t(ri + 1), params, fn, false});
            }
        } else if (axial(pa) && pb.kind == Prim::Kind::Point) {
            if (circleA) coincidentPoints();
            else onAxis();
        } else if (pa.kind == Prim::Kind::Point && pb.kind == Prim::Kind::Point && (sphereA || sphereB)) {
            coincidentPoints();
        } else {
            setBadRef(S, m);
        }
        return true;
    }
    if (m.type() != "coincident") return false;
    if (const auto circle = centrePointCircle(r.a.prim, m.refModes()[0], r.b.prim, m.refModes()[1])) {
        const bool first = *circle == 0;
        const Ref& A = first ? r.a : r.b;
        const Ref& B = first ? r.b : r.a;
        const int ia = first ? r.ia : r.ib, ib = first ? r.ib : r.ia, oa = first ? offA : offB, ob = first ? offB : offA;
        for (int c = 0; c < 3; ++c)
            addPairEq(S, ri, params, A, ia, oa, B, ib, ob,
                      [Ld, c](const V& PA, const V&, const V&, const V&, const V& PB, const V&) { return (PB[size_t(c)] - PA[size_t(c)]) / Ld; }, false);
        return true;
    }
    const Ordered o = ordered(r.a.prim, m.refModes()[0], r.b.prim, m.refModes()[1]);
    if (!fromSurface(o.a) && !fromSurface(o.b)) return false;
    if (o.pair == Pair::None) {
        setBadRef(S, m);
        return true;
    }
    const Ref& A = o.swapped ? r.b : r.a;
    const Ref& B = o.swapped ? r.a : r.b;
    const int ia = o.swapped ? r.ib : r.ia, ib = o.swapped ? r.ia : r.ib;
    const int oa = o.swapped ? offB : offA, ob = o.swapped ? offA : offB;
    auto add = [&](EqFn g, bool aux = false) { addPairEq(S, ri, params, A, ia, oa, B, ib, ob, std::move(g), aux); };
    auto parallel = [&] {
        add([](const V&, const V&, const V& UA, const V&, const V&, const V& WB) { return dot(WB, UA); }, true);
        add([](const V&, const V&, const V&, const V& VA, const V&, const V& WB) { return dot(WB, VA); }, true);
    };
    auto samePoint = [&] {
        for (int c = 0; c < 3; ++c)
            add([Ld, c](const V& PA, const V&, const V&, const V&, const V& PB, const V&) { return (PB[size_t(c)] - PA[size_t(c)]) / Ld; });
    };
    auto onAxis = [&] {
        add([Ld](const V& PA, const V&, const V& UA, const V&, const V& PB, const V&) { return dot(sub(PB, PA), UA) / Ld; });
        add([Ld](const V& PA, const V&, const V&, const V& VA, const V& PB, const V&) { return dot(sub(PB, PA), VA) / Ld; });
    };
    const Prim& pa = A.prim;
    switch (o.pair) {
        case Pair::PlaneCircle:
            parallel();
            add([Ld](const V& PA, const V& WA, const V&, const V&, const V& PB, const V&) { return dot(sub(PB, PA), WA) / Ld; });
            break;
        case Pair::CircleCircle:
        case Pair::ConeCone:
        case Pair::TorusTorus:
            parallel();
            samePoint();
            break;
        case Pair::CylinderCylinder:
            parallel();
            onAxis();
            break;
        case Pair::SphereSphere: samePoint(); break;
        case Pair::LineCylinder: {
            const double R = B.prim.R;
            parallel();
            add([Ld, R](const V& PA, const V& WA, const V&, const V&, const V& PB, const V&) { return (axisDistance(PA, WA, PB) - D(R)) / Ld; });
            break;
        }
        case Pair::CirclePoint: {
            const double R = pa.R;
            add([Ld](const V& PA, const V& WA, const V&, const V&, const V& PB, const V&) { return dot(sub(PB, PA), WA) / Ld; });
            add([Ld, R](const V& PA, const V& WA, const V&, const V&, const V& PB, const V&) { return (axisDistance(PA, WA, PB) - D(R)) / Ld; });
            break;
        }
        case Pair::CylinderPoint: {
            const double R = pa.R;
            add([Ld, R](const V& PA, const V& WA, const V&, const V&, const V& PB, const V&) { return (axisDistance(PA, WA, PB) - D(R)) / Ld; });
            break;
        }
        case Pair::ConePoint: {
            const double al = std::abs(pa.alpha);
            const double h0 = (S.startPoint(B, ib) - S.startPoint(A, ia)).dot(S.startDir(A, ia).normalized());
            const double sg = h0 < -1e-12 * S.L ? -1.0 : 1.0;
            const double ca = std::cos(al), sa = std::sin(al);
            add([Ld, ca, sa, sg](const V& PA, const V& WA, const V&, const V&, const V& PB, const V&) {
                const D h = dot(sub(PB, PA), WA);
                return (axisDistance(PA, WA, PB) * D(ca) - h * D(sg * sa)) / Ld;
            });
            break;
        }
        case Pair::SpherePoint: {
            const double R = pa.R;
            add([Ld, R](const V& PA, const V&, const V&, const V&, const V& PB, const V&) { return (norm(sub(PB, PA)) - D(R)) / Ld; });
            break;
        }
        case Pair::TorusPoint: {
            const double R = pa.R, rho = pa.rho;
            add([Ld, R, rho](const V& PA, const V& WA, const V&, const V&, const V& PB, const V&) {
                const D h = dot(sub(PB, PA), WA), t = axisDistance(PA, WA, PB) - D(R);
                return (dsqrt(t * t + h * h) - D(rho)) / Ld;
            });
            break;
        }
        case Pair::None: break;
    }
    return true;
}

}

bool mateCoincidenceImpossible(const kernel::Kernel& k, const AssemblyState& st, const std::array<std::string, 2>& refs) {
    std::optional<Error> err;
    const auto a = mate_detail::resolveRef(k, st, refs[0], err);
    const auto b = a ? mate_detail::resolveRef(k, st, refs[1], err) : std::nullopt;
    if (!a || !b) return false;
    using mate_detail::Obj;
    Obj x = mate_detail::objectOf(a->prim, "surface"), y = mate_detail::objectOf(b->prim, "surface");
    if (mate_detail::rankOf(y) < mate_detail::rankOf(x)) std::swap(x, y);
    if (x == Obj::Plane) return y == Obj::Cylinder || y == Obj::Cone || y == Obj::Sphere || y == Obj::Torus;
    return (x == Obj::Cylinder && (y == Obj::Sphere || y == Obj::Cone)) || (x == Obj::Cone && (y == Obj::Sphere || y == Obj::Cylinder));
}

std::optional<double> mateConcentricAngle(const kernel::Kernel& k, const AssemblyState& st, const std::array<std::string, 2>& refs) {
    std::optional<Error> err;
    const auto a = mate_detail::resolveRef(k, st, refs[0], err);
    const auto b = a ? mate_detail::resolveRef(k, st, refs[1], err) : std::nullopt;
    const auto axial = [](const MatePrimitive& p) { return p.kind == MatePrimitive::Kind::Axis || p.kind == MatePrimitive::Kind::Line; };
    if (!a || !b || !axial(a->prim) || !axial(b->prim)) return std::nullopt;
    auto rot = [&](const mate_detail::Ref& r) -> Eigen::Matrix3d {
        if (r.top.empty()) return Eigen::Matrix3d::Identity();
        const auto* e = st.find(r.top);
        return e ? e->world.R : Eigen::Matrix3d::Identity();
    };
    const Vec3 wa = (rot(*a) * a->prim.w).normalized();
    const Vec3 ea = rot(*a) * mate_detail::rimReference(a->prim.w), eb = rot(*b) * mate_detail::rimReference(b->prim.w);
    return std::atan2(ea.cross(eb).dot(wa), ea.dot(eb));
}

std::string mateAngleBranch(const kernel::Kernel& k, const AssemblyState& st, const std::array<std::string, 2>& refs, double theta) {
    const auto a = worldMatePrimitive(k, st, refs[0]);
    const auto b = a ? worldMatePrimitive(k, st, refs[1]) : std::nullopt;
    if (!a || !b || a->kind == MatePrimitive::Kind::Point || b->kind == MatePrimitive::Kind::Point) return {};
    const double phi = std::acos(std::clamp(a->w.normalized().dot(b->w.normalized()), -1.0, 1.0));
    return std::abs(phi - theta) <= std::abs(phi - (PI - theta)) ? "direct" : "supplement";
}

}
