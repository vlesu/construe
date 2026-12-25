// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "drawing_views/view_edit.h"
#include "drawing_annotate/specs.h"
#include "drawing_annotate/sheet.h"
#include "drawing_annotate/specification.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace construe::drawing {

inline constexpr double BALLOON_TEXT_H = 5;
inline constexpr double BALLOON_DOT_R_MM = 0.6;
inline constexpr double BALLOON_LEADER_MM = 12;
inline constexpr double BALLOON_SHELF_GAP_MM = 1;
inline constexpr double BALLOON_TEXT_GAP_MM = 1;
inline constexpr double BALLOON_GROUP_STEP_MM = 7;
inline constexpr double PARTS_LIST_BOTTOM_MM = 60;

SpecContent assemblySpecContent(const doc::Document& d, const std::string& assembly, const ModelProvider& models,
                                const std::string& file = {});
std::optional<size_t> balloonItem(const doc::Element& assembly, const SpecContent& c, const std::string& face);

using ComposeSheet = std::function<std::optional<SheetGraphics>(const doc::Sheet& sheet)>;

std::optional<std::string> partItemNumber(const doc::Document& d, const doc::Sheet& sheet, const std::string& element,
                                          const ModelProvider& models);
std::string balloonText(const std::string& number, int count);

void appendBalloons(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet, const ModelProvider& models,
                    SheetGraphics& out);
void appendPartsLists(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet, const ModelProvider& models,
                      SheetGraphics& out);

}
