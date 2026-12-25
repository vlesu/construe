// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/cancel.h"
#include "base_error/error.h"
#include "base_json/json.h"
#include "base_geom/math.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/types.h"
#include "kernel/kernel_fwd.h"
#include "regen/assembly_model.h"
#include "regen/part_model.h"
#include "regen/regen_export.h"
#include "solutions/solutions.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace construe::regen {

struct ConnectionFrame {
    Point3 O = Point3::Zero();
    Vec3 X = Vec3::UnitX(), Y = Vec3::UnitY(), Z = Vec3::UnitZ();
    Point3 at(double x, double y, double z) const { return O + x * X + y * Y + z * Z; }
};

struct ConnectionPlan {
    solutions::Plan plan;
    ConnectionFrame frame;
    std::vector<std::string> pack;
    std::map<std::string, std::string> inputParts;
};

struct PackCache {
    struct Pack {
        std::optional<Error> error;
        std::vector<solutions::Value> values;
        std::vector<std::string> parts;
    };
    std::map<std::string, Pack> packs;
    std::map<std::string, double> depths;
    bool measure = true;
    int probes = 0;
};

CONSTRUE_REGEN_API ConnectionPlan planConnection(const kernel::Kernel& k, const solutions::Definition& def, const solutions::TableProvider& tables,
                              const Json& inputs, const Json& choices, const PartState& v, const Cancel* cancel = nullptr,
                              PackCache* cache = nullptr);

CONSTRUE_REGEN_API Result<std::optional<std::vector<Point3>>> connectionSketchPoints(const doc::Element& el, const PartState& v,
                                                                  const solutions::Definition& def, const Json& inputs);

CONSTRUE_REGEN_API Json inputsAtPoint(const solutions::Definition& def, const Json& inputs, const Point3& p);

CONSTRUE_REGEN_API Json mergePointReports(const std::vector<Json>& reports, const char* countKey = "points");

CONSTRUE_REGEN_API bool isPointsSketch(const solutions::Definition& def, const Json& inputs);

CONSTRUE_REGEN_API std::vector<Json> axisPositions(const solutions::Definition& def, const Json& inputs);

CONSTRUE_REGEN_API Json withoutAxis(const solutions::Definition& def, const Json& inputs);

CONSTRUE_REGEN_API Result<std::vector<Json>> connectionPositions(const doc::Element& el, const PartState& v, const solutions::Definition& def,
                                                   const Json& inputs, bool* byAxes = nullptr);

CONSTRUE_REGEN_API void mergeCoincidentPositions(const kernel::Kernel& k, const PartState& v, const solutions::Definition& def,
                              std::vector<Json>& positions);

CONSTRUE_REGEN_API solutions::TableProvider connectionTables(const doc::Document& d, const doc::SolutionCopy& copy, const Json& tableMap);

CONSTRUE_REGEN_API Json connectionReport(const ConnectionPlan& p, const std::map<std::string, std::string>& libraries,
                           const std::vector<std::vector<std::string>>& changed = {}, const PartState* partsOf = nullptr);

CONSTRUE_REGEN_API void mergeCoaxialOwned(const kernel::Kernel& k, const PartState& partsOf, Json& report);

}
