// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "elastic/elastic.h"
#include "base_geom/constants.h"

#include <algorithm>
#include <cmath>

namespace construe::elastic {

namespace {

double strokeOf(const Requirement& r) {
    if (r.stroke > 0) return r.stroke;
    return std::abs(r.L1 - r.L2);
}

bool allOk(const Spring& s) {
    return std::all_of(s.checks.begin(), s.checks.end(), [](const Check& c) { return c.ok; });
}

void sortByMass(std::vector<Variant>& v) {
    std::stable_sort(v.begin(), v.end(), [](const Variant& a, const Variant& b) { return a.spring.mass < b.spring.mass; });
}

Selection helicalRows(const Requirement& r, const std::vector<Row>& rows) {
    Selection out;
    const double h = strokeOf(r);
    if (!(r.F2 > r.F1) || !(h > 0)) {
        out.reason = "force";
        return out;
    }
    const int cls = r.kind == Kind::Extension ? std::min(2, classOfCycles(r.cycles)) : classOfCycles(r.cycles);
    double dLo = 0.05, dHi = 0.25;
    if (r.kind == Kind::Extension) dHi = 0.10;
    if (cls == 3) dLo = 0.10, dHi = 0.40;
    const double Flo = r.F2 / (1 - dLo), Fhi = r.F2 / (1 - dHi);
    bool anyClass = false, anyForce = false, anyOuter = false, anyInner = false, anyFree = false, anyChecks = false;
    std::string reason = rows.empty() ? "rows" : "";
    for (const Row& row : rows) {
        if (row.springClass != cls) {
            if (!anyClass) reason = "class";
            continue;
        }
        anyClass = true;
        if (row.F3 < Flo - 1e-9 || row.F3 > Fhi + 1e-9) {
            if (!anyForce) reason = "force";
            continue;
        }
        anyForce = true;
        if (r.maxOuter > 0 && row.D1 > r.maxOuter + 1e-9) {
            if (!anyOuter) reason = "outer";
            continue;
        }
        anyOuter = true;
        if (r.minInner > 0 && row.D1 - 2 * row.d < r.minInner - 1e-9) {
            if (!anyInner) reason = "inner";
            continue;
        }
        anyInner = true;
        Params p;
        p.kind = r.kind;
        p.d = row.d;
        p.D = row.D1 - row.d;
        p.springClass = row.springClass;
        p.grade = row.grade;
        p.wire = row.wire;
        p.vmax = r.vmax;
        p.ends = r.maxOuter > 0 || r.minInner > 0 ? Ends::Guided : r.ends;
        const double c = (r.F2 - r.F1) / h;
        p.n = std::max(ELASTIC_COIL_STEP, std::round(row.c1 / c / ELASTIC_COIL_STEP) * ELASTIC_COIL_STEP);
        const double cc = row.c1 / p.n;
        Material m = r.material;
        if (!(m.E > 0) && !(m.G > 0)) m.G = ELASTIC_G_SPRING_STEEL;
        if (r.kind == Kind::Compression) {
            p.n1 = p.n + 1.5;
            const double L3 = (p.n1 + 1 - p.n3) * p.d;
            p.L0 = L3 + row.F3 / cc;
        } else {
            p.n1 = p.n;
            p.limit = row.F3 / cc;
        }
        auto s = calculate(p, m);
        if (!s) continue;
        if (r.maxFree > 0 && s->free > r.maxFree + 1e-9) {
            if (!anyFree) reason = "free";
            continue;
        }
        anyFree = true;
        Variant v;
        v.package = row.package;
        v.row = row.row;
        v.params = p;
        v.spring = *s;
        const double s1 = r.F1 / s->c, s2 = r.F2 / s->c;
        const double L1 = valueOf(p, *s, s1), L2 = valueOf(p, *s, s2);
        auto w = working(p, m, v.spring, L1, L2);
        if (w) v.points = *w;
        v.ok = allOk(v.spring);
        if (!v.ok) {
            if (!anyChecks) reason = "stress";
            continue;
        }
        anyChecks = true;
        out.variants.push_back(std::move(v));
    }
    sortByMass(out.variants);
    if (out.variants.empty()) out.reason = reason.empty() ? "rows" : reason;
    return out;
}

Selection discRows(const Requirement& r, const std::vector<Row>& rows) {
    Selection out;
    const double h = strokeOf(r);
    if (!(r.F2 > r.F1) || !(h > 0)) {
        out.reason = "force";
        return out;
    }
    const double share = classOfCycles(r.cycles) == 1 ? 0.6 : 0.8;
    std::string reason = rows.empty() ? "rows" : "";
    bool anyOuter = false, anyInner = false, anyForce = false, anyFree = false;
    Material m = r.material;
    if (!(m.E > 0)) m.E = 2.06e5;
    for (const Row& row : rows) {
        if (r.maxOuter > 0 && row.D1 > r.maxOuter + 1e-9) {
            if (!anyOuter) reason = "outer";
            continue;
        }
        anyOuter = true;
        if (r.minInner > 0 && row.D2 < r.minInner - 1e-9) {
            if (!anyInner) reason = "inner";
            continue;
        }
        anyInner = true;
        for (int par = 1; par <= 4; ++par) {
            Params p;
            p.kind = Kind::Disc;
            p.De = row.D1;
            p.Di = row.D2;
            p.t = row.t;
            p.h0 = row.s3;
            p.parallel = par;
            p.series = 1;
            auto one = calculate(p, m);
            if (!one) break;
            auto deflection = [&](double f) {
                double lo = 0, hi = share * row.s3;
                auto F = [&](double s) { return stateAt(p, m, s)->force; };
                if (F(hi) < f) return -1.0;
                for (int it = 0; it < 60; ++it) {
                    const double mid = (lo + hi) / 2;
                    (F(mid) < f ? lo : hi) = mid;
                }
                return (lo + hi) / 2;
            };
            const double s1 = deflection(r.F1), s2 = deflection(r.F2);
            if (s2 < 0) continue;
            if (!anyForce) anyForce = true;
            const double per = s2 - std::max(0.0, s1);
            if (!(per > 0)) continue;
            p.series = std::max(1, int(std::ceil(h / per - 1e-9)));
            auto s = calculate(p, m);
            if (!s) continue;
            if (r.maxFree > 0 && s->free > r.maxFree + 1e-9) {
                if (!anyFree) reason = "free";
                continue;
            }
            anyFree = true;
            Variant v;
            v.package = row.package;
            v.row = row.row;
            v.params = p;
            v.spring = *s;
            auto w = working(p, m, v.spring, s->free - p.series * std::max(0.0, s1), s->free - p.series * s2);
            if (w) v.points = *w;
            v.ok = allOk(v.spring);
            out.variants.push_back(std::move(v));
            break;
        }
        if (!anyForce && reason.empty()) reason = "force";
    }
    if (out.variants.empty() && !anyForce && anyInner) reason = "force";
    sortByMass(out.variants);
    if (out.variants.empty()) out.reason = reason.empty() ? "rows" : reason;
    return out;
}

Selection torsionSeries(const Requirement& r) {
    Selection out;
    const double angle = strokeOf(r);
    if (!(r.F2 > r.F1) || !(angle > 0)) {
        out.reason = "force";
        return out;
    }
    Material m = r.material;
    if (!(m.E > 0)) m.E = 2.0e5;
    const int cls = std::min(2, classOfCycles(r.cycles));
    std::string reason;
    bool anyStress = false, anyOuter = false, anyInner = false;
    for (double d : wireDiameters()) {
        std::optional<Variant> best;
        for (double i = 4; i <= 16 + 1e-9; i += 0.5) {
            Params p;
            p.kind = Kind::Torsion;
            p.d = d;
            p.D = i * d;
            p.springClass = cls;
            p.grade = 1;
            p.wire = cls == 1 ? Wire::Gost9389Class1 : Wire::Gost9389Class2;
            const double k = (4 * i - 1) / (4 * i - 4);
            const auto tau = allowedTau(p.springClass, p.grade, p.wire, wireRm(p.wire, d).value_or(0));
            if (!tau) break;
            const double sigma2 = 32 * r.F2 * k / (PI * d * d * d);
            if (sigma2 > 1.25 * *tau) {
                if (!anyStress) reason = "stress";
                continue;
            }
            anyStress = true;
            if (r.maxOuter > 0 && p.D + d > r.maxOuter + 1e-9) {
                if (!anyOuter) reason = "outer";
                continue;
            }
            anyOuter = true;
            if (r.minInner > 0 && p.D - d < r.minInner - 1e-9) {
                if (!anyInner) reason = "inner";
                continue;
            }
            anyInner = true;
            p.n = std::max(ELASTIC_COIL_STEP,
                           std::round(m.E * std::pow(d, 4) * angle / (64 * p.D * (r.F2 - r.F1)) / ELASTIC_COIL_STEP) *
                               ELASTIC_COIL_STEP);
            auto s = calculate(p, m);
            if (!s) continue;
            Variant v;
            v.params = p;
            v.spring = *s;
            const double phi1 = r.F1 / s->c, phi2 = r.F2 / s->c;
            auto w = working(p, m, v.spring, phi1, phi2);
            if (w) v.points = *w;
            v.ok = allOk(v.spring);
            if (!v.ok) continue;
            if (!best || v.spring.mass < best->spring.mass) best = v;
        }
        if (best) out.variants.push_back(std::move(*best));
    }
    sortByMass(out.variants);
    if (out.variants.empty()) out.reason = reason.empty() ? "stress" : reason;
    return out;
}

Selection stripSeries(const Requirement& r) {
    Selection out;
    const double h = strokeOf(r);
    if (!(r.F2 > r.F1) || !(h > 0) || !(r.length > 0)) {
        out.reason = "force";
        return out;
    }
    Material m = r.material;
    if (!(m.E > 0)) m.E = 2.1e5;
    const double c = (r.F2 - r.F1) / h;
    std::string reason;
    bool anyWidth = false;
    for (double th : stripThicknesses()) {
        Params p;
        p.kind = r.kind;
        p.thickness = th;
        p.length = r.length;
        p.springClass = std::min(2, classOfCycles(r.cycles));
        p.width = 1;
        auto unit = calculate(p, m);
        if (!unit) continue;
        const double need = c / unit->c;
        const auto [wlo, whi] = stripWidthRange(th);
        const auto& ws = stripWidths();
        auto it = std::find_if(ws.begin(), ws.end(), [&](double w) { return w >= need - 1e-9 && w >= wlo; });
        if (it == ws.end() || *it > whi) {
            if (!anyWidth) reason = "free";
            continue;
        }
        anyWidth = true;
        p.width = *it;
        auto s = calculate(p, m);
        if (!s) continue;
        Variant v;
        v.params = p;
        v.spring = *s;
        auto w = working(p, m, v.spring, r.F1 / s->c, r.F2 / s->c);
        if (w) v.points = *w;
        if (s->allowed > 0 && w)
            v.spring.checks.push_back({"stress", w->p2.stress <= s->allowed, w->p2.stress, s->allowed});
        v.ok = allOk(v.spring);
        if (!v.ok) {
            if (reason.empty()) reason = "stress";
            continue;
        }
        out.variants.push_back(std::move(v));
    }
    sortByMass(out.variants);
    if (out.variants.empty()) out.reason = reason.empty() ? "stress" : reason;
    return out;
}

}

Selection select(const Requirement& r, const std::vector<Row>& rows) {
    switch (r.kind) {
        case Kind::Compression:
        case Kind::Extension:
            return helicalRows(r, rows);
        case Kind::Disc:
            return discRows(r, rows);
        case Kind::Torsion:
            return torsionSeries(r);
        case Kind::Cantilever:
        case Kind::TwoSupport:
        case Kind::Spiral:
            return stripSeries(r);
        default:
            return {{}, "rows"};
    }
}

}
