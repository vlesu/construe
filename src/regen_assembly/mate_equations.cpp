// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen_assembly/mate_detail.h"
#include "kernel/operation_params.h"
#include "kernel/tolerances.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/types.h"

#include <Eigen/Geometry>

#include <algorithm>

namespace construe::regen {

bool mateRefHasMode(const std::string& type, const MatePrimitive& prim) {
    using S = MatePrimitive::Surface;
    return (type == "coincident" || type == "distance") && prim.surface != S::None && prim.surface != S::Freeform && prim.surface != S::FreeCurve;
}

bool mateReadingSupported(const std::string& type, const MatePrimitive& a, const std::string& modeA, const MatePrimitive& b,
                          const std::string& modeB) {
    if (const auto g = mate_detail::generalPair(type, a, modeA, b, modeB); g.general) return g.supported;
    if (type != "coincident" && (modeA == "center" || modeB == "center")) return false;
    if (type == "distance") return mate_detail::distancePair(type, a, modeA, b, modeB, {}).supported;
    if (type == "coincident") return mate_detail::coincidentReadingSupported(a, modeA, b, modeB);
    if (mateRefHasMode(type, a) && modeA == "surface") return false;
    if (mateRefHasMode(type, b) && modeB == "surface") return false;
    return true;
}

}

namespace construe::regen::mate_detail {

void addEquations(MateSystem& S) {
    auto& unk = S.unk;
    auto& rms = S.rms;
    auto& sys = S.sys;
    auto& st = S.st;
    const auto& opts = S.opts;
    const double L = S.L;
    const MateSystem* sp = &S;
    auto worldPrim = [sp](const Ref& r, int ui, const D* x, int off, V& p, V& w) { sp->worldPrim(r, ui, x, off, p, w); };
    for (size_t ri = 0; ri < rms.size(); ++ri) {
        const RM& r = rms[ri];
        const auto& m = *r.m;
        std::vector<int> params;
        int offA = -1, offB = -1;
        if (r.ia >= 0 && unk[size_t(r.ia)].free) {
            offA = int(params.size());
            for (int i = 0; i < 6; ++i) params.push_back(unk[size_t(r.ia)].first + i);
        }
        if (r.ib >= 0 && unk[size_t(r.ib)].free && r.ib != r.ia) {
            offB = int(params.size());
            for (int i = 0; i < 6; ++i) params.push_back(unk[size_t(r.ib)].first + i);
        } else if (r.ib >= 0 && r.ib == r.ia) {
            offB = offA;
        }
        if (params.empty()) continue;
        if (addKinematicEquations(S, ri, params, offA, offB)) continue;
        if (addDriveEquations(S, ri, params, offA, offB)) continue;
        if (addThreeRefEquations(S, ri, params, offA, offB)) continue;
        if (r.general && addGeneralEquations(S, ri, params, offA, offB)) continue;
        if (addDistanceEquations(S, ri, params, offA, offB)) continue;
        if (addCoincEquations(S, ri, params, offA, offB)) continue;
        Ref A = r.a, B = r.b;
        int ia = r.ia, ib = r.ib, oa = offA, ob = offB;
        auto kindRank = [](Prim::Kind kk) { return kk == Prim::Kind::Plane ? 0 : (kk == Prim::Kind::Axis || kk == Prim::Kind::Line) ? 1 : 2; };
        if (m.type() != "lock" && m.type() != "csys" && kindRank(A.prim.kind) > kindRank(B.prim.kind)) std::swap(A, B), std::swap(ia, ib), std::swap(oa, ob);
        const Prim pa = A.prim, pb = B.prim;
        const bool planes = pa.kind == Prim::Kind::Plane && pb.kind == Prim::Kind::Plane;
        const bool axisA = pa.kind == Prim::Kind::Axis || pa.kind == Prim::Kind::Line;
        const bool axisB = pb.kind == Prim::Kind::Axis || pb.kind == Prim::Kind::Line;
        const auto [uA, vA] = orthoPair(pa.w);
        auto add = [&](std::function<D(const V& PA, const V& WA, const V& UA, const V& VA, const V& PB, const V& WB)> g, bool aux = false) {
            auto fn = std::make_shared<MateFn>();
            fn->n = int(params.size());
            const Ref Ac = A, Bc = B;
            const int iac = ia, ibc = ib, oac = oa, obc = ob;
            const Vec3 uAc = uA, vAc = vA;
            fn->f = [=](const D* x) {
                V PA, WA, PB, WB, UA, VA, dummy;
                worldPrim(Ac, iac, x, std::max(oac, 0), PA, WA);
                worldPrim(Bc, ibc, x, std::max(obc, 0), PB, WB);
                Ref ru = Ac;
                ru.prim.w = uAc;
                worldPrim(ru, iac, x, std::max(oac, 0), dummy, UA);
                ru.prim.w = vAc;
                worldPrim(ru, iac, x, std::max(oac, 0), dummy, VA);
                return g(PA, WA, UA, VA, PB, WB);
            };
            sys.equations.push_back({uint64_t(ri + 1), params, fn, aux});
        };
        const D Ld(L);
        auto orient2 = [&](bool aux) {
            add([](const V&, const V&, const V& UA, const V&, const V&, const V& WB) { return dot(WB, UA); }, aux);
            add([](const V&, const V&, const V&, const V& VA, const V&, const V& WB) { return dot(WB, VA); }, aux);
        };
        bool ok = true;
        std::string gearDetail;
        const std::string& t = m.type();
        if (t == "coincident" && planes) {
            orient2(true);
            add([Ld](const V& PA, const V& WA, const V&, const V&, const V& PB, const V&) { return dot(sub(PB, PA), WA) / Ld; });
        } else if (t == "coincident" && pa.kind == Prim::Kind::Plane && pb.kind == Prim::Kind::Point) {
            add([Ld](const V& PA, const V& WA, const V&, const V&, const V& PB, const V&) { return dot(sub(PB, PA), WA) / Ld; });
        } else if (t == "coincident" && pa.kind == Prim::Kind::Point && pb.kind == Prim::Kind::Point) {
            for (int c = 0; c < 3; ++c)
                add([Ld, c](const V& PA, const V&, const V&, const V&, const V& PB, const V&) { return (PB[size_t(c)] - PA[size_t(c)]) / Ld; });
        } else if (t == "coincident" && axisA && axisB) {
            orient2(true);
            add([Ld](const V& PA, const V&, const V& UA, const V&, const V& PB, const V&) { return dot(sub(PB, PA), UA) / Ld; });
            add([Ld](const V& PA, const V&, const V&, const V& VA, const V& PB, const V&) { return dot(sub(PB, PA), VA) / Ld; });
        } else if (t == "coincident" && axisA && pb.kind == Prim::Kind::Point) {
            add([Ld](const V& PA, const V&, const V& UA, const V&, const V& PB, const V&) { return dot(sub(PB, PA), UA) / Ld; });
            add([Ld](const V& PA, const V&, const V&, const V& VA, const V& PB, const V&) { return dot(sub(PB, PA), VA) / Ld; });
        } else if (t == "coincident" && pa.kind == Prim::Kind::Plane && axisB) {
            add([](const V&, const V& WA, const V&, const V&, const V&, const V& WB) { return dot(WB, WA); });
            add([Ld](const V& PA, const V& WA, const V&, const V&, const V& PB, const V&) { return dot(sub(PB, PA), WA) / Ld; });
        } else if (t == "angle" && pa.kind != Prim::Kind::Point && pb.kind != Prim::Kind::Point && r.angleParallel) {
            orient2(false);
        } else if (t == "angle" && pa.kind != Prim::Kind::Point && pb.kind != Prim::Kind::Point) {
            const double th = r.theta;
            add([th](const V&, const V& WA, const V&, const V&, const V&, const V& WB) { return datan2(norm(cross(WA, WB)), dot(WA, WB)) - D(th); });
        } else if (t == "parallel" && pa.kind != Prim::Kind::Point && pb.kind != Prim::Kind::Point) {
            orient2(false);
        } else if (t == "perpendicular" && pa.kind != Prim::Kind::Point && pb.kind != Prim::Kind::Point) {
            add([](const V&, const V& WA, const V&, const V&, const V&, const V& WB) { return dot(WA, WB); });
        } else if (t == "screw" && axisA && axisB) {
            const double P = r.value;
            if (std::abs(P) <= kernel::KERNEL_MIN_DIMENSION) {
                for (auto& ms : st.mates)
                    if (ms.id == m.id()) ms.error = Error("ASM_MATE_BAD_REF").with("id", m.id()).with("ref", m.refs()[1]).with("detail", "pitch");
                continue;
            }
            orient2(true);
            add([Ld](const V& PA, const V&, const V& UA, const V&, const V& PB, const V&) { return dot(sub(PB, PA), UA) / Ld; });
            add([Ld](const V& PA, const V&, const V&, const V& VA, const V& PB, const V&) { return dot(sub(PB, PA), VA) / Ld; });
            if (!opts.translationOnly) {
                const Vec3 uAl = rimReference(pa.w), uBl = rimReference(pb.w);
                const Ref Ac = A, Bc = B;
                const int iac = ia, ibc = ib, oac = std::max(oa, 0), obc = std::max(ob, 0);
                auto turnShift = [=](const D* x) {
                    V PA, WA, PB, WB, UA, UB, dummy;
                    worldPrim(Ac, iac, x, oac, PA, WA);
                    worldPrim(Bc, ibc, x, obc, PB, WB);
                    Ref ru = Ac;
                    ru.prim.w = uAl;
                    worldPrim(ru, iac, x, oac, dummy, UA);
                    ru = Bc;
                    ru.prim.w = uBl;
                    worldPrim(ru, ibc, x, obc, dummy, UB);
                    return screwAnglesD(PA, WA, UA, PB, UB);
                };
                std::vector<D> x0;
                for (int pi : params) x0.push_back(D(sys.x0[size_t(pi)]));
                const auto a0 = turnShift(x0.data());
                const std::array<double, 2> ref = m.angles() ? *m.angles() : std::array<double, 2>{a0[0].v, a0[1].v};
                const double phiStart = a0[0].v;
                const double within = wrapPi(D(phiStart - ref[0])).v;
                const double turns = std::round((a0[1].v - ref[1]) / P - within / (2 * PI));
                const double phiTotal = within + 2 * PI * turns;
                auto fn = std::make_shared<MateFn>();
                fn->n = int(params.size());
                fn->f = [turnShift, ref, P, phiStart, phiTotal, L](const D* x) {
                    const auto a = turnShift(x);
                    const D phi = D(phiTotal) + wrapPi(a[0] - D(phiStart));
                    return (a[1] - D(ref[1]) - D(P / (2 * PI)) * phi) / D(L);
                };
                sys.equations.push_back({uint64_t(ri + 1), params, fn, false});
            }
        } else if (t == "gear") {
            using GK = GearPlan::Kind;
            const GearPlan gp = gearPlan(m, pa, pb, m.value() ? std::optional<double>(r.value) : std::nullopt);
            const Ref Ac = A, Bc = B;
            const int iac = ia, ibc = ib, oac = std::max(oa, 0), obc = std::max(ob, 0);
            const Vec3 qA = gearSideVector(pa), qB = gearSideVector(pb);
            auto anglesAt = [=](const D* x) {
                V PA, WA, PB, WB, QA, QB, dummy;
                worldPrim(Ac, iac, x, oac, PA, WA);
                worldPrim(Bc, ibc, x, obc, PB, WB);
                Ref ru = Ac;
                ru.prim.w = qA;
                worldPrim(ru, iac, x, oac, dummy, QA);
                ru = Bc;
                ru.prim.w = qB;
                worldPrim(ru, ibc, x, obc, dummy, QB);
                return gearPairAnglesD(gp, PA, WA, QA, PB, WB, QB);
            };
            auto reference = [&] {
                if (m.angles()) return *m.angles();
                std::vector<D> x0;
                for (int pi : params) x0.push_back(D(sys.x0[size_t(pi)]));
                const auto a0 = anglesAt(x0.data());
                return std::array<double, 2>{a0[0].v, a0[1].v};
            };
            auto coupling = [&](std::function<D(const std::array<D, 2>& a, const std::array<double, 2>& ref, const D* x)> res) {
                if (opts.translationOnly) return;
                auto fn = std::make_shared<MateFn>();
                fn->n = int(params.size());
                const std::array<double, 2> ref = reference();
                fn->f = [anglesAt, ref, res](const D* x) { return res(anglesAt(x), ref, x); };
                sys.equations.push_back({uint64_t(ri + 1), params, fn, false});
            };
            if (gp.kind == GK::None) {
                ok = false;
                gearDetail = gp.detail;
            } else if (gp.kind == GK::Rims) {
                const double rs = gp.dist;
                orient2(true);
                add([Ld, rs](const V& PA, const V& WA, const V&, const V&, const V& PB, const V&) {
                    return (norm(cross(sub(PB, PA), WA)) - D(rs)) / Ld;
                });
                const double za = pa.teeth, zb = pb.teeth, kappa = pa.r * pb.r > 0 ? 1.0 : -1.0, zs = za + zb;
                if (m.value() && !opts.translationOnly) {
                    const double i = r.value, sg = m.flip() ? -1.0 : 1.0, c = kappa * sg / i;
                    std::vector<D> x0;
                    for (int pi : params) x0.push_back(D(sys.x0[size_t(pi)]));
                    const auto s0 = anglesAt(x0.data());
                    const double a0s = s0[0].v, a1s = s0[1].v;
                    const bool stored = m.angles().has_value();
                    const std::array<double, 2> ref = stored ? *m.angles() : std::array<double, 2>{a0s, a1s};
                    double base = wrapPi(D(a0s - ref[0])).v;
                    if (const auto pc = r.prevCoord.find("angle"); pc != r.prevCoord.end() && stored) {
                        base = pc->second + wrapPi(D(a0s - ref[0] - pc->second)).v;
                    } else if (stored) {
                        double best = 1e300;
                        for (int kk = 0; kk <= GEAR_TURN_SEARCH; ++kk)
                            for (int sgn : {1, -1}) {
                                const double cand = wrapPi(D(a0s - ref[0])).v + 2 * PI * kk * sgn;
                                const double res = std::abs(wrapPi(D(a1s - ref[1] + c * cand)).v);
                                if (res < best - 1e-12) best = res, base = cand;
                                if (kk == 0) break;
                            }
                    }
                    auto fn = std::make_shared<MateFn>();
                    fn->n = int(params.size());
                    fn->f = [anglesAt, ref, base, a0s, c](const D* x) {
                        const auto a = anglesAt(x);
                        return wrapPi(a[1] - D(ref[1]) + D(c) * (D(base) + wrapPi(a[0] - D(a0s))));
                    };
                    sys.equations.push_back({uint64_t(ri + 1), params, fn, false});
                } else if (!m.value()) {
                    coupling([za, zb, kappa, zs](const std::array<D, 2>& a, const std::array<double, 2>& ref, const D*) {
                        return (D(za) * wrapPi(a[0] - D(ref[0])) + D(kappa * zb) * wrapPi(a[1] - D(ref[1]))) / D(zs);
                    });
                }
            } else if (gp.kind == GK::Rack) {
                const bool rf = gp.rackFirst;
                const Vec3 nLocal = rf ? qA : qB;
                const Ref Rr = rf ? A : B;
                const int ir = rf ? ia : ib, orr = rf ? oac : obc;
                auto normalAt = [=](const D* x) {
                    V dummy, N;
                    Ref ru = Rr;
                    ru.prim.w = nLocal;
                    worldPrim(ru, ir, x, orr, dummy, N);
                    return N;
                };
                auto addN = [&](std::function<D(const V& PP, const V& WP, const V& PR, const V& WR, const V& NR)> g) {
                    auto fn = std::make_shared<MateFn>();
                    fn->n = int(params.size());
                    fn->f = [=](const D* x) {
                        V PA, WA, PB, WB;
                        worldPrim(Ac, iac, x, oac, PA, WA);
                        worldPrim(Bc, ibc, x, obc, PB, WB);
                        const V N = normalAt(x);
                        return rf ? g(PB, WB, PA, WA, N) : g(PA, WA, PB, WB, N);
                    };
                    sys.equations.push_back({uint64_t(ri + 1), params, fn, false});
                };
                addN([](const V&, const V& WP, const V&, const V& WR, const V&) { return dot(WP, WR); });
                addN([](const V&, const V& WP, const V&, const V&, const V& NR) { return dot(WP, NR); });
                const double dist = gp.dist;
                addN([Ld, dist](const V& PP, const V&, const V& PR, const V&, const V& NR) { return (dot(sub(PP, PR), NR) - D(dist)) / Ld; });
                const double roll = gp.roll;
                auto kappaAt = [=](const D* x) {
                    V PA, WA, PB, WB;
                    worldPrim(Ac, iac, x, oac, PA, WA);
                    worldPrim(Bc, ibc, x, obc, PB, WB);
                    const V N = normalAt(x);
                    return rf ? dot(cross(WB, N), WA) : dot(cross(WA, N), WB);
                };
                coupling([rf, roll, Ld, kappaAt](const std::array<D, 2>& a, const std::array<double, 2>& ref, const D* x) {
                    const D phi = rf ? a[1] : a[0], sh = rf ? a[0] : a[1];
                    const double phi0 = rf ? ref[1] : ref[0], s0 = rf ? ref[0] : ref[1];
                    return (sh - D(s0) - D(roll) * kappaAt(x) * wrapPi(phi - D(phi0))) / Ld;
                });
            } else if (gp.kind == GK::BevelRims) {
                for (int k = 0; k < 3; ++k)
                    add([Ld, k](const V& PA, const V&, const V&, const V&, const V& PB, const V&) { return (PB[size_t(k)] - PA[size_t(k)]) / Ld; });
                const double sg = gp.sigma;
                add([sg](const V&, const V& WA, const V&, const V&, const V&, const V& WB) { return datan2(norm(cross(WA, WB)), dot(WA, WB)) - D(sg); });
                const double i = gp.ratio;
                coupling([i](const std::array<D, 2>& a, const std::array<double, 2>& ref, const D*) {
                    return wrapPi(a[1] - D(ref[1]) + D(i) * wrapPi(a[0] - D(ref[0])));
                });
            } else if (gp.kind == GK::WormPair) {
                const bool wf = gp.wormFirst;
                const double aw = gp.dist, mid = gp.mid;
                add([](const V&, const V& WA, const V&, const V&, const V&, const V& WB) { return dot(WA, WB); });
                std::vector<D> x0;
                for (int pi : params) x0.push_back(D(sys.x0[size_t(pi)]));
                auto across = [wf](const V& PA, const V& WA, const V& PB, const V& WB) {
                    const V c = cross(WA, WB);
                    return dot(wf ? sub(PB, PA) : sub(PA, PB), c) / norm(c);
                };
                V PA0, WA0, PB0, WB0;
                worldPrim(A, ia, x0.data(), std::max(oa, 0), PA0, WA0);
                worldPrim(B, ib, x0.data(), std::max(ob, 0), PB0, WB0);
                const double sgn = across(PA0, WA0, PB0, WB0).v < 0 ? -1.0 : 1.0;
                add([Ld, aw, sgn, across](const V& PA, const V& WA, const V&, const V&, const V& PB, const V& WB) {
                    return (D(sgn) * across(PA, WA, PB, WB) - D(aw)) / Ld;
                });
                add([Ld, mid, wf](const V& PA, const V& WA, const V&, const V&, const V& PB, const V& WB) {
                    const V& Pw = wf ? PA : PB;
                    const V& Ph = wf ? PB : PA;
                    const V& Wh = wf ? WB : WA;
                    return dot(sub(Pw, mate_detail::add(Ph, mul(Wh, D(mid)))), Wh) / Ld;
                });
                const double i = gp.ratio;
                coupling([i, wf](const std::array<D, 2>& a, const std::array<double, 2>& ref, const D*) {
                    const int w = wf ? 0 : 1, h = wf ? 1 : 0;
                    return wrapPi(a[size_t(h)] - D(ref[size_t(h)]) + D(i) * wrapPi(a[size_t(w)] - D(ref[size_t(w)])));
                });
            } else {
                if (gp.kind == GK::Ratio) orient2(false);
                const double i = gp.ratio;
                coupling([i](const std::array<D, 2>& a, const std::array<double, 2>& ref, const D*) {
                    return wrapPi(a[1] - D(ref[1]) + D(i) * wrapPi(a[0] - D(ref[0])));
                });
            }
        } else if (t == "lock" && m.relative()) {
            const auto& q = *m.relative();
            const Eigen::Quaterniond rq(q[0], q[1], q[2], q[3]);
            const Eigen::Matrix3d Rrel = rq.normalized().toRotationMatrix();
            const Vec3 trel(q[4], q[5], q[6]);
            auto lockEq = [&](std::function<D(const V&, const V&)> g, const Vec3& qa, const Vec3& qb, bool dir) {
                Ref ra = A, rb = B;
                ra.prim = {Prim::Kind::Point, dir ? Vec3::Zero() : qa, dir ? qa : Vec3::UnitZ(), 0};
                rb.prim = {Prim::Kind::Point, dir ? Vec3::Zero() : qb, dir ? qb : Vec3::UnitZ(), 0};
                auto fn = std::make_shared<MateFn>();
                fn->n = int(params.size());
                const int iac = ia, ibc = ib, oac = oa, obc = ob;
                fn->f = [=](const D* x) {
                    V PA, WA, PB, WB;
                    worldPrim(ra, iac, x, std::max(oac, 0), PA, WA);
                    worldPrim(rb, ibc, x, std::max(obc, 0), PB, WB);
                    return dir ? g(WA, WB) : g(PA, PB);
                };
                sys.equations.push_back({uint64_t(ri + 1), params, fn, false});
            };
            for (int c = 0; c < 3; ++c)
                lockEq([Ld, c](const V& PA, const V& PB) { return (PB[size_t(c)] - PA[size_t(c)]) / Ld; }, trel, Vec3::Zero(), false);
            const Vec3 xA = Rrel * Vec3::UnitX(), yA = Rrel * Vec3::UnitY(), zA = Rrel * Vec3::UnitZ();
            lockEq([](const V& WA, const V& WB) { return dot(WA, WB); }, yA, Vec3::UnitX(), true);
            lockEq([](const V& WA, const V& WB) { return dot(WA, WB); }, zA, Vec3::UnitX(), true);
            lockEq([](const V& WA, const V& WB) { return dot(WA, WB); }, zA, Vec3::UnitY(), true);
            (void)xA;
        } else if (t == "csys" && pa.frame && pb.frame) {
            auto frameEq = [&](std::function<D(const V&, const V&)> g, const Prim& qa, const Prim& qb, bool dir) {
                Ref ra = A, rb = B;
                ra.prim = qa, rb.prim = qb;
                auto fn = std::make_shared<MateFn>();
                fn->n = int(params.size());
                const int iac = ia, ibc = ib, oac = oa, obc = ob;
                fn->f = [=](const D* x) {
                    V PA, WA, PB, WB;
                    worldPrim(ra, iac, x, std::max(oac, 0), PA, WA);
                    worldPrim(rb, ibc, x, std::max(obc, 0), PB, WB);
                    return dir ? g(WA, WB) : g(PA, PB);
                };
                sys.equations.push_back({uint64_t(ri + 1), params, fn, false});
            };
            auto dirPrim = [](const Vec3& d) {
                Prim q;
                q.w = d.normalized();
                return q;
            };
            for (int c = 0; c < 3; ++c)
                frameEq([Ld, c](const V& PA, const V& PB) { return (PB[size_t(c)] - PA[size_t(c)]) / Ld; }, pa, pb, false);
            const Vec3 yA = pa.w.cross(pa.x), yB = pb.w.cross(pb.x);
            frameEq([](const V& WA, const V& WB) { return dot(WA, WB); }, dirPrim(yA), dirPrim(pb.x), true);
            frameEq([](const V& WA, const V& WB) { return dot(WA, WB); }, dirPrim(pa.w), dirPrim(pb.x), true);
            frameEq([](const V& WA, const V& WB) { return dot(WA, WB); }, dirPrim(pa.w), dirPrim(yB), true);
        } else {
            ok = false;
        }
        if (!ok) {
            const std::string bad = t == "csys" && !r.a.prim.frame ? m.refs()[0] : m.refs()[1];
            for (auto& ms : st.mates)
                if (ms.id == m.id()) {
                    ms.error = Error("ASM_MATE_BAD_REF").with("id", m.id()).with("ref", bad);
                    if (!gearDetail.empty()) ms.error->with("detail", gearDetail);
                }
        }
    }
}

}
