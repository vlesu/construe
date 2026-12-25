// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/hole_tables.h"
#include "regen/constants.h"

#include <cstdio>

#include "base_util/charconv.h"
#include "base_util/number_format.h"

#include <algorithm>
#include <cmath>
#include <mutex>
#include <stdexcept>
#include <string>
#include <vector>

namespace construe::regen {

namespace {

const unsigned char kHoleTablesData[] = {
#include "regen/hole_tables_data.inc"
};
const unsigned char kThreadTablesData[] = {
#include "regen/thread_tables_data.inc"
};
const unsigned char kMaterialsData[] = {
#include "regen/materials_data.inc"
};

}

const Json& holeTables() {
    static const Json t = Json::parse(std::string(reinterpret_cast<const char*>(kHoleTablesData), sizeof(kHoleTablesData)));
    return t;
}

Json readMaterialLibrary(const Json& file) {
    if (!file.is_object() || file.value("format", std::string()) != "construe-materials")
        throw std::runtime_error("material library: not a construe-materials file");
    const int version = file.value("version", 0);
    if (version < 1 || version > 3) throw std::runtime_error("material library: unsupported version " + std::to_string(version));
    Json out = file;
    out["version"] = 3;
    return out;
}

const Json& materialLibrary() {
    static const Json t =
        readMaterialLibrary(Json::parse(std::string(reinterpret_cast<const char*>(kMaterialsData), sizeof(kMaterialsData))));
    return t;
}

std::optional<std::string> materialStrengthAnalog(const Json& material) {
    if (!material.is_object() || !material.contains("id") || !material["id"].is_string()) return std::nullopt;
    const Json& all = materialLibrary()["materials"];
    const auto find = [&all](const std::string& id) -> const Json* {
        for (const auto& m : all)
            if (m.value("id", std::string()) == id) return &m;
        return nullptr;
    };
    const Json* rec = find(material["id"].get<std::string>());
    if (!rec || !rec->contains("approximate")) return std::nullopt;
    const Json* analog = find((*rec)["approximate"].value("analog", std::string()));
    if (!analog) return std::nullopt;
    return analog->value("name", std::string());
}

namespace {
std::optional<Json>& threadTablesOverride() {
    static std::optional<Json> t;
    return t;
}
struct InchRow {
    double d, P;
    std::string designation;
};
std::optional<std::vector<InchRow>>& inchRowsCache() {
    static std::optional<std::vector<InchRow>> c;
    return c;
}
std::mutex& inchRowsMutex() {
    static std::mutex m;
    return m;
}
const std::vector<InchRow>& inchRows() {
    auto& c = inchRowsCache();
    const std::lock_guard<std::mutex> lock(inchRowsMutex());
    if (!c) {
        c.emplace();
        for (const auto& row : threadTables()["threads"]) {
            const std::string sys = threadRowSystem(row);
            if ((sys == "unified" || sys == "whitworth") && !threadRowTaper(row))
                c->push_back({row["d"].get<double>(), row["pitch"].get<double>(), row["designation"].get<std::string>()});
        }
    }
    return *c;
}
}

const Json& threadTables() {
    static const Json t = Json::parse(std::string(reinterpret_cast<const char*>(kThreadTablesData), sizeof(kThreadTablesData)));
    if (const auto& o = threadTablesOverride()) return *o;
    return t;
}

void setThreadTablesForTest(std::optional<Json> table) {
    const std::lock_guard<std::mutex> lock(inchRowsMutex());
    threadTablesOverride() = std::move(table);
    inchRowsCache().reset();
}

std::string threadRowSystem(const Json& row) {
    return row.contains("system") && row["system"].is_string() ? row["system"].get<std::string>() : std::string("metric");
}

namespace {
const std::pair<const char*, const char*> UNR_SERIES[] = {{"UNC", "UNRC"}, {"UNF", "UNRF"}, {"UNEF", "UNREF"}, {"UN", "UNR"}};
std::optional<std::string> swapSeries(const std::string& designation, bool fromUn) {
    const auto sp = designation.rfind(' ');
    if (sp == std::string::npos) return std::nullopt;
    const std::string series = designation.substr(sp + 1);
    for (const auto& [un, unr] : UNR_SERIES)
        if (series == (fromUn ? un : unr)) return designation.substr(0, sp + 1) + (fromUn ? unr : un);
    return std::nullopt;
}
}

std::optional<std::string> threadUnrDesignation(const std::string& designation) {
    const auto row = threadSpec(designation);
    if (!row || threadRowSystem(*row) != "unified") return std::nullopt;
    return swapSeries(designation, true);
}

bool threadExternalOnly(const std::string& designation) {
    const auto un = swapSeries(designation, false);
    if (!un) return false;
    for (const auto& row : threadTables()["threads"])
        if (row["designation"] == *un && threadRowSystem(row) == "unified") return true;
    return false;
}

std::optional<Json> threadSpec(const std::string& designation) {
    for (const auto& row : threadTables()["threads"])
        if (row["designation"] == designation) return std::optional<Json>(row);
    if (const auto un = swapSeries(designation, false))
        for (const auto& row : threadTables()["threads"])
            if (row["designation"] == *un && threadRowSystem(row) == "unified") {
                Json r = row;
                r["designation"] = designation;
                return std::optional<Json>(std::move(r));
            }
    return std::nullopt;
}

namespace {
std::string designationNumber(double v) { return canonicalNumber(std::round(v * 1e6) / 1e6); }
}

std::optional<double> threadCoarsePitch(double d) {
    const auto row = threadSpec("M" + designationNumber(d));
    if (!row) return std::nullopt;
    return (*row)["pitch"].get<double>();
}

std::string threadLabel(const std::string& designation, bool left) {
    if (!left) return designation;
    if (designation.find("UN") != std::string::npos) return designation + "-LH";
    const auto dash = designation.find('-');
    if (dash == std::string::npos) return designation + "LH";
    return designation.substr(0, dash) + "LH" + designation.substr(dash);
}

std::string threadDesignation(double d, double P, bool inchDocument) {
    const std::string base = "M" + designationNumber(d);
    const auto coarse = threadCoarsePitch(d);
    if (coarse && std::abs(*coarse - P) <= 1e-9) return base;
    for (const auto& r : inchRows())
        if (std::abs(r.d - d) <= 1e-6 && std::abs(r.P - P) <= 1e-9) return r.designation;
    if (inchDocument) {
        std::string size;
        for (const auto& row : threadTables()["threads"])
            if (threadRowSystem(row) == "unified" && std::abs(row["d"].get<double>() - d) <= 1e-6) {
                const std::string des = row["designation"];
                size = des.substr(0, des.rfind('-', des.rfind(' ')));
                break;
            }
        if (size.empty()) {
            char buf[32];
            std::snprintf(buf, sizeof buf, "%.4f", d / 25.4);
            size = buf;
        }
        return size + "-" + designationNumber(25.4 / P) + " UNS";
    }
    return base + "x" + designationNumber(P);
}

std::optional<Json> threadSystemRow(const std::string& system, double d) {
    std::optional<Json> best;
    double bestDist = 0;
    for (const auto& row : threadTables()["threads"]) {
        if (threadRowSystem(row) != system || threadRowTaper(row)) continue;
        const double dist = std::abs(row["d"].get<double>() - d);
        if (dist <= THREAD_SYSTEM_D_TOL && (!best || dist < bestDist)) best = row, bestDist = dist;
    }
    return best;
}

ThreadDiameterRanges threadDiameterRanges(double d, double P, std::optional<double> D1, bool taper) {
    double tapMin = d - 1.2 * P;
    if (D1) tapMin = std::min(tapMin, *D1 - (taper ? 0.4 : 0.12) * P);
    return {tapMin, d - 0.8 * P, d - 0.25 * P, d + 0.01};
}

ThreadDiameterFit threadDiameterFit(double d, double P, double D, bool internal, std::optional<double> D1, bool taper) {
    const ThreadDiameterRanges r = threadDiameterRanges(d, P, D1, taper);
    if (internal && D >= r.tapMin - 1e-9 && D <= r.tapMax + 1e-9) return ThreadDiameterFit::TapDrill;
    if (D >= r.nomMin - 1e-9 && D <= r.nomMax) return ThreadDiameterFit::Nominal;
    return ThreadDiameterFit::None;
}

ThreadDiameterFit threadTaperFit(double d, double P, double Dmin, double Dmax, bool internal, std::optional<double> D1) {
    const ThreadDiameterRanges r = threadDiameterRanges(d, P, D1, true);
    auto meets = [&](double lo, double hi) { return Dmax >= lo - 1e-9 && Dmin <= hi + 1e-9; };
    if (internal && meets(r.tapMin, r.tapMax)) return ThreadDiameterFit::TapDrill;
    if (meets(r.nomMin, r.nomMax)) return ThreadDiameterFit::Nominal;
    return ThreadDiameterFit::None;
}

double threadRowTaperValue(const Json& row) {
    return row.contains("taper") && row["taper"].is_number() ? row["taper"].get<double>() : 0.0;
}

std::optional<double> threadRowD1(const Json& row) {
    if (row.contains("D1") && row["D1"].is_number()) return row["D1"].get<double>();
    return std::nullopt;
}

std::optional<double> threadRowGaugeLength(const Json& row) {
    if (row.contains("l2") && row["l2"].is_number()) return row["l2"].get<double>();
    return std::nullopt;
}

bool threadRowFitsSide(const Json& row, bool internal) {
    if (!row.contains("side") || !row["side"].is_string()) return true;
    const auto& side = row["side"].get_ref<const std::string&>();
    if (side == "external") return !internal;
    if (side == "internal") return internal;
    return true;
}

std::optional<double> threadRowGaugeTol(const Json& row) {
    if (row.contains("gaugeTol") && row["gaugeTol"].is_number()) return row["gaugeTol"].get<double>();
    return std::nullopt;
}

std::optional<double> threadRowWorkLength(const Json& row) {
    if (row.contains("l1") && row["l1"].is_number()) return row["l1"].get<double>();
    return std::nullopt;
}

bool threadRowTaper(const Json& row) { return row.contains("taper"); }

int threadRowRank(const Json& row) {
    const std::string system = threadRowSystem(row);
    if (system != "metric" && system != "pipe") return 4;
    return row.contains("row") ? row["row"].get<int>() : 1;
}

double threadTapDrillOf(const std::string& designation, double d, double P) {
    if (designation == threadDesignation(d, P))
        for (const auto& row : holeTables()["sizes"]) {
            const std::string size = row["size"];
            if (size.size() < 2 || size[0] != 'M' || std::abs(parseDoublePrefix(std::string_view(size).substr(1)).value_or(-1) - d) > 1e-9) continue;
            for (const auto& p : row["pitches"])
                if (std::abs(p["pitch"].get<double>() - P) <= 1e-9) return p["drill"].get<double>();
        }
    const auto& t = holeTables();
    if (t.contains("tapDrills"))
        for (const auto& row : t["tapDrills"])
            if (row["thread"] == designation) return row["drill"].get<double>();
    return std::round((d - P) * 10) / 10;
}

double threadTapDrill(double d, double P) { return threadTapDrillOf(threadDesignation(d, P), d, P); }

std::optional<Json> holeSize(const std::string& size) {
    for (const auto& row : holeTables()["sizes"])
        if (row["size"] == size) return std::optional<Json>(row);
    return std::nullopt;
}

}
