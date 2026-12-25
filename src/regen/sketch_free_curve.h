// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_geom/approx.h"
#include "base_geom/math.h"
#include "kernel/queries.h"
#include "sketch/sketch.h"

#include <memory>
#include <optional>
#include <vector>

namespace construe::regen {

struct SketchFreeCurve {
    std::shared_ptr<const kernel::GeometryEvaluator> eval;
    std::vector<Point3> polyline;
};

std::optional<SketchFreeCurve> sketchFreeCurve(const sketch::Entity& e, const sketch::SolvedState& s, const Plane& frame,
                                               const sketch::SketchData* sd = nullptr);

std::optional<SketchFreeCurve> spaceFreeCurve(const approx::Curve3& c);

}
