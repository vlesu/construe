// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "base_json/json.h"
#include "base_geom/math.h"
#include "kernel/kernel_fwd.h"
#include "kernel/shape.h"
#include "regen/names.h"
#include "regen/part_model.h"
#include "regen/regen_export.h"
#include "sheet/bodies.h"
#include "sheet/features.h"
#include "sheet/layouts.h"
#include "sheet/model.h"
#include "sheet/sheet_fwd.h"

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace construe::regen {

CONSTRUE_REGEN_API bool hasFlatPattern(const PartState& st);

CONSTRUE_REGEN_API StatePtr flatState(const kernel::Kernel& k, const StatePtr& st);

CONSTRUE_REGEN_API StatePtr flatSketchInput(const kernel::Kernel& k, const StatePtr& st);

CONSTRUE_REGEN_API std::optional<Plane> flatSketchFrame(const sheet::Model& m, const std::optional<std::array<double, 9>>& local);

CONSTRUE_REGEN_API Result<std::shared_ptr<const sheet::FlatPattern>> flatPatternOf(const kernel::Kernel& k, const StatePtr& st);

CONSTRUE_REGEN_API std::optional<Error> flatOverlap(const PartState& st, const std::string& name);

CONSTRUE_REGEN_API std::shared_ptr<const std::vector<kernel::Shape>> overlapShapes(const kernel::Kernel& k, const StatePtr& st, bool flat);

CONSTRUE_REGEN_API Result<std::vector<std::string>> roundAllEdges(const kernel::Kernel& k, const StatePtr& st);

CONSTRUE_REGEN_API std::optional<Point2> roundAllCorner(const kernel::Kernel& k, const PartState& st, const naming::EdgeEntry& ee);

CONSTRUE_REGEN_API const Json& sheetStockTable();

CONSTRUE_REGEN_API const Json* sheetStockProduct(const std::string& id);

CONSTRUE_REGEN_API bool sheetStockThickness(const Json& stock, double thickness);

CONSTRUE_REGEN_API std::string sheetStockDesignation(const Json& stock, double thickness, const Json& material);

struct SheetBendDefaults {
    double radius = 0;
    double kFactor = 0;
};

CONSTRUE_REGEN_API SheetBendDefaults sheetBendDefaults(const std::string& materialId, double thickness);

CONSTRUE_REGEN_API std::optional<double> sheetThicknessOf(const PartState& state);

CONSTRUE_REGEN_API Json blankToJson(const sheet::Model& m);

}
