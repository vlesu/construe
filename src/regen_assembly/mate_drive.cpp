// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen_assembly/mate_detail.h"

#include "expr/expression.h"

#include <cmath>
#include <limits>

namespace construe::regen::mate_detail {

void addRotationCoupling(MateSystem& S, uint64_t owner, const std::vector<int>& params, const Ref& A, int ia, int oa, const Ref& B,
                         int ib, int ob, double kA, double kB, const std::optional<std::array<double, 2>>& angles) {
    const MateSystem* sp = &S;
    const Vec3 uAl = rimReference(A.prim.w), uBl = rimReference(B.prim.w);
    const Ref Ac = A, Bc = B;
    const int iac = ia, ibc = ib, oac = std::max(oa, 0), obc = std::max(ob, 0);
    auto anglesAt = [=](const D* x) {
        V PA, WA, PB, WB, UA, UB, dummy;
        sp->worldPrim(Ac, iac, x, oac, PA, WA);
        sp->worldPrim(Bc, ibc, x, obc, PB, WB);
        Ref ru = Ac;
        ru.prim.w = uAl;
        sp->worldPrim(ru, iac, x, oac, dummy, UA);
        ru = Bc;
        ru.prim.w = uBl;
        sp->worldPrim(ru, ibc, x, obc, dummy, UB);
        return gearAnglesD(PA, WA, UA, PB, UB);
    };
    std::array<double, 2> ref{};
    if (angles) {
        ref = *angles;
    } else {
        std::vector<D> x0;
        for (int pi : params) x0.push_back(D(S.sys.x0[size_t(pi)]));
        const auto a0 = anglesAt(x0.data());
        ref = {a0[0].v, a0[1].v};
    }
    auto fn = std::make_shared<MateFn>();
    fn->n = int(params.size());
    const double ks = std::abs(kA) + std::abs(kB);
    fn->f = [anglesAt, ref, kA, kB, ks](const D* x) {
        const auto a = anglesAt(x);
        return (D(kA) * wrapPi(a[0] - D(ref[0])) + D(kB) * wrapPi(a[1] - D(ref[1]))) / D(ks);
    };
    S.sys.equations.push_back({owner, params, fn, false});
}

void addDriveMates(MateSystem& S, const doc::Element& asmEl, const expr::VariableTable& vars, const expr::DocumentUnits& units,
                   const std::function<int(const std::string&)>& unknownFor) {
    for (const auto& fp : asmEl.features()) {
        const doc::Feature& f = *fp;
        if (f.type() != doc::FeatureType::Drive || f.suppressed() || !f.pattern()) continue;
        const Json& d = f.pattern()->def();
        if (!d.contains("wheels") || !d["wheels"].is_array()) continue;
        if (d.value("kind", std::string()) == "rope") continue;
        struct W {
            std::optional<Ref> ref;
            double q = 0, r = 0;
            int teeth = 0;
            bool inner = false;
            std::string role;
        };
        std::vector<W> ws;
        bool ok = true;
        for (const auto& wj : d["wheels"]) {
            W w;
            std::optional<Error> err;
            w.ref = resolveRef(S.k, S.st, wj.value("ref", std::string()), err, &S.opts.rigid);
            if (!w.ref || w.ref->prim.kind != Prim::Kind::Axis) {
                ok = false;
                break;
            }
            w.r = std::abs(w.ref->prim.r), w.teeth = w.ref->prim.teeth;
            auto field = [&](const char* key, bool length) -> std::optional<double> {
                if (!wj.contains(key)) return std::nullopt;
                auto q = expr::evaluateField(wj[key].get<std::string>(), length ? expr::Expected(expr::LENGTH) : expr::Expected(expr::DIMLESS), vars.env(), units);
                return q ? std::optional<double>(q->value) : std::nullopt;
            };
            if (auto v = field("radius", true)) w.r = *v;
            if (auto v = field("teeth", false)) w.teeth = int(std::lround(*v));
            w.inner = wj.value("side", std::string("outer")) == "inner";
            w.role = wj.value("role", std::string());
            if (!(w.r > 0)) {
                ok = false;
                break;
            }
            ws.push_back(w);
        }
        if (!ok || ws.size() < 2) continue;
        size_t driver = 0;
        for (size_t i = 0; i < ws.size(); ++i)
            if (ws[i].role == "driver") {
                driver = i;
                break;
            }
        const bool teeth = std::all_of(ws.begin(), ws.end(), [](const W& w) { return w.teeth > 0; });
        if (d.value("coupling", true) && !S.opts.translationOnly)
            for (size_t i = 0; i < ws.size(); ++i) {
                if (i == driver) continue;
                doc::Mate dm;
                dm.id() = f.id() + "/w" + std::to_string(i);
                dm.type() = "driveCoupling";
                dm.refs() = {d["wheels"][driver]["ref"].get<std::string>(), d["wheels"][i]["ref"].get<std::string>()};
                const Json& wi = d["wheels"][i];
                if (wi.contains("angles") && wi["angles"].is_array() && wi["angles"].size() == 2)
                    dm.angles() = std::array<double, 2>{wi["angles"][0].get<double>(), wi["angles"][1].get<double>()};
                S.driveMates.push_back(dm);
                RM r{&S.driveMates.back(), *ws[driver].ref, *ws[i].ref};
                if (!r.a.top.empty()) r.ia = unknownFor(r.a.top);
                if (!r.b.top.empty()) r.ib = unknownFor(r.b.top);
                const double qa = teeth ? ws[driver].teeth : ws[driver].r, qb = teeth ? ws[i].teeth : ws[i].r;
                r.kA = qa;
                r.kB = (ws[i].inner == ws[driver].inner ? -1.0 : 1.0) * qb;
                r.sub = true;
                S.rms.push_back(r);
            }
        const bool fixed = d.contains("length") && d["length"].value("mode", std::string("auto")) == "fixed" && d["length"].contains("value");
        size_t tens = ws.size();
        for (size_t i = 0; i < ws.size(); ++i)
            if (ws[i].role == "tensioner") tens = i;
        if (!fixed || tens == ws.size() || ws[tens].ref->top.empty()) continue;
        auto lv = expr::evaluateField(d["length"]["value"].get<std::string>(), expr::Expected(expr::DIMLESS), vars.env(), units);
        if (!lv) continue;
        double L0 = lv->value;
        if (d.value("kind", std::string()) == "chain") {
            double t = 0;
            if (d.contains("pitch"))
                if (auto q = expr::evaluateField(d["pitch"].get<std::string>(), expr::Expected(expr::LENGTH), vars.env(), units)) t = q->value;
            for (const auto& w : ws)
                if (!(t > 0) && w.teeth > 0) t = 2 * w.r * std::sin(PI / w.teeth);
            if (!(t > 0)) continue;
            L0 = std::round(L0) * t;
        }
        DriveLengthData dl;
        const int u0 = ws[driver].ref->top.empty() ? -1 : unknownFor(ws[driver].ref->top);
        const Vec3 N = S.startDir(*ws[driver].ref, u0).normalized();
        dl.plane.origin = S.startPoint(*ws[driver].ref, u0);
        dl.plane.normal = N;
        dl.plane.x = N.unitOrthogonal();
        dl.plane.y = N.cross(dl.plane.x);
        for (const auto& w : ws) {
            drive::Wheel dw;
            const int ui = w.ref->top.empty() ? -1 : unknownFor(w.ref->top);
            dw.c = dl.plane.toLocal(S.startPoint(*w.ref, ui));
            dw.r = w.r;
            dw.side = w.inner ? drive::Side::Inner : drive::Side::Outer;
            dl.wheels.push_back(dw);
        }
        dl.tensioner = tens;
        dl.length = L0;
        S.driveLengths.push_back(dl);
        doc::Mate dm;
        dm.id() = f.id() + "/length";
        dm.type() = "driveLength";
        dm.refs() = {d["wheels"][tens]["ref"].get<std::string>(), d["wheels"][tens]["ref"].get<std::string>()};
        S.driveMates.push_back(dm);
        RM r{&S.driveMates.back(), *ws[tens].ref, *ws[tens].ref};
        r.ia = r.ib = unknownFor(r.a.top);
        r.driveLength = int(S.driveLengths.size() - 1);
        r.sub = true;
        S.rms.push_back(r);
    }
}

bool addDriveEquations(MateSystem& S, size_t ri, const std::vector<int>& params, int offA, int offB) {
    const RM& r = S.rms[ri];
    if (r.m->type() == "driveCoupling") {
        addRotationCoupling(S, uint64_t(ri + 1), params, r.a, r.ia, offA, r.b, r.ib, offB, r.kA, r.kB, r.m->angles());
        return true;
    }
    if (r.m->type() != "driveLength") return false;
    const DriveLengthData dl = S.driveLengths[size_t(r.driveLength)];
    const MateSystem* sp = &S;
    const Ref A = r.a;
    const int ia = r.ia, oa = std::max(offA, 0);
    const double Ld = S.L;
    auto fn = std::make_shared<MateFn>();
    fn->n = int(params.size());
    fn->f = [sp, A, ia, oa, dl, Ld](const D* x) {
        V P, W;
        sp->worldPrim(A, ia, x, oa, P, W);
        auto len = [&](const Vec3& p) {
            std::vector<drive::Wheel> w = dl.wheels;
            w[dl.tensioner].c = dl.plane.toLocal(p);
            const auto path = drive::drivePath(w);
            return path ? path->length : std::numeric_limits<double>::quiet_NaN();
        };
        const Vec3 p0(P[0].v, P[1].v, P[2].v);
        D out((len(p0) - dl.length) / Ld);
        const double h = DRIVE_LENGTH_STEP * Ld;
        for (int c = 0; c < 3; ++c) {
            Vec3 e = Vec3::Zero();
            e[c] = h;
            const double g = (len(p0 + e) - len(p0 - e)) / (2 * h) / Ld;
            for (int i = 0; i < N; ++i) out.d[size_t(i)] += g * P[size_t(c)].d[size_t(i)];
        }
        return out;
    };
    S.sys.equations.push_back({uint64_t(ri + 1), params, fn, false});
    return true;
}

}
