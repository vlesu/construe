// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "elastic/elastic.h"

#include <cmath>
#include <limits>

namespace construe::elastic {

namespace {

struct RmRow {
    double d, rm;
};

const RmRow GOST9389_1[] = {
    {0.14, 2740}, {0.15, 2740}, {0.16, 2740}, {0.18, 2740}, {0.20, 2700}, {0.22, 2700}, {0.25, 2700}, {0.28, 2700},
    {0.30, 2700}, {0.32, 2650}, {0.36, 2650}, {0.40, 2600}, {0.45, 2600}, {0.50, 2600}, {0.56, 2600}, {0.60, 2600},
    {0.63, 2550}, {0.70, 2550}, {0.80, 2550}, {0.90, 2500}, {1.00, 2450}, {1.10, 2400}, {1.20, 2350}, {1.30, 2300},
    {1.40, 2260}, {1.50, 2210}, {1.60, 2160}, {1.70, 2060}, {1.80, 2060}, {1.90, 2010}, {2.00, 2010}, {2.10, 1960},
    {2.20, 1910}, {2.30, 1910}, {2.50, 1810}, {2.80, 1770}, {3.00, 1720}, {3.20, 1720}, {3.50, 1670}, {3.60, 1670},
    {4.00, 1620}, {4.20, 1570}, {4.50, 1520}, {5.00, 1470}, {5.60, 1420}, {6.00, 1420}};
const RmRow GOST9389_2[] = {
    {0.14, 2300}, {0.15, 2300}, {0.16, 2300}, {0.18, 2300}, {0.20, 2260}, {0.22, 2260}, {0.25, 2260}, {0.28, 2260},
    {0.30, 2260}, {0.32, 2210}, {0.36, 2210}, {0.40, 2160}, {0.45, 2160}, {0.50, 2160}, {0.56, 2160}, {0.60, 2160},
    {0.63, 2160}, {0.70, 2160}, {0.80, 2110}, {0.90, 2110}, {1.00, 2060}, {1.10, 2010}, {1.20, 1960}, {1.30, 1960},
    {1.40, 1910}, {1.50, 1860}, {1.60, 1860}, {1.70, 1770}, {1.80, 1770}, {1.90, 1770}, {2.00, 1770}, {2.10, 1720},
    {2.20, 1670}, {2.30, 1670}, {2.50, 1620}, {2.80, 1620}, {3.00, 1620}, {3.20, 1520}, {3.50, 1520}, {3.60, 1520},
    {4.00, 1470}, {4.20, 1420}, {4.50, 1370}, {5.00, 1370}, {5.60, 1320}, {6.00, 1320}, {6.30, 1230}, {6.50, 1230},
    {6.70, 1230}, {7.00, 1230}, {7.50, 1230}, {8.00, 1230}};
const RmRow GOST1071[] = {
    {1.20, 1860}, {1.40, 1860}, {1.60, 1810}, {1.80, 1770}, {2.00, 1770}, {2.30, 1770}, {2.50, 1720}, {2.75, 1720},
    {3.00, 1720}, {3.20, 1670}, {3.40, 1670}, {3.50, 1620}, {3.60, 1620}, {3.75, 1570}, {4.00, 1570}, {4.10, 1520},
    {4.20, 1520}, {4.50, 1520}, {4.80, 1470}, {5.00, 1470}, {5.50, 1420}};

template <size_t N>
std::optional<double> rmOf(const RmRow (&t)[N], double d) {
    for (const RmRow& r : t) {
        if (d <= r.d + 1e-9) return r.rm;
    }
    return std::nullopt;
}

}

std::optional<double> wireRm(Wire w, double d) {
    if (!(d > 0)) return std::nullopt;
    switch (w) {
        case Wire::Gost9389Class1: {
            if (d < GOST9389_1[0].d - 1e-9) return std::nullopt;
            return rmOf(GOST9389_1, d);
        }
        case Wire::Gost9389Class2: {
            if (d < GOST9389_2[0].d - 1e-9) return std::nullopt;
            return rmOf(GOST9389_2, d);
        }
        case Wire::Gost1071: {
            if (d < GOST1071[0].d - 1e-9) return std::nullopt;
            return rmOf(GOST1071, d);
        }
        case Wire::Gost14963:
            return std::nullopt;
    }
    return std::nullopt;
}

std::optional<double> allowedTau(int springClass, int grade, Wire w, double Rm) {
    const bool rel = w != Wire::Gost14963;
    auto share = [&](double k) -> std::optional<double> {
        if (!(Rm > 0)) return std::nullopt;
        return k * Rm;
    };
    if (springClass == 1) {
        if (grade == 1) return share(0.3);
        if (grade == 2) return share(w == Wire::Gost1071 ? 0.32 : 0.3);
        if (grade == 3) return 560.0;
        if (grade == 4) return 480.0;
    }
    if (springClass == 2) {
        if (grade == 1) return share(0.5);
        if (grade == 2) return share(w == Wire::Gost1071 ? 0.52 : 0.5);
        if (grade == 3) return 960.0;
        if (grade == 4) return 800.0;
    }
    if (springClass == 3) {
        if (grade == 1) return rel ? share(0.6) : std::nullopt;
        if (grade == 2) return 1350.0;
        if (grade == 3) return 1050.0;
    }
    return std::nullopt;
}

int classOfCycles(double cycles) {
    if (cycles >= 1e7) return 1;
    if (cycles >= 1e5) return 2;
    return 3;
}

const std::vector<double>& wireDiameters() {
    static const std::vector<double> v = [] {
        std::vector<double> out;
        for (const RmRow& r : GOST9389_2) out.push_back(r.d);
        return out;
    }();
    return v;
}

const std::vector<double>& stripThicknesses() {
    static const std::vector<double> v = {
        0.10, 0.11, 0.12, 0.13, 0.14, 0.15, 0.16, 0.18, 0.20, 0.22, 0.24, 0.25, 0.26, 0.28, 0.30, 0.32, 0.34, 0.35,
        0.36, 0.40, 0.42, 0.45, 0.50, 0.55, 0.60, 0.63, 0.65, 0.70, 0.75, 0.80, 0.85, 0.90, 0.95, 1.00, 1.05, 1.10,
        1.15, 1.20, 1.25, 1.30, 1.35, 1.40, 1.45, 1.50, 1.55, 1.60, 1.65, 1.70, 1.75, 1.80, 1.85, 1.90, 1.95, 2.00,
        2.10, 2.20, 2.30, 2.40, 2.50, 2.60, 2.80, 2.90, 3.00, 3.10, 3.20, 3.40, 3.50, 3.60, 3.80, 4.00};
    return v;
}

const std::vector<double>& stripWidths() {
    static const std::vector<double> v = {
        4,   5,   6,   7,   8,   9,   10,  12,  14,  15,  16,  17,  18,  20,  21,  22,  23,  24,  25,  26,
        28,  30,  32,  34,  35,  36,  38,  40,  42,  45,  48,  50,  52,  55,  60,  63,  65,  70,  75,  80,
        85,  90,  100, 110, 118, 120, 130, 140, 150, 160, 170, 180, 190, 200, 210, 220, 240, 250, 290, 300,
        310, 320, 330, 340, 350, 360, 370, 380, 390, 400, 410, 420, 440, 450, 465};
    return v;
}

std::pair<double, double> stripWidthRange(double t) {
    if (t <= 0.40 + 1e-9) return {4, 250};
    if (t <= 0.45 + 1e-9) return {6, 250};
    if (t <= 0.50 + 1e-9) return {6, 300};
    if (t <= 0.65 + 1e-9) return {8, 300};
    if (t <= 0.85 + 1e-9) return {8, 465};
    if (t <= 1.00 + 1e-9) return {9, 465};
    if (t <= 2.00 + 1e-9) return {10, 465};
    if (t <= 3.00 + 1e-9) return {15, 465};
    return {20, 465};
}

double ropeFlattening(double i) {
    static const double I[] = {4.0, 4.5, 5.0, 5.5, 6.0, 7.0};
    static const double V[] = {1.029, 1.021, 1.015, 1.010, 1.005, 1.000};
    if (i <= I[0]) return V[0];
    for (int k = 1; k < 6; ++k) {
        if (i <= I[k]) return V[k - 1] + (V[k] - V[k - 1]) * (i - I[k - 1]) / (I[k] - I[k - 1]);
    }
    return 1.0;
}

DiscCoefficients discCoefficients(double A) {
    DiscCoefficients c;
    if (!(A > 1)) return c;
    const double pi = 3.14159265358979323846;
    const double l = std::log(A);
    c.Y = 1 / pi * 6 / l * std::pow((A - 1) / A, 2);
    c.C1 = 1 / pi * 6 / l * ((A - 1) / l - 1);
    c.C2 = 3 * (A - 1) / (pi * l);
    return c;
}

double slendernessLimit(Ends e) {
    switch (e) {
        case Ends::Fixed:
            return 5.24;
        case Ends::OneFixed:
            return 3.7;
        case Ends::Pivoted:
            return 2.62;
        case Ends::Guided:
            return std::numeric_limits<double>::infinity();
    }
    return 2.62;
}

}
