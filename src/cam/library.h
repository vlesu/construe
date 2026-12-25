// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "cam/cam_export.h"

#include "base_error/error.h"
#include "base_geom/math.h"
#include "base_json/json.h"
#include "toolpath/tool_shape.h"

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace construe::cam {

struct Machine {
    std::string id, name, kind = "mill3";
    BBox3 travel = BBox3(Point3(0, 0, -400), Point3(500, 400, 0));
    struct Rotary {
        std::string axis = "B";
        Point3 center = Point3::Zero();
        std::array<double, 2> limits{-120, 120};
    };
    std::optional<Rotary> rotary;
    std::array<double, 2> spindle{100, 10000};
    double feedMax = 10000, rapid = 20000;
    int slots = 24;
    double changeTime = 5;
    double toolLengthMax = 250, toolDiameterMax = 80;
    std::string post = "fanuc";
    bool lathe() const { return kind == "lathe"; }
};

struct Holder {
    std::string id, name;
    std::vector<toolpath::HolderSegment> segments;
};

struct CONSTRUE_CAM_API Tool {
    std::string id, name, kind = "flatEndMill";
    int number = 1;
    Json params = Json::object();
    std::optional<Holder> holder;

    double param(const std::string& key, double fallback = 0) const;
    std::string text(const std::string& key, const std::string& fallback = {}) const;
    double diameter() const { return param("diameter"); }
    int edges() const;
    bool turning() const;
    toolpath::ToolShape shape() const;
};

struct Post {
    std::string id, name;
    Json data = Json::object();
};

CONSTRUE_CAM_API const std::vector<Machine>& builtinMachines();
CONSTRUE_CAM_API const std::vector<Holder>& builtinHolders();
CONSTRUE_CAM_API const std::vector<Tool>& builtinTools();
CONSTRUE_CAM_API const std::vector<Post>& builtinPosts();

CONSTRUE_CAM_API Json machineToJson(const Machine& m);
CONSTRUE_CAM_API Result<Machine> machineFromJson(const Json& j);
CONSTRUE_CAM_API Json toolToJson(const Tool& t);
CONSTRUE_CAM_API Result<Tool> toolFromJson(const Json& j);

struct UserLibrary {
    std::vector<Machine> machines;
    std::vector<Tool> tools;
};
CONSTRUE_CAM_API Result<UserLibrary> readUserLibrary(const std::string& dir);
CONSTRUE_CAM_API Status writeUserLibrary(const std::string& dir, const UserLibrary& lib);

CONSTRUE_CAM_API const Post* findPost(const std::string& id);

}
