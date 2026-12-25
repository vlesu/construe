// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen_assembly/mate_detail.h"
#include "regen_assembly/assembly_solve.h"
#include "regen/assembly_model.h"
#include "regen/part_model.h"
#include "regen/part_queries.h"
#include "kernel/tolerances.h"

#include <cmath>

namespace construe::regen::mate_detail {

Vec3 gearSideVector(const MatePrimitive& p) {
    if (p.gear && p.gear->form == "rack") return p.gear->ref.normalized();
    return rimReference(p.w);
}

GearPlan gearPlan(const doc::Mate& m, const MatePrimitive& a, const MatePrimitive& b, std::optional<double> value) {
    using K = GearPlan::Kind;
    GearPlan g;
    auto fail = [&](const std::string& d) {
        g.kind = K::None, g.detail = d;
        return g;
    };
    const bool axA = a.kind == MatePrimitive::Kind::Axis || a.kind == MatePrimitive::Kind::Line;
    const bool axB = b.kind == MatePrimitive::Kind::Axis || b.kind == MatePrimitive::Kind::Line;
    if (!axA || !axB) return fail("");
    auto rack = [](const MatePrimitive& p) { return p.gear && p.gear->form == "rack"; };
    auto rim = [&](const MatePrimitive& p) { return p.gear && !rack(p) && p.teeth > 0 && p.r != 0; };
    if (value && !(std::abs(*value) > 0)) return fail("value");
    if (m.gearKind() == "bevel" || m.gearKind() == "worm") {
        g.kind = m.gearKind() == "bevel" ? K::Bevel : K::Worm;
        if (value) g.ratio = *value;
        else if (g.kind == K::Bevel && a.teeth > 0 && b.teeth > 0) g.ratio = double(a.teeth) / b.teeth;
        else if (g.kind == K::Worm && m.starts() && b.teeth > 0) g.ratio = double(*m.starts()) / b.teeth;
        else return fail("value");
        return g;
    }
    const std::string fa = a.gear ? a.gear->form : std::string(), fb = b.gear ? b.gear->form : std::string();
    if (fa == "bevel" || fb == "bevel") {
        if (fa != "bevel" || fb != "bevel") return fail("bevel");
        const GearEntry &ga = *a.gear, &gb = *b.gear;
        if (std::abs(ga.module - gb.module) > 1e-9 * std::max(ga.module, gb.module)) return fail("module");
        if (std::abs(ga.shaftAngle - gb.shaftAngle) > 1e-9 || ga.mateTeeth != gb.teeth || gb.mateTeeth != ga.teeth) return fail("mate");
        g.kind = K::BevelRims;
        g.sigma = ga.shaftAngle;
        g.ratio = value ? *value : double(ga.teeth) / gb.teeth;
        return g;
    }
    if (fa == "worm" || fb == "worm" || fa == "wormWheel" || fb == "wormWheel") {
        if (!((fa == "worm" && fb == "wormWheel") || (fa == "wormWheel" && fb == "worm"))) return fail("worm");
        const MatePrimitive &pw = fa == "worm" ? a : b, &ph = fa == "worm" ? b : a;
        const GearEntry &w = *pw.gear, &wh = *ph.gear;
        if (std::abs(w.module - wh.module) > 1e-9 * std::max(w.module, wh.module)) return fail("module");
        if (std::abs(w.diameterFactor - wh.diameterFactor) > 1e-9 || w.starts != wh.starts) return fail("mate");
        g.kind = K::WormPair;
        g.wormFirst = fa == "worm";
        g.dist = wh.workingDistance;
        g.mid = (wh.origin + 0.5 * wh.width * wh.dir.normalized() - ph.p).dot(ph.w.normalized());
        g.ratio = value ? *value : double(w.starts) / wh.teeth;
        return g;
    }
    if (rack(a) != rack(b)) {
        const MatePrimitive& p = rack(a) ? b : a;
        const MatePrimitive& r = rack(a) ? a : b;
        if (!rim(p) || p.gear->internal) return fail("rack");
        const GearEntry &gp = *p.gear, &gr = *r.gear;
        if (std::abs(gp.module - gr.module) > 1e-9 * std::max(gp.module, gr.module)) return fail("module");
        if (std::abs(gp.beta - gr.beta) > 1e-9) return fail("helix");
        if (gp.beta > 0 && gp.left == gr.left) return fail("hand");
        g.kind = K::Rack;
        g.rackFirst = rack(a);
        g.roll = gp.d / 2;
        g.dist = m.pitchCenter() ? gp.d / 2 : gp.d / 2 + gp.shift * gp.module;
        return g;
    }
    if (rack(a) && rack(b)) return fail("rack");
    if (rim(a) && rim(b)) {
        if (a.r < 0 && b.r < 0) return fail("internal");
        if (value && !(*value > 0)) return fail("value");
        g.kind = K::Rims;
        g.dist = std::abs(a.r + b.r);
        if (!m.pitchCenter()) {
            auto pr = gearPair(*a.gear, *b.gear);
            if (!pr) {
                const std::string* d = pr.error().stringParam("detail");
                return fail(d ? *d : pr.error().code);
            }
            g.dist = pr->aw;
        }
        if (!(g.dist > kernel::KERNEL_MIN_DIMENSION)) return fail("distance");
        return g;
    }
    if (!value) return fail("value");
    g.kind = K::Ratio;
    g.ratio = *value;
    return g;
}

namespace {

struct WorldSide {
    Vec3 p, w, q;
};
WorldSide worldSide(const AssemblyState& st, const Ref& r) {
    const Motion3 M = r.top.empty() ? Motion3{} : st.find(r.top)->world;
    return {M.apply(r.prim.p), Vec3(M.applyDir(r.prim.w.normalized())).normalized(), Vec3(M.applyDir(gearSideVector(r.prim))).normalized()};
}

std::optional<std::pair<GearPlan, std::array<double, 2>>> currentAngles(const kernel::Kernel& k, const AssemblyState& st, const doc::Mate& m,
                                                                         std::array<WorldSide, 2>* sides = nullptr, std::array<Ref, 2>* refs = nullptr) {
    if (m.refs().size() != 2) return std::nullopt;
    std::optional<Error> e;
    auto a = resolveRef(k, st, m.refs()[0], e), b = a ? resolveRef(k, st, m.refs()[1], e) : std::nullopt;
    if (!a || !b) return std::nullopt;
    const GearPlan g = gearPlan(m, a->prim, b->prim, m.value() ? std::optional<double>(1.0) : std::nullopt);
    if (g.kind == GearPlan::Kind::None) return std::nullopt;
    const WorldSide A = worldSide(st, *a), B = worldSide(st, *b);
    const auto d = gearPairAnglesD(g, vec(A.p), vec(A.w), vec(A.q), vec(B.p), vec(B.w), vec(B.q));
    if (sides) *sides = {A, B};
    if (refs) *refs = {*a, *b};
    return std::make_pair(g, std::array<double, 2>{d[0].v, d[1].v});
}

double toothOffset(const AssemblyState& st, const Ref& r, const Vec3& n) {
    const GearEntry& g = *r.prim.gear;
    const double tau = 2 * PI / g.teeth;
    const double t = g.sector ? g.start + tau / 2 : g.start;
    const Vec3 dir = g.dir.normalized(), ref = g.ref.normalized();
    const Vec3 tooth = std::cos(t) * ref + std::sin(t) * dir.cross(ref);
    const Motion3 M = r.top.empty() ? Motion3{} : st.find(r.top)->world;
    const Vec3 tw = M.applyDir(tooth), uw = M.applyDir(rimReference(r.prim.w));
    return std::atan2(uw.cross(tw).dot(n), uw.dot(tw));
}

double nearestCongruent(double x, double target, double period) { return x + std::remainder(target - x, period); }

}

}

namespace construe::regen {

using namespace mate_detail;

std::optional<std::array<double, 2>> mateGearPairAngles(const kernel::Kernel& k, const AssemblyState& st, const doc::Mate& m) {
    const auto c = currentAngles(k, st, m);
    if (!c) return std::nullopt;
    return c->second;
}

std::optional<std::array<double, 2>> mateGearMeshAngles(const kernel::Kernel& k, const AssemblyState& st, const doc::Mate& m) {
    std::array<WorldSide, 2> sides;
    std::array<Ref, 2> refs;
    const auto c = currentAngles(k, st, m, &sides, &refs);
    if (!c) return std::nullopt;
    const auto& [g, cur] = *c;
    std::array<double, 2> out = cur;
    if (g.kind == GearPlan::Kind::Rims) {
        const Vec3 n = sides[0].w;
        const bool inA = refs[0].prim.r < 0, inB = refs[1].prim.r < 0;
        const double tA = 2 * PI / refs[0].prim.teeth, tB = 2 * PI / refs[1].prim.teeth;
        const double oA = toothOffset(st, refs[0], n), oB = toothOffset(st, refs[1], n);
        const double mesh = inB ? PI : 0.0;
        const double targetA = inA ? mesh - tA / 2 : (inB ? PI : 0.0), targetB = inB ? PI - tB / 2 : (inA ? 0.0 : PI - tB / 2);
        out[0] = nearestCongruent(cur[0] + oA, targetA, tA) - oA;
        out[1] = nearestCongruent(cur[1] + oB, targetB, tB) - oB;
    } else if (g.kind == GearPlan::Kind::Rack) {
        const int ip = g.rackFirst ? 1 : 0, ir = 1 - ip;
        const GearEntry& gr = *refs[size_t(ir)].prim.gear;
        const double tP = 2 * PI / refs[size_t(ip)].prim.teeth, pt = PI * gr.module / std::cos(gr.beta);
        const double oP = toothOffset(st, refs[size_t(ip)], sides[size_t(ip)].w);
        out[size_t(ip)] = nearestCongruent(cur[size_t(ip)] + oP, PI, tP) - oP;
        out[size_t(ir)] = nearestCongruent(cur[size_t(ir)], 0.0, pt);
    }
    return out;
}

}
