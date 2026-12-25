// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "regen/tables.h"

#include "base_json/json.h"

#include <optional>
#include <string>
#include <vector>

namespace construe::regen {

enum class SplineCentring { Flank, Diameter, Inner };
struct SplineFit {
    std::string hubFlank, shaftFlank;
    std::string hubDiameter, shaftDiameter;
};
std::optional<std::string> splineFitError(SplineCentring c, const SplineFit& f);

struct SplineDeviation {
    double upper = 0, middle = 0, lower = 0;
};
std::optional<SplineDeviation> splineDeviation(const std::string& field, double m, double d);

enum class SplinePart { Joint, Hub, Shaft };
std::string splineDesignation(double D, double m, SplineCentring c, const SplineFit& f, SplinePart part);

}
