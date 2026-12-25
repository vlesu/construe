// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "drawing_annotate/specs.h"
#include "drawing_annotate/sheet.h"

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace construe::drawing {

inline constexpr int CHANGE_LOG_ROWS = 29;

using LinkedDocs = std::function<const doc::Document*(const std::string& file)>;

using SpecConnections = std::map<std::string, Json>;

using SpecVolumes = std::function<std::optional<double>(const std::string& instance)>;

using SpecPages = std::vector<std::vector<SpecLine>>;

std::vector<SpecLine> partsListLines(const SpecContent& c);
SheetSize partsListSize(const SpecContent& c);
void appendPartsListTable(const SpecContent& c, const Point2& topLeft, const std::string& role, SheetGraphics& g);

const std::vector<std::string>& specificationTitleKeys();

inline constexpr double SPEC_ROW_H = 8, SPEC_HEADER_H = 15;
inline constexpr int SPEC_ROWS_FIRST = 29, SPEC_ROWS_NEXT = 32;
double specFirstBottom(const doc::Element& spec);
inline constexpr double SPEC_TEXT_H = 3.5;
inline constexpr double SPEC_UNDERLINE_GAP = 0.8;
inline constexpr int SPEC_RESERVE_ROWS = 1;

}
