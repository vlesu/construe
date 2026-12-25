// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/session_types.h"
#include "base_json/json.h"
#include "doc/types.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "regen/assembly_model.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "kernel/kernel_fwd.h"
#include "regen_assembly/assembly_solve.h"
#include "base_geom/approx.h"
#include "kernel/operation_params.h"
#include "kernel/projection.h"
#include "kernel/shape.h"
#include "regen/names.h"
#include "kernel/history.h"
#include "sheet/sheet_fwd.h"
#include "sketch/projection.h"
#include "sketch/result.h"
#include "regen/part_model.h"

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

namespace construe::api {

struct FaceAxis {
    std::string ref, face;
    regen::MatePrimitive::Surface surface = regen::MatePrimitive::Surface::None;
    double radius = 0;
    Vec3 point = Vec3::Zero(), dir = Vec3::UnitZ();
};

struct InstanceInfo {
    std::string name;
    std::optional<std::string> designation, material;
    std::optional<std::string> library;
    std::string libraryStandard;
    double volume = 0;
    std::optional<double> mass;
};

struct Placement {
    std::array<double, 3> position{0, 0, 0};
    std::array<double, 4> rotation{1, 0, 0, 0};
};

struct ResolvedRef {
    std::string file, element, name, kind;
};

struct ShownWeld {
    Json weld;
    std::shared_ptr<const doc::Document> doc;
    std::string path;
};

}
