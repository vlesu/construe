// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drive/belt.h"
#include "drive/path.h"

#include "base_geom/constants.h"

#include <algorithm>
#include <cmath>

namespace construe::drive {

namespace {

#include "drive/data/belt_tables.inc"

const GrooveRow* grooveRow(const std::string& section) {
    for (const GrooveRow& g : GROOVES)
        if (section == g.section) return &g;
    return nullptr;
}

std::string canonical(const std::string& n) {
    static const std::pair<const char*, const char*> OLD[] = {{"О", "Z"}, {"Б", "B"}, {"В", "C"}, {"Г", "D"}, {"Д", "E"}, {"Е", "EO"}};
    for (const auto& [o, c] : OLD)
        if (n == o) return c;
    return n;
}

}

const std::vector<VBeltSection>& vBeltSections() {
    static const std::vector<VBeltSection> all = [] {
        std::vector<VBeltSection> v;
        for (const SectionRow& r : SECTIONS) v.push_back({r.name, r.Wp, r.W, r.T, r.area, r.mass, r.Lmin, r.Lmax, r.dL, r.dmin});
        return v;
    }();
    return all;
}

const VBeltSection* vBeltSection(const std::string& name) {
    const std::string n = canonical(name);
    for (const VBeltSection& s : vBeltSections())
        if (s.name == n) return &s;
    return nullptr;
}

std::vector<double> vBeltLengths(const std::string& section) {
    std::vector<double> out;
    const VBeltSection* s = vBeltSection(section);
    if (!s) return out;
    for (double L : LENGTHS)
        if (L >= s->Lmin - 1e-9 && L <= s->Lmax + 1e-9) out.push_back(L);
    return out;
}

Result<double> nearestBeltLength(const std::string& section, double length) {
    const auto L = vBeltLengths(section);
    if (L.empty()) return Error("DRIVE_SECTION").with("name", section);
    double best = L.front();
    for (double x : L)
        if (std::abs(x - length) <= std::abs(best - length)) best = x;
    return best;
}

Result<Groove> vGroove(const std::string& section0, double dp) {
    const std::string section = canonical(section0);
    const GrooveRow* g = grooveRow(section);
    if (!g) return Error("DRIVE_SECTION").with("name", section0);
    if (dp < g->dmin - 1e-9) return Error("DRIVE_DIAMETER").with("actual", dp).with("expected", g->dmin);
    Groove out;
    out.section = section;
    out.Wp = g->Wp, out.b = g->b, out.h = g->h, out.e = g->e, out.f = g->f, out.r = g->r, out.dp = dp;
    double deg = g->angle[g->n - 1];
    for (int k = 0; k < g->n; ++k)
        if (dp <= g->upTo[k] + 1e-9) {
            deg = g->angle[k];
            break;
        }
    out.angle = deg * PI / 180;
    if (g->e == 0) {
        out.f = g->Wp / 2 + g->b * std::tan(out.angle / 2) + DRIVE_VARIATOR_GAP / 2;
        out.e = 2 * out.f;
    }
    return out;
}

Result<VariatorDiameters> variatorDiameters(const std::string& section) {
    for (const VariatorRow& v : VARIATORS)
        if (section == v.section) return VariatorDiameters{v.wide, v.medium, v.high};
    return Error("DRIVE_SECTION").with("name", section);
}

double pulleyOuterDiameter(const Groove& g) { return g.dp + 2 * g.b; }
double pulleyWidth(const Groove& g, int grooves) { return (grooves - 1) * g.e + 2 * g.f; }

std::vector<Loop> grooveCutProfiles(const Groove& g, int grooves, double margin) { return variatorCutProfiles(g, grooves, margin, 0); }

std::vector<Loop> variatorCutProfiles(const Groove& g, int grooves, double margin, double shift) {
    std::vector<Loop> out;
    const double t = std::tan(g.angle / 2), rp = g.dp / 2, top = rp + g.b + margin, bottom = rp - g.h;
    auto half = [&](double rho) { return g.Wp / 2 + (rho - rp) * t; };
    const bool sharp = half(bottom) <= DRIVE_LENGTH_TOL && t > 0;
    const double apex = sharp ? rp - g.Wp / (2 * t) : bottom;
    const bool open = shift > DRIVE_LENGTH_TOL;
    for (int k = 0; k < grooves; ++k) {
        const double u = g.f + k * (g.e + shift);
        std::vector<Point2> p;
        if (sharp && !open) p = {{u, apex}, {u + half(top), top}, {u - half(top), top}};
        else if (sharp) p = {{u, apex}, {u + shift, apex}, {u + shift + half(top), top}, {u - half(top), top}};
        else p = {{u - half(bottom), bottom}, {u + shift + half(bottom), bottom}, {u + shift + half(top), top}, {u - half(top), top}};
        Loop l;
        for (size_t i = 0; i < p.size(); ++i) {
            Seg s;
            s.a = p[i], s.b = p[(i + 1) % p.size()];
            l.push_back(s);
        }
        out.push_back(l);
    }
    return out;
}

double variatorDiameter(const Groove& g, double shift) { return g.dp - shift / std::tan(g.angle / 2); }

double variatorShift(const Groove& g, double dp) { return (g.dp - dp) * std::tan(g.angle / 2); }

FlatRim flatRim(double beltWidth, double d) {
    FlatRim out;
    const double need = 1.1 * beltWidth + 10;
    out.width = RIM_WIDTHS[std::size(RIM_WIDTHS) - 1];
    for (double w : RIM_WIDTHS)
        if (w >= need - 1e-9) {
            out.width = w;
            break;
        }
    if (d <= 355) {
        out.crown = CROWN_SMALL[std::size(CROWN_SMALL) - 1].h;
        for (const auto& c : CROWN_SMALL)
            if (d <= c.dmax + 1e-9) {
                out.crown = c.h;
                break;
            }
        return out;
    }
    const CrownRow* row = &CROWN_LARGE[std::size(CROWN_LARGE) - 1];
    for (const auto& c : CROWN_LARGE)
        if (d <= c.dmax + 1e-9) {
            row = &c;
            break;
        }
    int col = int(std::size(CROWN_B_UPTO)) - 1;
    for (int k = 0; k < int(std::size(CROWN_B_UPTO)); ++k)
        if (out.width <= CROWN_B_UPTO[k] + 1e-9) {
            col = k;
            break;
        }
    out.crown = row->h[col];
    return out;
}

}
