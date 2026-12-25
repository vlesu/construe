// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_geom/math.h"
#include "doc/model.h"

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace construe::api {

struct ReconstructReport {
    std::string element;
    std::string level;
    std::vector<std::pair<std::string, std::string>> features;
    bool base = false;
    std::vector<std::pair<std::string, std::string>> notes;
    std::vector<std::vector<std::string>> noteFaces;
    std::vector<std::vector<Point3>> notePoints;
    int faces = -1;
    int baseFaces = -1;
    bool rounded = false;
    bool roundChanged = false;
    bool baseMatchesCore = false;
    std::vector<ReconstructReport> parts;
    int instances = 1;
    std::string assembly;
    struct Heal {
        bool healed = false;
        double toleranceBefore = 0;
        double toleranceAfter = 0;
    };
    std::optional<Heal> heal;
    bool replaced = false;
    int remapped = 0;
    std::vector<std::pair<std::string, std::string>> lostRefs;
    std::vector<std::string> lostKinds;
};

struct ReconstructOptions {
    double roundTolerance = 0;
    double healTolerance = 0;
    bool replace = false;
    double productSeconds = 300;
    double bodySeconds = 300;
    bool keepPartial = false;
};

struct ReconstructPrepared {
    doc::Document document;
    ReconstructReport report;
    uint64_t revision = 0;
    bool unchanged = false;
};

}
