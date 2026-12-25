// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drive/design.h"

#include "drive/belt.h"
#include "drive/path.h"

#include "base_geom/constants.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace construe::drive {

namespace {

#include "drive/data/design_tables.inc"
#include "drive/data/vbelt_power.inc"

template <size_t N>
double lerp(const Pair (&t)[N], double x) {
    if (x <= t[0].x) return t[0].y;
    for (size_t k = 1; k < N; ++k)
        if (x <= t[k].x) return t[k - 1].y + (t[k].y - t[k - 1].y) * (x - t[k - 1].x) / (t[k].x - t[k - 1].x);
    return t[N - 1].y;
}
double lerpN(const Pair* t, int n, double x) {
    if (x <= t[0].x) return t[0].y;
    for (int k = 1; k < n; ++k)
        if (x <= t[k].x) return t[k - 1].y + (t[k].y - t[k - 1].y) * (x - t[k - 1].x) / (t[k].x - t[k - 1].x);
    return t[n - 1].y;
}

Error inputError(const char* name) { return Error("DRIVE_DESIGN_INPUT").with("name", std::string(name)); }
Error warn(const char* code, double actual, double expected) { return Error(code).with("actual", actual).with("expected", expected); }

const PowerTable* powerTable(const std::string& section) {
    for (const PowerTable& p : POWER)
        if (section == p.section) return &p;
    return nullptr;
}

int sectionIndex(const std::string& s) {
    static const char* names[] = {"Z", "A", "B", "C", "D", "E", "EO"};
    for (int k = 0; k < 7; ++k)
        if (s == names[k]) return k;
    return -1;
}

}

double chainPressure(double t, double n1) {
    const PressureRow* row = &PRESSURE[std::size(PRESSURE) - 1];
    for (const PressureRow& r : PRESSURE)
        if (t <= r.tmax + 1e-9) {
            row = &r;
            break;
        }
    if (n1 <= 50) return 35;
    if (n1 <= PRESSURE_N[0]) return 35 + (row->p[0] - 35) * (n1 - 50) / (PRESSURE_N[0] - 50);
    for (size_t k = 1; k < std::size(PRESSURE_N); ++k)
        if (n1 <= PRESSURE_N[k]) {
            if (row->p[k] < 0) return n1 <= PRESSURE_N[k - 1] + 1e-9 ? row->p[k - 1] : 0;
            return row->p[k - 1] + (row->p[k] - row->p[k - 1]) * (n1 - PRESSURE_N[k - 1]) / (PRESSURE_N[k] - PRESSURE_N[k - 1]);
        }
    return 0;
}

double chainMaxSpeed(double t, int z) {
    auto col = [&](const double* row) {
        if (t <= MAXN_T[0]) return row[0];
        for (size_t k = 1; k < std::size(MAXN_T); ++k)
            if (t <= MAXN_T[k]) return row[k - 1] + (row[k] - row[k - 1]) * (t - MAXN_T[k - 1]) / (MAXN_T[k] - MAXN_T[k - 1]);
        return row[std::size(MAXN_T) - 1];
    };
    if (z <= MAXN_Z[0]) return col(MAXN[0]);
    for (size_t k = 1; k < std::size(MAXN_Z); ++k)
        if (z <= MAXN_Z[k]) {
            const double a = col(MAXN[k - 1]), b = col(MAXN[k]);
            return a + (b - a) * (z - MAXN_Z[k - 1]) / (MAXN_Z[k] - MAXN_Z[k - 1]);
        }
    return col(MAXN[std::size(MAXN_Z) - 1]);
}

double chainAllowedHits(double t) {
    double h = HITS[0].hits;
    for (const HitsRow& r : HITS)
        if (t >= r.t - 1e-9) h = r.hits;
    return h;
}

Result<ChainDesign> chainDesign(const ChainDesignInput& in, const std::vector<ChainCandidate>& candidates) {
    if (!(in.P > 0)) return inputError("P");
    if (!(in.n1 > 0)) return inputError("n1");
    if (!(in.i > 0) && in.z2 <= 0) return inputError("i");
    ChainDesign out;
    const double i = in.z2 > 0 && in.z1 > 0 ? double(in.z2) / in.z1 : in.i > 0 ? in.i : 1;
    out.z1 = in.z1 > 0 ? in.z1 : std::clamp(int(std::lround(29 - 2 * i)), 15, 30);
    out.z2 = in.z2 > 0 ? in.z2 : int(std::lround(out.z1 * i));
    const double P = in.P * 1000;
    for (size_t k = 0; k < candidates.size(); ++k) {
        const ChainCandidate& c = candidates[k];
        const double t = c.chain.t;
        const double nmax = chainMaxSpeed(t, out.z1);
        const double p = chainPressure(t, in.n1);
        if (!(p > 0) || in.n1 > nmax) continue;
        const double a = in.a > 0 ? in.a : 40 * t, at = a / t;
        const double k4 = at < 30 ? 1.1 : at > 60 ? 0.9 : 1.0;
        const double ke = in.k1 * in.k2 * in.k3 * k4;
        const double v = out.z1 * in.n1 * t / 60000;
        const double B = 1.4 * c.chain.b3 * c.chain.rows;
        const double N = v * p * c.d2 * B / ke;
        if (N < P) continue;
        out.candidate = int(k);
        out.t = t, out.k4 = k4, out.ke = ke, out.v = v, out.pAllowed = p, out.N = N, out.nMax = nmax;
        out.Ft = P / v;
        out.p = out.Ft * ke / (c.d2 * B);
        out.safety = c.Q / (in.k1 * out.Ft);
        out.shaftLoad = 1.15 * out.Ft;
        out.links = int(std::ceil(chainLinks(a, t, out.z1, out.z2) - 1e-9));
        if (in.even && out.links % 2) ++out.links;
        out.a = *chainCentreDistance(out.links, t, out.z1, out.z2);
        out.hits = 4.0 * out.z1 * in.n1 / (60 * out.links);
        out.hitsAllowed = chainAllowedHits(t);
        if (out.z1 < 15) out.warnings.push_back(warn("DRIVE_TEETH_FEW", out.z1, 15));
        if (i > 7) out.warnings.push_back(warn("DRIVE_RATIO_HIGH", i, 7));
        if (at < 30 || at > 50) out.warnings.push_back(warn("DRIVE_CENTRE_DISTANCE", at, at < 30 ? 30 : 50));
        if (out.hits > out.hitsAllowed) out.warnings.push_back(warn("DRIVE_HITS", out.hits, out.hitsAllowed));
        return out;
    }
    return Error("DRIVE_DESIGN_NONE").with("actual", in.P);
}

double vBeltPower(const std::string& section, double d1, double i, double n1) {
    const PowerTable* t = powerTable(section);
    if (!t) return 0;
    int r = 0;
    for (int k = 0; k < t->nd; ++k)
        if (d1 >= t->d1[k] - 1e-9) r = k;
    if (d1 < t->d1[0] - 1e-9) return 0;
    static const double I[] = {1.0, 1.05, 1.2, 1.5, 3.0};
    auto at = [&](int ii, double n) {
        const double* v = t->v + (size_t(r) * 5 + size_t(ii)) * size_t(t->nn);
        if (n <= t->n[0]) return v[0] * n / t->n[0];
        for (int k = 1; k < t->nn; ++k)
            if (n <= t->n[k]) {
                if (v[k] < 0) return n <= t->n[k - 1] + 1e-9 ? v[k - 1] : 0.0;
                return v[k - 1] + (v[k] - v[k - 1]) * (n - t->n[k - 1]) / (t->n[k] - t->n[k - 1]);
            }
        return 0.0;
    };
    const double ic = std::clamp(i, 1.0, 3.0);
    for (int k = 1; k < 5; ++k)
        if (ic <= I[k] + 1e-12) {
            const double a = at(k - 1, n1), b = at(k, n1);
            if (a <= 0 || b <= 0) return 0;
            return a + (b - a) * (ic - I[k - 1]) / (I[k] - I[k - 1]);
        }
    return at(4, n1);
}

double vBeltLengthFactor(const std::string& section, double Lp) {
    for (const LengthFactors& f : CL)
        if (section == f.section) return lerpN(f.rows, f.n, Lp);
    return 1;
}

double vBeltWrapFactor(double wrapDeg) { return lerp(CALPHA, wrapDeg); }

double vBeltCountFactor(int belts) { return CK[std::clamp(belts, 1, int(std::size(CK)) - 1)]; }

double vBeltRegimeFactor(int regime, int shifts, int motor) {
    return CP[std::clamp(regime, 0, 3)][std::clamp(motor, 0, 2)][std::clamp(shifts, 1, 3) - 1];
}

Result<VBeltDesign> vBeltDesign(const VBeltDesignInput& in) {
    if (!(in.P > 0)) return inputError("P");
    if (!(in.n1 > 0)) return inputError("n1");
    if (!(in.i >= 1)) return inputError("i");
    std::vector<std::string> sections;
    if (!in.section.empty()) {
        if (!powerTable(in.section)) return Error("DRIVE_SECTION").with("name", in.section);
        sections.push_back(in.section);
    } else {
        sections = {"Z", "A", "B", "C", "D", "E", "EO"};
    }
    for (const std::string& s : sections) {
        const PowerTable* t = powerTable(s);
        const double dmin = vBeltSection(s)->dmin;
        double d1 = in.d1;
        if (d1 > 0 && d1 < dmin - 1e-9) return Error("DRIVE_DIAMETER").with("actual", d1).with("expected", dmin);
        if (d1 <= 0) d1 = std::max(t->d1[0], dmin);
        VBeltDesign out;
        out.section = s;
        out.d1 = d1;
        out.d2 = in.i * d1 * (1 - in.slip);
        out.v = PI * d1 * in.n1 / 60000;
        const double a0 = in.a > 0 ? in.a : d1 + out.d2;
        auto L = nearestBeltLength(s, beltLength(a0, d1, out.d2));
        if (!L) continue;
        out.Lp = *L;
        auto a = beltCentreDistance(out.Lp, d1, out.d2);
        if (!a) continue;
        out.a = *a;
        const double wrapDeg = 180 - 57 * (out.d2 - d1) / out.a;
        out.wrap = (wrapDeg > 110 ? wrapDeg : 2 * std::acos((out.d2 - d1) / (2 * out.a)) * 180 / PI) * PI / 180;
        out.Cp = vBeltRegimeFactor(in.regime, in.shifts, in.motor);
        out.Ca = vBeltWrapFactor(out.wrap * 180 / PI);
        out.CL = vBeltLengthFactor(s, out.Lp);
        out.P0 = vBeltPower(s, d1, in.i, in.n1);
        if (!(out.P0 > 0)) continue;
        int K = 1;
        for (; K <= DRIVE_VBELT_MAX_BELTS; ++K)
            if (in.P * out.Cp / (out.P0 * out.Ca * out.CL * vBeltCountFactor(K)) <= K + 1e-12) break;
        if (K > DRIVE_VBELT_MAX_BELTS) continue;
        out.belts = K;
        out.CK = vBeltCountFactor(K);
        const double m = vBeltSection(s)->mass;
        out.F0 = 500 * (2.5 - out.Ca) * in.P * out.Cp / (out.Ca * out.v * K) + m * out.v * out.v;
        out.shaftLoad = 2 * out.F0 * K * std::sin(out.wrap / 2);
        out.controlForce = (1.3 * out.F0 + C0[sectionIndex(s)].y) / 16;
        out.deflection = 1.55 * out.a / 100;
        if (out.wrap < PI / 2) out.warnings.push_back(warn("DRIVE_WRAP_SMALL", out.wrap * 180 / PI, 90));
        if (out.v > 30) out.warnings.push_back(warn("DRIVE_SPEED", out.v, 30));
        const double s12 = d1 + out.d2;
        if (out.a < 0.7 * s12 || out.a > 2 * s12)
            out.warnings.push_back(warn("DRIVE_CENTRE_DISTANCE", out.a, out.a < 0.7 * s12 ? 0.7 * s12 : 2 * s12));
        return out;
    }
    return Error("DRIVE_DESIGN_NONE").with("actual", in.P);
}

double flatSpecificForce(int plies, double thickness, double D) {
    const FlatColumn* col = nullptr;
    for (const FlatColumn& c : FLAT)
        if (c.plies == plies && (!col || std::abs(c.thickness - thickness) < std::abs(col->thickness - thickness))) col = &c;
    if (!col) return 0;
    int r = -1;
    for (int k = 0; k < int(std::size(FLAT_D)); ++k)
        if (D >= FLAT_D[k] - 1e-9) r = k;
    if (r < 0) return 0;
    for (int k = r; k >= 0; --k)
        if (col->p[k] > 0) {
            bool any = false;
            for (int q = 0; q <= k; ++q) any = any || col->p[q] > 0;
            return any ? col->p[k] : 0;
        }
    return 0;
}

Result<FlatDesign> flatDesign(const FlatDesignInput& in) {
    if (!(in.P > 0)) return inputError("P");
    if (!(in.n1 > 0)) return inputError("n1");
    if (!(in.i > 0)) return inputError("i");
    if (!(in.D1 > 0)) return inputError("D1");
    if (!(in.a > 0)) return inputError("a");
    FlatDesign out;
    out.p = flatSpecificForce(in.plies, in.thickness, in.D1);
    if (!(out.p > 0)) {
        double least = 0;
        for (const FlatColumn& c : FLAT)
            if (c.plies == in.plies && std::abs(c.thickness - in.thickness) < 0.26)
                for (int k = 0; k < int(std::size(FLAT_D)); ++k)
                    if (c.p[k] > 0) {
                        least = FLAT_D[k];
                        break;
                    }
        return Error("DRIVE_DIAMETER").with("actual", in.D1).with("expected", least);
    }
    out.D2 = in.i * in.D1;
    out.v = PI * in.D1 * in.n1 / 60000;
    out.wrap = in.kind == 2 ? 180 + (out.D2 + in.D1) / in.a * 60 : 180 - std::abs(out.D2 - in.D1) / in.a * 60;
    const int g = in.gamma < 60 ? 0 : in.gamma < 80 ? 1 : 2;
    out.c0 = C0_FLAT[std::clamp(in.kind, 0, 2)][g];
    out.c1 = out.wrap >= 150 ? lerp(C1_FLAT, out.wrap) : 0.91 - 0.003 * (150 - out.wrap);
    out.c2 = in.kind == 0 ? 1.0 : in.synthetic ? lerp(C2_SYN, out.v) : lerp(C2_FLAT, out.v);
    out.c3 = C3_FLAT[std::clamp(in.start, 0, 3)] - 0.1 * (std::clamp(in.shifts, 1, 3) - 1);
    out.Ft = in.P * 1000 / out.v;
    const double b = out.Ft / (out.p * out.c0 * out.c1 * out.c2 * out.c3);
    out.width = FLAT_WIDTHS[std::size(FLAT_WIDTHS) - 1];
    for (double w : FLAT_WIDTHS)
        if (w >= b - 1e-9) {
            out.width = w;
            break;
        }
    out.rim = flatRim(out.width, in.D1).width;
    out.F0 = 1.8 * out.width * in.thickness;
    out.shaftLoad = 2 * out.F0 * std::sin(out.wrap * PI / 360);
    if (out.wrap < 150) out.warnings.push_back(warn("DRIVE_WRAP_SMALL", out.wrap, 150));
    return out;
}

Result<RopeHoist> ropeHoist(const RopeHoistInput& in, const std::vector<RopeCandidate>& candidates) {
    if (!(in.Q > 0)) return inputError("Q");
    if (in.k < 1) return inputError("k");
    if (!(in.eta > 0) || in.eta > 1) return inputError("eta");
    if (in.guides < 0) return inputError("guides");
    if (!(in.safety > 0)) return inputError("safety");
    if (in.e < 0) return inputError("e");
    RopeHoist r;
    r.blockEfficiency = in.eta >= 1 ? 1.0 : (1 - std::pow(in.eta, in.k)) / (in.k * (1 - in.eta));
    r.branchForce = in.Q / (in.k * r.blockEfficiency * std::pow(in.eta, in.guides));
    r.requiredForce = in.safety * r.branchForce;
    for (size_t i = 0; i < candidates.size(); ++i)
        if (candidates[i].F >= r.requiredForce) {
            r.chosen = int(i);
            break;
        }
    if (!candidates.empty() && r.chosen < 0) return Error("DRIVE_DESIGN_NONE").with("actual", r.requiredForce);
    if (r.chosen >= 0 && in.e > 0) r.blockDiameter = in.e * candidates[size_t(r.chosen)].d;
    return r;
}

Result<CraneRatios> craneRatios(int group) {
    static constexpr CraneRatios TABLE[] = {{11.2, 12.5, 11.2, 12.5}, {12.5, 14.0, 12.5, 14.0}, {14.0, 16.0, 14.0, 16.0}, {16.0, 18.0, 16.0, 18.0},
                                            {18.0, 20.0, 18.0, 20.0}, {20.0, 22.4, 20.0, 22.4}, {22.4, 25.0, 22.4, 25.0}, {25.0, 28.0, 25.0, 28.0}};
    if (group < 1 || group > 8) return inputError("group");
    return TABLE[group - 1];
}

Result<double> ropeTypeFactor(int strands, bool coated) {
    if (strands < 3) return inputError("strands");
    if (strands == 3) return 1.25;
    if (strands <= 5) return 1.15;
    if (coated && strands >= 8 && strands <= 10) return 0.95;
    return 1.0;
}

RopeGroove ropeGroove(double d) { return {0.525 * d, 0.55 * d, 1.5 * d, PI / 4, PI / 3}; }

Result<TractionDesign> tractionChain(const TractionInput& in, const std::vector<ChainCandidate>& candidates) {
    if (!(in.F > 0)) return inputError("F");
    if (!(in.safety > 0)) return inputError("safety");
    TractionDesign r;
    r.requiredLoad = in.safety * in.F;
    for (size_t i = 0; i < candidates.size(); ++i)
        if (candidates[i].Q >= r.requiredLoad) {
            r.chosen = int(i);
            break;
        }
    if (!candidates.empty() && r.chosen < 0) return Error("DRIVE_DESIGN_NONE").with("actual", r.requiredLoad);
    return r;
}

}
