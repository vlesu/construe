// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/sheet_stock.h"

#include "base_util/number_format.h"
#include "regen/hole_tables.h"

#include <cmath>
#include <optional>

namespace construe::regen {

namespace {

const unsigned char kSheetStockData[] = {
#include "regen/sheet_stock_data.inc"
};

constexpr double SHEET_STOCK_TOL = 1e-6;

std::string thicknessText(double t) {
    std::string s = canonicalNumber(std::round(t * 1e6) / 1e6);
    for (char& c : s)
        if (c == '.') c = ',';
    return s;
}

std::string stringOr(const Json& j, const char* key, const char* fallback) {
    return j.contains(key) && j[key].is_string() ? j[key].get<std::string>() : std::string(fallback);
}

}

const Json& sheetStockTable() {
    static const Json t = Json::parse(std::string(reinterpret_cast<const char*>(kSheetStockData), sizeof(kSheetStockData)));
    return t;
}

const Json* sheetStockProduct(const std::string& id) {
    for (const auto& p : sheetStockTable()["products"])
        if (p["id"] == id) return &p;
    return nullptr;
}

bool sheetStockThickness(const Json& stock, double thickness) {
    if (!stock.is_object() || !stock.contains("product") || !stock["product"].is_string()) return false;
    const Json* p = sheetStockProduct(stock["product"].get<std::string>());
    if (!p) return false;
    for (const auto& t : (*p)["thicknesses"])
        if (std::abs(t.get<double>() - thickness) <= SHEET_STOCK_TOL) return true;
    return false;
}

std::string sheetStockDesignation(const Json& stock, double thickness, const Json& material) {
    if (!sheetStockThickness(stock, thickness)) return {};
    const Json& p = *sheetStockProduct(stock["product"].get<std::string>());
    std::string s = p["name"].get<std::string>() + " " + stringOr(stock, "accuracy", "Б") + "-" + stringOr(stock, "flatness", "ПН") + "-" +
                    thicknessText(thickness) + " " + p["standard"].get<std::string>();
    if (material.is_object() && material.contains("name") && material["name"].is_string()) {
        std::string m = material["name"].get<std::string>();
        if (material.contains("id") && material["id"].is_string())
            for (const auto& e : materialLibrary()["materials"])
                if (e["id"] == material["id"] && e.contains("standard") && e["standard"].is_string() && !e["standard"].get<std::string>().empty())
                    m += " " + e["standard"].get<std::string>();
        s += " / " + m;
    }
    return s;
}

SheetBendDefaults sheetBendDefaults(const std::string& materialId, double thickness) {
    const Json& t = sheetStockTable();
    double factor = 1;
    for (const auto& f : t["minRadius"]["factors"])
        if (!materialId.empty() && f["material"] == materialId) factor = f["factor"].get<double>();
    SheetBendDefaults out;
    out.radius = std::round(factor * thickness * 1e6) / 1e6;
    const Json& k = t["kFactor"];
    size_t col = 0;
    for (size_t i = 1; i < k["thicknesses"].size(); ++i)
        if (std::abs(k["thicknesses"][i].get<double>() - thickness) < std::abs(k["thicknesses"][col].get<double>() - thickness) - 1e-12) col = i;
    std::optional<double> best, bestR;
    for (const auto& row : k["rows"]) {
        const Json& v = row["values"][col];
        if (v.is_null()) continue;
        const double r = row["radius"].get<double>();
        if (!bestR || std::abs(r - out.radius) < std::abs(*bestR - out.radius) - 1e-12) best = v.get<double>(), bestR = r;
    }
    out.kFactor = best.value_or(0.5);
    return out;
}

}
