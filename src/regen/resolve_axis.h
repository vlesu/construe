// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include <optional>
#include <string>

#include "regen/eval_common.h"

namespace construe::regen::detail {

enum AxisKind : unsigned {
    AXIS_DATUM = 1u << 0,
    AXIS_FEATURE = 1u << 1,
    AXIS_EDGE = 1u << 2,
    AXIS_CIRCLE_EDGE = 1u << 3,
    AXIS_FACE = 1u << 4,
    AXIS_SKETCH_LINE = 1u << 5,
    AXIS_PROFILE_LINE = 1u << 6,
    AXIS_NORMAL = 1u << 7,
    AXIS_REVOLVE = 1u << 8,
    AXIS_CSYS = 1u << 9,
    AXIS_CURVE = 1u << 10,
};
inline constexpr unsigned AXIS_ANY = AXIS_DATUM | AXIS_FEATURE | AXIS_EDGE | AXIS_CIRCLE_EDGE | AXIS_FACE | AXIS_SKETCH_LINE | AXIS_REVOLVE | AXIS_CSYS | AXIS_CURVE;

struct AxisField {
    unsigned kinds = AXIS_ANY;
    std::string name = "axis";
    std::string profileSketch;
};

std::optional<RefAxis> resolveAxis(Ctx& c, const PartState& in, const Json& r, const std::string& sub, const AxisField& f);

CurveFn paramCurveFn(const approx::Curve3& curve);
std::optional<CurveFn> paramCurveRef(Ctx& c, const PartState& in, const std::string& id, const std::string& sub);

std::optional<RefAxis> revolveAxisOf(Ctx& c, const PartState& in, const std::string& id, const std::string& sub);

inline AxisField profileAxisField(const std::string& sketch) { return AxisField{AXIS_ANY | AXIS_PROFILE_LINE, "axis", sketch}; }

}
