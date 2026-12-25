// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_json/json.h"
#include "regen/regen_export.h"

#include <optional>
#include <string>
#include <vector>

namespace construe::regen {

CONSTRUE_REGEN_API const Json& holeTables();

CONSTRUE_REGEN_API std::optional<Json> holeSize(const std::string& size);

CONSTRUE_REGEN_API const Json& threadTables();

CONSTRUE_REGEN_API std::optional<Json> threadSpec(const std::string& designation);

CONSTRUE_REGEN_API void setThreadTablesForTest(std::optional<Json> table);

CONSTRUE_REGEN_API const Json& materialLibrary();

CONSTRUE_REGEN_API Json readMaterialLibrary(const Json& file);

CONSTRUE_REGEN_API std::optional<std::string> materialStrengthAnalog(const Json& material);

CONSTRUE_REGEN_API std::optional<double> threadCoarsePitch(double d);

CONSTRUE_REGEN_API std::string threadDesignation(double d, double P, bool inchDocument = false);

CONSTRUE_REGEN_API std::optional<std::string> threadUnrDesignation(const std::string& designation);

CONSTRUE_REGEN_API std::string threadLabel(const std::string& designation, bool left);

CONSTRUE_REGEN_API std::string threadRowSystem(const Json& row);

enum class ThreadDiameterFit { None, TapDrill, Nominal };

CONSTRUE_REGEN_API ThreadDiameterFit threadDiameterFit(double d, double P, double D, bool internal, std::optional<double> D1 = std::nullopt,
                                    bool taper = false);

struct ThreadDiameterRanges {
    double tapMin = 0, tapMax = 0, nomMin = 0, nomMax = 0;
};

CONSTRUE_REGEN_API ThreadDiameterRanges threadDiameterRanges(double d, double P, std::optional<double> D1 = std::nullopt, bool taper = false);

CONSTRUE_REGEN_API ThreadDiameterFit threadTaperFit(double d, double P, double Dmin, double Dmax, bool internal, std::optional<double> D1 = std::nullopt);

CONSTRUE_REGEN_API double threadRowTaperValue(const Json& row);

CONSTRUE_REGEN_API std::optional<double> threadRowD1(const Json& row);

CONSTRUE_REGEN_API std::optional<double> threadRowGaugeLength(const Json& row);

CONSTRUE_REGEN_API bool threadRowFitsSide(const Json& row, bool internal);

CONSTRUE_REGEN_API bool threadRowTaper(const Json& row);

CONSTRUE_REGEN_API int threadRowRank(const Json& row);

CONSTRUE_REGEN_API double threadTapDrillOf(const std::string& designation, double d, double P);

CONSTRUE_REGEN_API bool threadToleranceValid(const std::string& t, bool internal);

CONSTRUE_REGEN_API const std::vector<std::string>& threadRecommendedTolerances(bool internal);

CONSTRUE_REGEN_API std::optional<std::vector<std::string>> threadUnifiedClasses(const std::string& designation, bool internal);

CONSTRUE_REGEN_API const Json& splineTables();

CONSTRUE_REGEN_API std::vector<int> splineTeeth(double D, double m);

CONSTRUE_REGEN_API bool splineSizeInTable(double D, double m, int z);

}
