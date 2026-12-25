// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "cam/cam_export.h"
#include "cam/library.h"

#include "base_error/error.h"
#include "base_geom/math.h"
#include "base_json/json.h"

#include <array>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace construe::cam {

struct StockDef {
    std::string kind = "box";
    std::optional<Vec3> size;
    std::array<double, 6> margins{0, 0, 0, 0, 0, 0};
    double diameter = 0, inner = 0, length = 0;
    std::array<double, 2> faceMargins{0, 0};
    std::string axis = "z";
    std::string element, body;
    double margin = 0;
};

struct Cutting {
    std::optional<double> spindle, feed, plunge, vc, fz;
    std::string coolant = "flood";
};

struct CONSTRUE_CAM_API Operation {
    std::string id, type, name, tool;
    bool suppressed = false;
    std::vector<std::string> refs;
    Json params = Json::object();
    Cutting cutting;
    double param(const std::string& key, double fallback) const;
    std::string text(const std::string& key, const std::string& fallback) const;
};

struct Setup {
    std::string id, name;
    std::string axis = "+Z";
    double rotation = 0;
    double rotaryAngle = 0;
    std::string zero = "stockTop";
    std::string zeroRef;
    std::optional<Point3> zeroPoint;
    int offset = 54;
    Json fixtures = Json::array();
    std::vector<Operation> operations;
};

struct CONSTRUE_CAM_API Machining {
    std::string part, body, material, materialGroup;
    Machine machine;
    std::vector<Tool> tools;
    StockDef stock;
    std::vector<Setup> setups;
    std::string post = "fanuc";
    Json postParams = Json::object();
    const Tool* tool(const std::string& id) const;
};

CONSTRUE_CAM_API Result<Machining> machiningFromJson(const Json& record, const std::function<Result<double>(const std::string&)>& lengths = {});
CONSTRUE_CAM_API Json machiningToJson(const Machining& m);

CONSTRUE_CAM_API Json newMachiningRecord(const std::string& part, const Machine& machine);

CONSTRUE_CAM_API Mat3 setupRotation(const Setup& s);
CONSTRUE_CAM_API Vec3 axisVector(const std::string& axis);

CONSTRUE_CAM_API bool isTurningOperation(const std::string& type);

}
