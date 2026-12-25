// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/spline_tables.h"

#include "base_util/number_format.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace construe::regen {

namespace {

const unsigned char kSplineTablesData[] = {
#include "regen/spline_tables_data.inc"
};

bool near(double a, double b) { return std::abs(a - b) <= 1e-9; }

std::optional<std::string> moduleKey(double m) {
    for (const auto& v : splineTables()["modules"])
        if (near(v.get<double>(), m)) return canonicalNumber(v.get<double>());
    return std::nullopt;
}

bool listed(const Json& list, const std::string& field) {
    return std::any_of(list.begin(), list.end(), [&](const Json& v) { return v.get<std::string>() == field; });
}
bool inSeries(const Json& bySeries, const std::string& field) {
    for (const auto& [_, list] : bySeries.items())
        if (listed(list, field)) return true;
    return false;
}

}

const Json& splineTables() {
    static const Json t =
        Json::parse(std::string(reinterpret_cast<const char*>(kSplineTablesData), sizeof(kSplineTablesData)));
    return t;
}

std::vector<int> splineTeeth(double D, double m) {
    std::vector<int> out;
    const auto key = moduleKey(m);
    if (!key) return out;
    for (const auto& row : splineTables()["sizes"]) {
        if (!near(row["D"].get<double>(), D) || !row["teeth"].contains(*key)) continue;
        out.push_back(row["teeth"][*key].get<int>());
    }
    return out;
}

bool splineSizeInTable(double D, double m, int z) {
    const auto t = splineTeeth(D, m);
    return std::find(t.begin(), t.end(), z) != t.end();
}

std::optional<std::string> splineFitError(SplineCentring c, const SplineFit& f) {
    const Json& t = splineTables();
    std::vector<std::string> hub, shaft;
    if (c == SplineCentring::Flank) {
        for (const auto& fit : t["flankFits"]) {
            const std::string h = fit[0].get<std::string>(), s = fit[1].get<std::string>();
            if (std::find(hub.begin(), hub.end(), h) == hub.end()) hub.push_back(h);
            if (std::find(shaft.begin(), shaft.end(), s) == shaft.end()) shaft.push_back(s);
        }
    } else {
        for (const auto& v : t["diameterCentring"]["flankHub"]) hub.push_back(v.get<std::string>());
        for (const auto& v : t["diameterCentring"]["flankShaft"]) shaft.push_back(v.get<std::string>());
    }
    if (std::find(hub.begin(), hub.end(), f.hubFlank) == hub.end()) return std::string("hubFlank");
    if (std::find(shaft.begin(), shaft.end(), f.shaftFlank) == shaft.end()) return std::string("shaftFlank");
    if (c == SplineCentring::Flank) {
        if (!f.hubDiameter.empty()) return std::string("hubDiameter");
        if (!f.shaftDiameter.empty()) return std::string("shaftDiameter");
        return std::nullopt;
    }
    const Json& d = t[c == SplineCentring::Diameter ? "diameterCentring" : "innerCentring"];
    if (!inSeries(d["hub"], f.hubDiameter)) return std::string("hubDiameter");
    if (!inSeries(d["shaft"], f.shaftDiameter)) return std::string("shaftDiameter");
    return std::nullopt;
}

std::optional<SplineDeviation> splineDeviation(const std::string& field, double m, double d) {
    const Json& t = splineTables();
    const bool hub = t["hub"].contains(field), shaft = t["shaft"].contains(field);
    if (!hub && !shaft) return std::nullopt;
    const char* group = m >= 0.5 - 1e-9 && m <= 1.5 + 1e-9 ? "0.5-1.5" : m >= 2 - 1e-9 && m <= 4 + 1e-9 ? "2-4" : m >= 5 - 1e-9 && m <= 10 + 1e-9 ? "5-10" : nullptr;
    if (!group || !(d > 0)) return std::nullopt;
    static const double bounds[] = {12, 25, 50, 100, 200, 400};
    size_t range = 0;
    while (range < 6 && d > bounds[range] + 1e-9) ++range;
    const Json& rows = (hub ? t["hub"] : t["shaft"])[field][group];
    const char* names[3] = {hub ? "ES" : "es", hub ? "EIe" : "ese", hub ? "EI" : "ei"};
    double v[3];
    for (int i = 0; i < 3; ++i) {
        const Json& cell = rows[names[i]][range];
        if (cell.is_null()) return std::nullopt;
        v[i] = cell.get<double>();
    }
    return SplineDeviation{v[0], v[1], v[2]};
}

std::string splineDesignation(double D, double m, SplineCentring c, const SplineFit& f, SplinePart part) {
    const std::string x = "×", d = canonicalNumber(D), mm = canonicalNumber(m);
    auto pair = [&](const std::string& h, const std::string& s) {
        return part == SplinePart::Joint ? h + "/" + s : part == SplinePart::Hub ? h : s;
    };
    const std::string flank = pair(f.hubFlank, f.shaftFlank);
    std::string out;
    switch (c) {
        case SplineCentring::Flank: out = d + x + mm + x + flank; break;
        case SplineCentring::Diameter: out = d + x + pair(f.hubDiameter, f.shaftDiameter) + x + mm + x + flank; break;
        case SplineCentring::Inner: out = "i" + d + x + mm + x + pair(f.hubDiameter, f.shaftDiameter) + x + flank; break;
    }
    return out + " ГОСТ 6033-80";
}

}
