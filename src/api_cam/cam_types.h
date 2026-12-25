// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "base_geom/math.h"
#include "base_json/json.h"

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace construe::api_cam {

struct CamRemark {
    std::string code;
    std::string severity;
    Json values = Json::object();
    std::vector<std::string> faces;
};

struct CamCheck {
    std::vector<std::string> directions;
    std::vector<CamRemark> remarks;
    std::vector<std::string> warningFaces, badFaces;
};

struct CamPath {
    std::string setup, operation, name;
    std::vector<Point3> points;
    std::vector<bool> rapid;
    double length = 0, time = 0;
    std::vector<std::string> warnings;
    std::optional<Error> error;
};

struct CamPaths {
    bool ready = false;
    std::vector<CamPath> operations;
};

struct CamCollision {
    std::string setup, operation, kind;
    Point3 at = Point3::Zero();
};

struct CamSimulation {
    int segments = 0, total = 0;
    std::string setup, operation;
    Point3 tool = Point3::Zero();
    std::vector<CamCollision> collisions;
    double maxUndercut = 0, maxGouge = 0;
    Point3 undercutAt = Point3::Zero(), gougeAt = Point3::Zero();
    std::vector<std::array<float, 3>> vertices, colors;
    std::vector<std::array<int, 3>> triangles;
    double volume = 0, partVolume = 0;
};

struct CamLibraryItem {
    std::string id, name, kind;
    bool user = false;
};

}
