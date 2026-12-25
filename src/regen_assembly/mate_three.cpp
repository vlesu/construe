// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen_assembly/mate_detail.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/types.h"

#include <algorithm>
#include <cmath>

namespace construe::regen::mate_detail {

std::array<std::string, 3> mateSides(const doc::Mate& m) {
    auto at = [&](size_t i) { return i < m.refs().size() ? m.refs()[i] : std::string(); };
    if (m.type() == "width") return {at(0), at(2), at(1)};
    if (m.type() == "symmetric") return {at(0), at(1), at(2)};
    return {at(0), at(1), std::string()};
}

std::optional<std::string> pathCurveMode(const Prim& curve, const Prim& point, int& bad) {
    using S = Prim::Surface;
    const bool straight = (curve.kind == Prim::Kind::Line || curve.kind == Prim::Kind::Axis) && curve.surface == S::None && !curve.frame;
    const bool circle = curve.surface == S::Circle;
    const bool free = curve.surface == S::FreeCurve;
    if (!straight && !circle && !free) {
        bad = 0;
        return std::nullopt;
    }
    if (point.kind != Prim::Kind::Point || point.surface != S::None || point.frame) {
        bad = 1;
        return std::nullopt;
    }
    return std::string(circle ? "surface" : "axis");
}

bool addThreeRefEquations(MateSystem& S, size_t ri, const std::vector<int>& params, int offA, int offB) {
    const RM& r = S.rms[ri];
    const doc::Mate& m = *r.m;
    if (m.type() != "symmetric" && m.type() != "width") return false;
    auto setError = [&](const std::string& ref) {
        for (auto& ms : S.st.mates)
            if (ms.id == m.id()) ms.error = Error("ASM_MATE_BAD_REF").with("id", m.id()).with("ref", ref);
    };
    const auto sides = mateSides(m);
    if (!r.c) {
        setError(sides[2]);
        return true;
    }
    int offC = 0;
    if (r.ic >= 0 && S.freeUnknown(r.ic)) {
        if (r.ic == r.ia) offC = offA;
        else if (r.ic == r.ib) offC = offB;
        else {
            setError(sides[2]);
            return true;
        }
    }
    using K = Prim::Kind;
    using Surf = Prim::Surface;
    auto general = [](const Prim& p) { return p.surface == Surf::Freeform || p.surface == Surf::FreeCurve || p.frame; };
    auto axisKind = [](K k) { return k == K::Axis || k == K::Line; };
    const Prim& pa = r.a.prim;
    const Prim& pb = r.b.prim;
    const Prim& pc = r.c->prim;
    const bool symmetric = m.type() == "symmetric";
    if (symmetric) {
        if (pc.kind != K::Plane || general(pc)) {
            setError(sides[2]);
            return true;
        }
        const bool same = (pa.kind == pb.kind) || (axisKind(pa.kind) && axisKind(pb.kind));
        if (general(pa) || general(pb) || !same) {
            setError(general(pa) ? sides[0] : sides[1]);
            return true;
        }
    } else {
        if (pa.kind != K::Plane || general(pa)) {
            setError(m.refs()[0]);
            return true;
        }
        if (pc.kind != K::Plane || general(pc) ||
            std::abs(S.startDir(r.a, r.ia).normalized().dot(S.startDir(*r.c, r.ic).normalized())) < 1.0 - MATE_SIDE_EPS) {
            setError(m.refs()[1]);
            return true;
        }
        if (general(pb)) {
            setError(m.refs()[2]);
            return true;
        }
    }
    const double L = S.L;
    const MateSystem* sp = &S;
    const Ref A = r.a, B = r.b, C = *r.c;
    const int ia = r.ia, ib = r.ib, ic = r.ic;
    const int oa = std::max(offA, 0), ob = std::max(offB, 0), oc = offC;
    const auto [uA, vA] = orthoPair(pa.w);
    struct World {
        V PA, WA, UA, VA, PB, WB, PC, WC;
    };
    auto world = [=](const D* x) {
        World w;
        V dummy;
        sp->worldPrim(A, ia, x, oa, w.PA, w.WA);
        sp->worldPrim(B, ib, x, ob, w.PB, w.WB);
        sp->worldPrim(C, ic, x, oc, w.PC, w.WC);
        Ref ru = A;
        ru.prim.w = uA;
        sp->worldPrim(ru, ia, x, oa, dummy, w.UA);
        ru.prim.w = vA;
        sp->worldPrim(ru, ia, x, oa, dummy, w.VA);
        return w;
    };
    auto add = [&](std::function<D(const World&)> g, bool aux = false) {
        auto fn = std::make_shared<MateFn>();
        fn->n = int(params.size());
        fn->f = [world, g](const D* x) { return g(world(x)); };
        S.sys.equations.push_back({uint64_t(ri + 1), params, fn, aux});
    };
    const D Ld(L);
    if (symmetric) {
        auto refl = [](const World& w, const V& q) { return sub(q, mul(w.WC, D(2.0) * dot(sub(q, w.PC), w.WC))); };
        auto refld = [](const World& w, const V& d) { return sub(d, mul(w.WC, D(2.0) * dot(d, w.WC))); };
        if (pa.kind == K::Point) {
            for (int c = 0; c < 3; ++c)
                add([=](const World& w) { return (w.PB[size_t(c)] - refl(w, w.PA)[size_t(c)]) / Ld; });
        } else {
            add([=](const World& w) { return dot(w.WB, refld(w, w.UA)); }, true);
            add([=](const World& w) { return dot(w.WB, refld(w, w.VA)); }, true);
            if (pa.kind == K::Plane) {
                add([=](const World& w) { return dot(sub(w.PB, refl(w, w.PA)), refld(w, w.WA)) / Ld; });
            } else {
                add([=](const World& w) { return dot(sub(w.PB, refl(w, w.PA)), refld(w, w.UA)) / Ld; });
                add([=](const World& w) { return dot(sub(w.PB, refl(w, w.PA)), refld(w, w.VA)) / Ld; });
            }
        }
        return true;
    }
    auto h = [](const World& w) { return dot(sub(w.PB, w.PA), w.WA) - dot(sub(w.PC, w.PA), w.WA) * D(0.5); };
    if (pb.kind == K::Plane) {
        add([](const World& w) { return dot(w.WB, w.UA); }, true);
        add([](const World& w) { return dot(w.WB, w.VA); }, true);
    } else if (axisKind(pb.kind)) {
        add([](const World& w) { return dot(w.WB, w.WA); });
    }
    add([=](const World& w) { return h(w) / Ld; });
    return true;
}

}
