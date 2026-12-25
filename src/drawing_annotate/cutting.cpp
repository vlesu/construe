// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_cut/cutting.h"

#include "drawing_annotate/cut_plan.h"

#include <algorithm>
#include <iterator>

namespace construe::drawing::contract {

namespace {

CutBox toCutBox(const Eigen::AlignedBox2d& b) { return {b.min(), b.max()}; }
Eigen::AlignedBox2d toAlignedBox(const CutBox& b) { return Eigen::AlignedBox2d(b.min, b.max); }

}

std::vector<CutBox> cutOccupied(const SheetGraphics& g) {
    const auto boxes = cutOccupiedBoxes(g);
    std::vector<CutBox> out;
    std::transform(boxes.begin(), boxes.end(), std::back_inserter(out), toCutBox);
    return out;
}

Point2 cutPlaceFree(const CutAssemblyItem& item, std::vector<CutBox>& occupied, bool* overflow) {
    std::vector<Eigen::AlignedBox2d> boxes;
    std::transform(occupied.begin(), occupied.end(), std::back_inserter(boxes), toAlignedBox);
    const Point2 p = drawing::cutPlaceFree(item, boxes, overflow);
    occupied.clear();
    std::transform(boxes.begin(), boxes.end(), std::back_inserter(occupied), toCutBox);
    return p;
}

}
