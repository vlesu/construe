// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/session_types.h"
#include "api/sketch_state.h"
#include "doc/types.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "regen/part_model.h"
#include "sketch/constraint.h"
#include "sketch/projection.h"
#include "sketch/result.h"

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace construe::sketch {
struct Underlay;
}

namespace construe::api_sketch {

inline constexpr double IMPORT_GLUE_TOL = 1e-3;
inline constexpr double IMPORT_TIME_LIMIT_S = 60;
inline constexpr int IMPORT_TIME_ENTITIES = 100000;

struct VectorLayerInfo {
    std::string name;
    bool visible = true;
    int curves = 0;
};

struct VectorFileInfo {
    std::vector<VectorLayerInfo> layers;
    double unitMm = 1;
    bool unitsFromFile = false;
    std::array<double, 4> box{};
    int curves = 0;
    std::map<std::string, int> skipped;
};

struct VectorImportOptions {
    std::optional<std::vector<std::string>> layers;
    std::optional<double> unitMm;
    double scale = 1;
    std::string anchor = "origin";
    double rotation = 0;
    bool construction = false;
    bool fix = false;
    bool tangents = true;
    double tolerance = IMPORT_GLUE_TOL;
};

struct VectorImportResult {
    std::string sketch;
    std::vector<std::string> entities;
    int duplicates = 0, coincident = 0, tangent = 0;
    std::map<std::string, int> skipped;
};

}
