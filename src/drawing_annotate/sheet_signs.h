// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "drawing_annotate/sheet.h"

#include <functional>
#include <optional>
#include <string>
#include <string>
#include <utility>
#include <vector>

namespace construe::drawing {

inline constexpr double SIGN_LEADER_MM = 10;
inline constexpr double SIGN_TEXT_GAP_MM = 1;
inline constexpr double EDGE_SIGN_BAR_MM = 5, EDGE_SIGN_MIN_SHELF_MM = 4;
inline constexpr double CENTER_HOLE_SIGN_MM = 5, CENTER_HOLE_GAP_MM = 1, CENTER_HOLE_EDGE_ON = 0.5;
inline constexpr double MASS_CENTER_CROSS_MM = 3;

std::optional<Point3> massCenter(const kernel::Kernel& k, const std::vector<kernel::PlacedShape>& bodies,
                                 const std::vector<std::optional<double>>& densities);

struct MassCenterLine {
    bool built = false;
    Point2 center{0, 0}, a{0, 0}, b{0, 0};
};
std::optional<MassCenterLine> massCenterLineGeometry(const kernel::Kernel& k, const regen::PartState& s,
                                                     const std::vector<kernel::PlacedShape>& bodies,
                                                     const std::vector<std::optional<double>>& densities, const std::string& instance,
                                                     bool vertical, const std::function<Point2(const Point3&)>& toSheet);

struct HoleCalloutData {
    int count = 1;
    double diameter = 0;
    std::optional<double> depth;
    std::string thread;
    std::optional<double> threadDepth;
    std::optional<std::pair<double, double>> counterbore, countersink;
};
std::string calloutText(const HoleCalloutData& h, bool gost);

void appendViewSigns(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet, const ModelProvider& models,
                     SheetGraphics& out);

}
