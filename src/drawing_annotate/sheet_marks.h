// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "drawing_views/view_edit.h"
#include "drawing_annotate/specs.h"
#include "drawing_annotate/welding.h"
#include "drawing_annotate/sheet.h"
#include "drawing_annotate/sheet_room.h"
#include "doc/types.h"
#include "doc/sheet_objects.h"

#include <functional>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace construe::drawing {

inline constexpr double MARK_MIN_LEADER_MM = 5;
inline constexpr double MARK_TARGET_SNAP_MM = 2;

const ViewPlacement* findPlacement(const SheetGraphics& out, const std::string& view);
void markLost(SheetGraphics& out, const doc::SheetMark& m, const std::string& source);
using ViewMarkFn = std::function<void(const doc::SheetMark&, const ViewTriad&, const ViewPlacement*)>;
void forEachViewMark(const doc::Sheet& sheet, std::string_view kind, SheetGraphics& out, const ViewMarkFn& fn, bool withoutView = false);
bool lostBinding(std::string_view code);
bool instanceSuppressed(const doc::Element& assembly, const std::string& ref);
bool onSuppressedInstance(const doc::Document& d, const doc::Sheet& sheet, const std::string& view, const std::string& ref);

std::string markModel(const doc::Sheet& sheet, const doc::SheetMark& m);

std::optional<std::pair<Point2, size_t>> nearestOnPolylines(const std::vector<std::vector<Point2>>& polys, const Point2& p);

struct MarkRoom {
    SheetGraphics graphics;
    SheetRoom room;
};
MarkRoom markRoom(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet, const ModelProvider& models);
int markInterference(const MarkRoom& room, const SheetBox& b, const std::string& view, const std::vector<SheetBox>& extra);

std::vector<doc::SheetMark> annotationMarks(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet,
                                            const ModelProvider& models, const std::vector<std::string>& views = {});
std::vector<doc::SheetMark> weldMarks(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet,
                                      const ModelProvider& models, const std::vector<std::string>& views = {});

}
