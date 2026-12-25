// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "drawing_annotate/tables.h"
#include "drawing_annotate/sheet.h"

#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace construe::drawing {

inline constexpr double SHEET_ROOM_EPS = 1e-6;
inline constexpr double SHEET_ROOM_OVERLAP_TOL = 0.1;

void addTo(SheetBox& box, const Point2& p);
void addTo(SheetBox& box, const SheetBox& b);
bool boxInside(const SheetBox& box, const SheetBox& o);
bool boxesMeet(const SheetBox& box, const SheetBox& o);
SheetBox primitivesExtent(const std::vector<Primitive>& prims);

int roomInterference(const SheetRoom& room, const SheetBox& b, const std::string& view, bool ownViewDimensions = true,
                     const std::vector<SheetBox>& extra = {});

using LeaderSegment = std::pair<Point2, Point2>;
Point2 freeLeaderEnd(const SheetRoom& room, const std::string& view, const Point2& S, double L,
                     const std::function<SheetBox(const Point2&)>& boxOf, const std::vector<SheetBox>& extra = {},
                     const std::vector<LeaderSegment>& leaders = {});
bool segmentsCross(const Point2& a, const Point2& b, const Point2& c, const Point2& d);

SheetRoom sheetRoomDuringBuild(const doc::Element& drawing, const doc::Sheet& sheet, const SheetGraphics& g,
                                const ModelProvider* models = nullptr, const doc::Document* d = nullptr);

}
