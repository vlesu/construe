// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "elastic/elastic.h"
#include "base_geom/constants.h"

#include <algorithm>
#include <cmath>

namespace construe::elastic {

namespace {

Error badParam(const char* name, double value) {
    return Error("ELASTIC_BAD_PARAM").with("name", std::string(name)).with("value", value);
}

double totalCoils(const Params& p) {
    if (p.n1 > 0) return p.n1;
    return p.kind == Kind::Compression ? p.n + 1.5 : p.n;
}

double curvature(Kind kind, double i) {
    if (kind == Kind::Torsion) return (4 * i - 1) / (4 * i - 4);
    return (4 * i - 1) / (4 * i - 4) + 0.615 / i;
}

std::optional<double> allowedOf(const Params& p, const Material& m) {
    const double rm = m.Rm > 0 ? m.Rm : wireRm(p.wire, p.d).value_or(0);
    return allowedTau(p.springClass, p.grade, p.wire, rm);
}

std::optional<double> allowedBending(const Params& p, const Material& m) {
    if (p.allowStress > 0) return p.allowStress;
    if (auto t = allowedOf(p, m)) return 1.25 * *t;
    return std::nullopt;
}

struct Disc {
    double K = 0;
    double A = 0;
    DiscCoefficients c;
    double De = 0;
};

Disc discOf(const Params& p, const Material& m) {
    Disc d;
    const double b = p.flat > 0 ? p.flat : p.edgeRadius;
    d.De = p.De - 2 * b;
    d.A = (p.De - 2 * b) / (p.Di + 2 * b);
    d.c = discCoefficients(d.A);
    d.K = 4 * m.E / ((1 - m.nu * m.nu) * d.c.Y * d.De * d.De);
    return d;
}

double discForce(const Params& p, const Disc& d, double s) {
    return d.K * s * ((p.h0 - s) * (p.h0 - s / 2) * p.t + p.t * p.t * p.t);
}
double discStiffness(const Params& p, const Disc& d, double s) {
    const double t = p.t, h = p.h0;
    return d.K * (t * ((h - s) * (h - s / 2) - s * (h - s / 2) - 0.5 * s * (h - s)) + t * t * t);
}
double discStress(const Params& p, const Disc& d, double s) {
    return std::abs(d.K * s * (-(p.h0 - s / 2) * d.c.C1 - d.c.C2 * p.t));
}

std::pair<double, double> tableAt(const std::vector<TablePoint>& t, double s) {
    size_t i = 1;
    while (i + 1 < t.size() && s > t[i].deformation) ++i;
    const auto& a = t[i - 1];
    const auto& b = t[i];
    const double k = (b.force - a.force) / (b.deformation - a.deformation);
    return {a.force + k * (s - a.deformation), k};
}

Status validate(const Params& p, const Material& m) {
    switch (p.kind) {
        case Kind::Compression:
        case Kind::Extension:
        case Kind::Torsion: {
            if (!(p.d > 0)) return badParam("d", p.d);
            if (!(p.D > 0)) return badParam("D", p.D);
            if (p.d >= p.D) return badParam("d", p.d);
            if (p.d1 > 0 && (p.d1 >= p.D || p.d1 <= p.d)) return badParam("d1", p.d1);
            if (!(p.n > 0)) return badParam("n", p.n);
            const bool modulus = p.kind == Kind::Torsion ? m.E > 0 : (m.E > 0 || m.G > 0);
            if (!modulus) return Error("ELASTIC_NO_MODULUS").with("material", m.name);
            return okStatus();
        }
        case Kind::Disc: {
            if (!(p.De > 0)) return badParam("De", p.De);
            if (!(p.Di > 0) || p.Di >= p.De) return badParam("Di", p.Di);
            if (!(p.t > 0)) return badParam("t", p.t);
            if (!(p.h0 > 0)) return badParam("h0", p.h0);
            if (p.series < 1) return badParam("series", p.series);
            if (p.parallel < 1) return badParam("parallel", p.parallel);
            if (!(m.E > 0)) return Error("ELASTIC_NO_MODULUS").with("material", m.name);
            return okStatus();
        }
        case Kind::Cantilever:
        case Kind::TwoSupport:
        case Kind::Spiral: {
            if (!(p.width > 0)) return badParam("width", p.width);
            if (!(p.thickness > 0)) return badParam("thickness", p.thickness);
            if (!(p.length > 0)) return badParam("length", p.length);
            if (!(m.E > 0)) return Error("ELASTIC_NO_MODULUS").with("material", m.name);
            return okStatus();
        }
        case Kind::Table: {
            if (int(p.table.size()) < ELASTIC_TABLE_MIN_POINTS)
                return Error("ELASTIC_TABLE").with("points", double(p.table.size()));
            for (size_t i = 1; i < p.table.size(); ++i) {
                if (!(p.table[i].deformation > p.table[i - 1].deformation))
                    return Error("ELASTIC_TABLE").with("index", double(i));
            }
            return okStatus();
        }
        case Kind::Fea:
            if (!(p.stiffness > 0)) return badParam("stiffness", p.stiffness);
            return okStatus();
    }
    return okStatus();
}

}

const char* kindName(Kind k) {
    switch (k) {
        case Kind::Compression: return "compression";
        case Kind::Extension: return "extension";
        case Kind::Torsion: return "torsion";
        case Kind::Disc: return "disc";
        case Kind::Cantilever: return "cantilever";
        case Kind::TwoSupport: return "twoSupport";
        case Kind::Spiral: return "spiral";
        case Kind::Table: return "table";
        case Kind::Fea: return "fea";
    }
    return "compression";
}

std::optional<Kind> kindOf(const std::string& name) {
    for (Kind k : {Kind::Compression, Kind::Extension, Kind::Torsion, Kind::Disc, Kind::Cantilever, Kind::TwoSupport,
                   Kind::Spiral, Kind::Table, Kind::Fea}) {
        if (name == kindName(k)) return k;
    }
    return std::nullopt;
}

bool angular(Kind k) { return k == Kind::Torsion || k == Kind::Spiral; }

double shearModulus(const Material& m) {
    if (m.G > 0) return m.G;
    if (m.E > 0) return m.E / (2 * (1 + m.nu));
    return 0;
}

double pitchAt(const Params& p, double length) {
    const double n1 = totalCoils(p);
    return n1 > 0 ? (length - p.d) / n1 : 0;
}

double freeLength(const Params& p, const Material& m) {
    if (p.L0 > 0) return p.L0;
    auto s = calculate(p, m);
    return s ? s->free : 0;
}

Result<Spring> calculate(const Params& p, const Material& m) {
    if (auto v = validate(p, m); !v) return v.error();
    Spring s;
    s.kind = p.kind;
    s.G = shearModulus(m);
    switch (p.kind) {
        case Kind::Compression:
        case Kind::Extension: {
            const double n1 = totalCoils(p);
            const bool rope = p.d1 > 0;
            s.c1 = p.c1 > 0 ? p.c1 : s.G * std::pow(p.d, 4) / (8 * std::pow(p.D, 3));
            s.c = s.c1 / p.n;
            s.index = p.D / (rope ? p.d1 : p.d);
            s.k = curvature(p.kind, s.index);
            const auto allowed = allowedOf(p, m);
            s.allowed = allowed.value_or(0);
            const double Fallowed = !allowed ? 0
                                    : rope   ? *allowed * p.d * p.d / (1.82 * s.index)
                                             : *allowed * PI * std::pow(p.d, 3) / (8 * s.k * p.D);
            const double coil = rope ? p.d1 * ropeFlattening(s.index) : p.d;
            if (p.kind == Kind::Compression) {
                const double L3 = rope ? (n1 + 1) * coil : (n1 + 1 - p.n3) * p.d;
                if (p.L0 > 0) {
                    s.free = p.L0;
                    s.limitDeformation = std::max(0.0, p.L0 - L3);
                } else {
                    if (!allowed) return Error("ELASTIC_NO_ALLOWED").with("class", double(p.springClass)).with("grade", double(p.grade));
                    s.limitDeformation = Fallowed / s.c;
                    s.free = L3 + s.limitDeformation;
                }
                if (p.limit > 0) s.limitDeformation = std::min(s.limitDeformation, p.limit);
                s.limitValue = s.free - s.limitDeformation;
                s.F3 = s.c * s.limitDeformation;
                s.pitch = s.limitDeformation / p.n + coil;
                s.checks.push_back({"stability", s.free / p.D <= slendernessLimit(p.ends) + 1e-12, s.free / p.D,
                                    slendernessLimit(p.ends)});
            } else {
                s.free = p.L0 > 0 ? p.L0 : (n1 + 1) * p.d + 2 * p.hook;
                if (p.limit > 0) {
                    s.limitDeformation = p.limit;
                } else {
                    if (!allowed) return Error("ELASTIC_NO_ALLOWED").with("class", double(p.springClass)).with("grade", double(p.grade));
                    s.limitDeformation = std::max(0.0, (Fallowed - p.F0) / s.c);
                }
                s.limitValue = s.free + s.limitDeformation;
                s.F3 = p.F0 + s.c * s.limitDeformation;
                s.pitch = p.d;
            }
            s.tau3 = rope ? 1.82 * s.F3 * s.index / (p.d * p.d) : s.k * 8 * s.F3 * p.D / (PI * std::pow(p.d, 3));
            if (allowed) s.checks.push_back({"tau", s.tau3 <= (1 + ELASTIC_TAU_TOL) * *allowed, s.tau3, *allowed});
            s.developed = 3.2 * p.D * n1;
            s.mass = 19.25e-6 * p.D * p.d * p.d * n1 * (m.density / ELASTIC_RHO_STEEL);
            return s;
        }
        case Kind::Torsion: {
            s.c = m.E * std::pow(p.d, 4) / (64 * p.D * p.n);
            s.index = p.D / p.d;
            s.k = curvature(p.kind, s.index);
            const auto allowed = allowedBending(p, m);
            s.allowed = allowed.value_or(0);
            if (p.limit > 0) {
                s.limitDeformation = p.limit;
            } else {
                if (!allowed) return Error("ELASTIC_NO_ALLOWED").with("class", double(p.springClass)).with("grade", double(p.grade));
                const double M3 = *allowed * PI * std::pow(p.d, 3) / (32 * s.k);
                s.limitDeformation = M3 / s.c;
            }
            s.limitValue = s.limitDeformation;
            s.F3 = s.c * s.limitDeformation;
            s.tau3 = 32 * s.F3 * s.k / (PI * std::pow(p.d, 3));
            if (allowed) s.checks.push_back({"stress", s.tau3 <= (1 + ELASTIC_TAU_TOL) * *allowed, s.tau3, *allowed});
            const double nmin = std::pow(s.limitDeformation * 180 / PI / 123.1, 4);
            s.checks.push_back({"coils", p.n >= nmin, p.n, nmin});
            s.free = (p.n + 1) * p.d + p.n * p.gap;
            s.pitch = p.d + p.gap;
            s.developed = 3.2 * p.D * p.n + p.leg1 + p.leg2;
            s.mass = m.density * PI * p.d * p.d / 4 * s.developed;
            return s;
        }
        case Kind::Disc: {
            const Disc d = discOf(p, m);
            s.index = d.A;
            s.c = discStiffness(p, d, 0) * p.parallel / p.series;
            s.free = p.series * (p.h0 + p.parallel * p.t);
            s.limitDeformation = p.limit > 0 ? p.limit : p.series * p.h0;
            s.limitValue = s.free - s.limitDeformation;
            const double one = s.limitDeformation / p.series;
            s.F3 = p.parallel * discForce(p, d, one);
            s.tau3 = discStress(p, d, one);
            s.allowed = p.allowStress > 0 ? p.allowStress : 2940;
            s.checks.push_back({"stress", s.tau3 <= (1 + ELASTIC_TAU_TOL) * s.allowed, s.tau3, s.allowed});
            s.mass = m.density * PI / 4 * (p.De * p.De - p.Di * p.Di) * p.t * p.series * p.parallel;
            return s;
        }
        case Kind::Cantilever:
        case Kind::TwoSupport:
        case Kind::Spiral: {
            const double I = p.width * std::pow(p.thickness, 3) / 12;
            const double W = p.width * p.thickness * p.thickness / 6;
            double perForce = 0;
            if (p.kind == Kind::Cantilever) {
                s.c = 3 * m.E * I / std::pow(p.length, 3);
                perForce = p.length / W;
            } else if (p.kind == Kind::TwoSupport) {
                s.c = 48 * m.E * I / std::pow(p.length, 3);
                perForce = p.length / (4 * W);
            } else {
                s.c = p.efficiency * m.E * I / p.length;
                perForce = 1 / W;
            }
            const auto allowed = allowedBending(p, m);
            s.allowed = allowed.value_or(0);
            if (p.limit > 0) {
                s.limitDeformation = p.limit;
            } else if (allowed) {
                s.limitDeformation = *allowed / perForce / s.c;
            }
            s.limitValue = s.limitDeformation;
            s.F3 = s.c * s.limitDeformation;
            s.tau3 = s.F3 * perForce;
            if (allowed) s.checks.push_back({"stress", s.tau3 <= (1 + ELASTIC_TAU_TOL) * *allowed, s.tau3, *allowed});
            s.developed = p.length;
            s.mass = m.density * p.width * p.thickness * p.length;
            return s;
        }
        case Kind::Table: {
            const auto& t = p.table;
            s.c = (t[1].force - t[0].force) / (t[1].deformation - t[0].deformation);
            s.free = p.L0;
            s.limitDeformation = p.limit > 0 ? p.limit : t.back().deformation;
            s.limitValue = valueOf(p, s, s.limitDeformation);
            s.F3 = tableAt(t, s.limitDeformation).first;
            return s;
        }
        case Kind::Fea: {
            s.c = p.stiffness;
            s.free = p.L0;
            s.limitDeformation = p.limit;
            s.limitValue = valueOf(p, s, s.limitDeformation);
            s.F3 = s.c * p.limit;
            s.tau3 = p.stressPerForce * s.F3;
            return s;
        }
    }
    return s;
}

double deformationOf(const Params& p, const Spring& s, double value) {
    switch (p.kind) {
        case Kind::Compression:
        case Kind::Disc:
            return s.free - value;
        case Kind::Extension:
            return value - s.free;
        case Kind::Table:
        case Kind::Fea:
            if (s.free > 0) return p.stretch ? value - s.free : s.free - value;
            return value;
        default:
            return value;
    }
}

double valueOf(const Params& p, const Spring& s, double deformation) {
    switch (p.kind) {
        case Kind::Compression:
        case Kind::Disc:
            return s.free - deformation;
        case Kind::Extension:
            return s.free + deformation;
        case Kind::Table:
        case Kind::Fea:
            if (s.free > 0) return p.stretch ? s.free + deformation : s.free - deformation;
            return deformation;
        default:
            return deformation;
    }
}

Result<State> stateAt(const Params& p, const Material& m, double s) {
    auto sp = calculate(p, m);
    if (!sp) return sp.error();
    State st;
    st.deformation = s;
    st.value = valueOf(p, *sp, s);
    const bool limited = sp->limitDeformation > 0;
    st.beyond = limited && s > sp->limitDeformation + ELASTIC_STATE_TOL;
    switch (p.kind) {
        case Kind::Compression:
        case Kind::Extension: {
            if (s <= ELASTIC_STATE_TOL) {
                st.free = true;
                return st;
            }
            st.force = (p.kind == Kind::Extension ? p.F0 : 0) + sp->c * s;
            st.stiffness = sp->c;
            st.stress = p.d1 > 0 ? 1.82 * st.force * sp->index / (p.d * p.d) : sp->k * 8 * st.force * p.D / (PI * std::pow(p.d, 3));
            return st;
        }
        case Kind::Torsion:
        case Kind::Spiral:
        case Kind::Cantilever:
        case Kind::TwoSupport: {
            st.free = std::abs(s) <= ELASTIC_STATE_TOL;
            st.force = sp->c * s;
            st.stiffness = sp->c;
            st.stress = sp->F3 != 0 ? std::abs(st.force) / sp->F3 * sp->tau3 : 0;
            st.beyond = limited && std::abs(s) > sp->limitDeformation + ELASTIC_STATE_TOL;
            return st;
        }
        case Kind::Disc: {
            if (s <= ELASTIC_STATE_TOL) {
                st.free = true;
                return st;
            }
            const Disc d = discOf(p, m);
            const double one = std::min(s / p.series, p.h0);
            st.force = p.parallel * discForce(p, d, one);
            st.stiffness = s / p.series < p.h0 ? discStiffness(p, d, one) * p.parallel / p.series : 0;
            st.stress = discStress(p, d, one);
            return st;
        }
        case Kind::Table: {
            const auto [force, k] = tableAt(p.table, s);
            st.force = force;
            st.stiffness = k;
            st.free = std::abs(st.force) <= ELASTIC_STATE_TOL;
            return st;
        }
        case Kind::Fea: {
            st.force = p.stiffness * s;
            st.stiffness = p.stiffness;
            st.stress = p.stressPerForce * std::abs(st.force);
            st.free = std::abs(s) <= ELASTIC_STATE_TOL;
            return st;
        }
    }
    return st;
}

Result<Working> working(const Params& p, const Material& m, Spring& spring, double value1, double value2) {
    Working w;
    auto a = stateAt(p, m, deformationOf(p, spring, value1));
    if (!a) return a.error();
    auto b = stateAt(p, m, deformationOf(p, spring, value2));
    if (!b) return b.error();
    auto c = stateAt(p, m, spring.limitDeformation);
    if (!c) return c.error();
    w.p1 = *a;
    w.p2 = *b;
    w.p3 = *c;
    if (p.kind == Kind::Compression) {
        spring.checks.push_back({"stroke", w.p2.value > spring.limitValue, w.p2.value, spring.limitValue});
    } else {
        spring.checks.push_back({"stroke", std::abs(w.p2.deformation) <= spring.limitDeformation + ELASTIC_STATE_TOL,
                                 std::abs(w.p2.deformation), spring.limitDeformation});
    }
    if (p.kind == Kind::Compression || p.kind == Kind::Extension) {
        if (spring.allowed > 0 && w.p2.stress > 0)
            spring.checks.push_back({"safety", spring.allowed / w.p2.stress >= 1, spring.allowed / w.p2.stress, 1});
        if (spring.F3 > 0) {
            const double delta = 1 - w.p2.force / spring.F3;
            double lo = 0.05, hi = 0.25;
            if (p.kind == Kind::Extension) hi = 0.10;
            if (p.springClass == 3) lo = 0.10, hi = 0.40;
            spring.checks.push_back({"delta", delta >= lo - 1e-9 && delta <= hi + 1e-9, delta, lo});
        }
        if (p.kind == Kind::Compression && p.vmax > 0 && spring.F3 > 0 && p.springClass < 3) {
            const double rho = m.density * 1e9;
            const double vk = spring.tau3 * (1 - w.p2.force / spring.F3) / std::sqrt(2 * spring.G * rho * 1e-6);
            spring.checks.push_back({"speed", p.vmax / vk <= 1, p.vmax / vk, 1});
        }
    }
    return w;
}

}
