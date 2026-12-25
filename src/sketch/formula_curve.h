// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "sketch/sketch_export.h"

#include "base_geom/approx.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "expr/variables.h"
#include "sketch/data.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace construe::sketch {

inline constexpr double FORMULA_CURVE_PLANE_TOL = 1e-6;
inline constexpr double FORMULA_CURVE_PARALLEL_TOL = 1e-7;

struct FormulaContext {
    const expr::VariableTable* vars = nullptr;
    expr::DocumentUnits units;
    construe::Plane frame;
    std::function<Result<approx::Curve3>(const std::string& feature)> partCurve;
    std::function<std::string()> newId;
    std::function<bool(const std::string& id)> issued;
};

CONSTRUE_SKETCH_API Result<approx::Curve3> formulaGeometry(const FormulaDef& f, const FormulaContext& ctx, std::vector<Error>* warnings = nullptr);
CONSTRUE_SKETCH_API std::array<double, 6> composeTransform(const std::array<double, 6>& after, const std::optional<std::array<double, 6>>& before);

struct FormulaRefresh {
    std::vector<Error> errors;
    std::vector<Error> warnings;
    bool changed = false;
};
CONSTRUE_SKETCH_API FormulaRefresh refreshFormulaCurves(SketchData& s, const FormulaContext& ctx);
CONSTRUE_SKETCH_API bool hasFormulaCurves(const SketchData& s);

CONSTRUE_SKETCH_API std::optional<construe::Plane> curvePlane(const approx::Curve3& c);
CONSTRUE_SKETCH_API std::optional<construe::Plane> pointsPlane(const std::vector<Point3>& P, double tol);

}
