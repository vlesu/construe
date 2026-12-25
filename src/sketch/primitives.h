// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "sketch/sketch_export.h"

#include "sketch/groups.h"

#include <optional>
#include <string>
#include <vector>

namespace construe::sketch {

inline constexpr int PRIMITIVE_MAX_SIDES = 40;

struct PrimitivePlacement {
    double x = 0, y = 0, size = 0, angle = 0;
};

struct PolygonParams {
    int sides = 6;
    bool inscribed = true;
    PrimitivePlacement start;
};

struct StarParams {
    int rays = 5;
    double d1 = 0, d2 = 0;
    std::string d1Text, d2Text;
    PrimitivePlacement start;
};

struct SlotParams {
    bool arc = false;
    double width = 0, length = 0;
    std::string widthText, lengthText;
    PrimitivePlacement start;
    double radius = 0;
};
CONSTRUE_SKETCH_API std::optional<PrimitivePlacement> slotPlacement(const SketchData& s, const Group& old, bool arc);
CONSTRUE_SKETCH_API std::string slotFits(bool arc, double width, double length, double radius);

CONSTRUE_SKETCH_API std::optional<PrimitivePlacement> polygonPlacement(const SketchData& s, const Group& old);
CONSTRUE_SKETCH_API std::optional<PrimitivePlacement> starPlacement(const SketchData& s, const Group& old);

CONSTRUE_SKETCH_API std::vector<GroupItem> polygonItems(const SketchData& s, const Group* old, const PolygonParams& p);
CONSTRUE_SKETCH_API std::vector<GroupItem> starItems(const SketchData& s, const Group* old, const StarParams& p);
CONSTRUE_SKETCH_API std::vector<GroupItem> slotItems(const SketchData& s, const Group* old, const SlotParams& p);

}
