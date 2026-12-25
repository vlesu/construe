// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include <array>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace construe::api_freeform {

struct FreeformSide {
    std::string key;
    std::vector<std::string> nodes;
    std::string name;
};

struct FreeformInfo {
    std::map<std::string, std::array<double, 3>> nodes;
    std::map<std::string, std::vector<std::string>> cells;
    std::vector<FreeformSide> sides;
    std::vector<std::pair<std::string, std::string>> sharp;
    std::vector<std::string> mirrored;
    std::map<std::string, std::string> bindings;
    std::map<std::string, std::pair<double, double>> seams;
    int level = 0;
};

struct FreeformMesh {
    std::vector<std::array<double, 3>> vertices;
    std::vector<std::array<double, 3>> normals;
    std::vector<std::array<int, 3>> triangles;
};

struct FreeformPick {
    std::string side;
    double u = 0, v = 0, distance = 0;
};

}

namespace construe::api {

using FreeformSide = api_freeform::FreeformSide;
using FreeformInfo = api_freeform::FreeformInfo;
using FreeformMesh = api_freeform::FreeformMesh;
using FreeformPick = api_freeform::FreeformPick;

}
