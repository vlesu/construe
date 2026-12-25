// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_sketch/sketch_tool_traits.h"

#include <array>
#include <cstddef>

namespace construe::app {

namespace {

using T = SketchTool;

struct Row {
    T tool;
    SketchToolTraits traits;
};

constexpr SketchToolTraits draw(std::string_view n, bool construction, bool sizeInput = false, bool equal = false) {
    return {n, true, construction, sizeInput, equal, false, false, false};
}
constexpr SketchToolTraits other(std::string_view n, bool selectActions = false, bool gathers = false, bool target = false) {
    return {n, false, false, false, false, selectActions, gathers, target};
}

constexpr std::array<Row, 36> ROWS = {{
    {T::Select, other("Select", true)},
    {T::Point, draw("Point", false)},
    {T::Line, draw("Line", true, true, true)},
    {T::Rectangle, draw("Rectangle", true, true)},
    {T::Circle, draw("Circle", true, true, true)},
    {T::Dimension, other("Dimension", false, true, true)},
    {T::Constraint, other("Constraint", false, true, true)},
    {T::Arc3, draw("Arc3", true, false, true)},
    {T::ArcCenter, draw("ArcCenter", true, true, true)},
    {T::TangentArc, draw("TangentArc", true)},
    {T::CenterRectangle, draw("CenterRectangle", true, true)},
    {T::Trim, other("Trim")},
    {T::Project, other("Project", false, false, true)},
    {T::Polygon, draw("Polygon", true, true)},
    {T::Circle3, draw("Circle3", true, false, true)},
    {T::Mirror, other("Mirror", false, false, true)},
    {T::Offset, other("Offset")},
    {T::SketchFillet, other("SketchFillet")},
    {T::SketchChamfer, other("SketchChamfer")},
    {T::Text, draw("Text", true)},
    {T::Construction, other("Construction", true)},
    {T::PatternLinear, other("PatternLinear", false, false, true)},
    {T::PatternCircular, other("PatternCircular", false, false, true)},
    {T::Ellipse, draw("Ellipse", true)},
    {T::Star, draw("Star", true, true)},
    {T::SplineControl, draw("SplineControl", true)},
    {T::SplineThrough, draw("SplineThrough", true)},
    {T::Extend, other("Extend")},
    {T::Split, other("Split")},
    {T::Corner, other("Corner")},
    {T::EllipseArc, draw("EllipseArc", true)},
    {T::Slot, draw("Slot", true, true)},
    {T::Move, other("Move")},
    {T::Rotate, other("Rotate")},
    {T::Copy, other("Copy")},
    {T::Scale, other("Scale")},
}};

constexpr bool inEnumOrder() {
    for (std::size_t i = 0; i < ROWS.size(); ++i)
        if (static_cast<std::size_t>(ROWS[i].tool) != i) return false;
    return true;
}
static_assert(inEnumOrder(), "sketch tool table: one row per tool, in enum order");
static_assert(static_cast<std::size_t>(T::Scale) + 1 == ROWS.size(), "sketch tool table: a row for every tool");

}

const SketchToolTraits& sketchToolTraits(SketchTool t) { return ROWS[static_cast<std::size_t>(t)].traits; }

const std::vector<SketchTool>& allSketchTools() {
    static const std::vector<SketchTool> all = [] {
        std::vector<SketchTool> v;
        for (const auto& r : ROWS) v.push_back(r.tool);
        return v;
    }();
    return all;
}

}
