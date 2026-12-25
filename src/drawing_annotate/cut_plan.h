// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "drawing_annotate/cut_sheet.h"
#include "drawing_cut/cutting.h"
#include "drawing_annotate/sheet.h"

#include <Eigen/Geometry>

#include <optional>
#include <string>
#include <vector>

namespace construe::drawing {

inline constexpr double CUT_LAYOUT_GAP_MM = 20;
inline constexpr double CUT_PLANE_TOL = 1e-4;
inline constexpr double CUT_LABEL_LINE_MM = 8;

Result<CutPart> cutPartEngraved(const kernel::Kernel& k, const regen::StatePtr& st, const doc::Element* el, const std::string& element,
                                const std::string& file);
Primitive cutPrimitive(const CutCurve& c);
void cutExtendPlace(const Primitive& p, Point2& lo, Point2& hi);

std::string cutItemTitle(const CutAssemblyItem& it);
void cutDrawItem(const std::string& viewId, const CutAssemblyItem& it, const Point2& center, SheetGraphics& g);
Eigen::AlignedBox2d cutItemPlace(const CutAssemblyItem& it, const Point2& center);
Point2 cutFreePosition(const std::vector<Eigen::AlignedBox2d>& occupied, double w, double h);
std::vector<Eigen::AlignedBox2d> cutOccupiedBoxes(const SheetGraphics& g);
Point2 cutPlaceFree(const CutAssemblyItem& it, std::vector<Eigen::AlignedBox2d>& occupied, bool* overflow = nullptr);
using contract::cutPlaceFree;

SheetGraphics composeCutSheet(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet, const ModelProvider& models);

}
