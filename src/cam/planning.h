// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "cam/cam_export.h"
#include "cam/library.h"
#include "cam/machining.h"

#include "base_error/cancel.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "base_json/json.h"
#include "kernel/kernel_fwd.h"
#include "kernel/shape.h"
#include "toolpath/moves.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace construe::cam {

struct Feature {
    std::string kind;
    Vec3 axis = Vec3::UnitZ();
    Point3 at = Point3::Zero();
    double diameter = 0, depth = 0, width = 0, pitch = 0;
    std::string thread;
    bool through = false, internal = false, left = false;
    std::vector<int> faces, edges;
};

struct ThreadFeature {
    std::string designation;
    double z0 = 0, z1 = 0;
    bool internal = false, left = false;
};
CONSTRUE_CAM_API Result<std::vector<Feature>> partFeatures(const kernel::Kernel& k, const kernel::Shape& body, bool lathe,
                                                           const std::vector<std::string>& directions, const std::vector<ThreadFeature>& threads,
                                                           const Cancel* cancel = nullptr);

CONSTRUE_CAM_API Machining suggestOperations(const Machining& base, const std::vector<Feature>& features, const std::vector<std::string>& directions,
                                             const std::vector<Tool>& library);

struct CuttingRow {
    std::string group, toolMaterial, operation;
    double dMin = 0, dMax = 1e9, vc = 0, fz = 0;
    std::string source;
};
struct CuttingTable {
    std::vector<std::pair<std::string, std::vector<std::string>>> groups;
    std::vector<CuttingRow> rows;
};
CONSTRUE_CAM_API const CuttingTable& builtinCuttingTable();
CONSTRUE_CAM_API Result<CuttingTable> cuttingTableFromJson(const Json& j);
CONSTRUE_CAM_API std::optional<std::string> materialGroup(const CuttingTable& t, const std::string& materialId);

struct CuttingResult {
    double spindle = 0, feed = 0, plunge = 0, vc = 0, fz = 0;
    bool css = false;
    bool fromTable = false;
    std::vector<std::string> warnings;
};
CONSTRUE_CAM_API CuttingResult cuttingData(const Operation& op, const Tool& tool, const std::string& group, const Machine& m, const CuttingTable& t);

struct StockShape {
    std::string kind = "box";
    BBox3 box;
    double ro = 0, ri = 0;
    Vec3 axis = Vec3::UnitZ();
    kernel::Shape body;
};
CONSTRUE_CAM_API Result<StockShape> stockShape(const kernel::Kernel& k, const StockDef& s, const kernel::Shape& part, const kernel::Shape* stockBody);

struct OperationPath {
    std::string operation;
    toolpath::Toolpath path;
    toolpath::PathStats stats;
    std::vector<std::string> warnings;
    std::optional<Error> error;
};
struct SetupFrame {
    Mat3 rotation = Mat3::Identity();
    Point3 zero = Point3::Zero();
    BBox3 stock;
    BBox3 part;
};
CONSTRUE_CAM_API SetupFrame setupFrame(const Setup& s, const BBox3& stockBox, const BBox3& partBox);
CONSTRUE_CAM_API Result<kernel::Shape> toSetup(const kernel::Kernel& k, const kernel::Shape& s, const SetupFrame& f);

CONSTRUE_CAM_API Result<std::vector<OperationPath>> setupPaths(const kernel::Kernel& k, const Machining& m, size_t setup, const kernel::Shape& part,
                                                               const StockShape& stock, const CuttingTable& table,
                                                               const std::function<std::optional<std::vector<int>>(const std::string&)>& refFaces,
                                                               const Cancel* cancel = nullptr);

}
