// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "drawing_annotate/specification.h"

#include <string>
#include <vector>

namespace construe::drawing {

enum class PartsListStyle { Gost, Iso7573, Asme };
PartsListStyle partsListStyle(const doc::Element& drawing);

struct StdPartsListRow {
    std::string reference, quantity, number, name, data, note;
};
std::vector<StdPartsListRow> stdPartsListRows(const SpecContent& c);

struct StdPartsListColumn {
    const char* caption;
    double width;
};
const std::vector<StdPartsListColumn>& stdPartsListColumns(PartsListStyle s);
SheetSize stdPartsListSize(const SpecContent& c, PartsListStyle s);
void appendStdPartsListTable(const SpecContent& c, PartsListStyle s, const Point2& topLeft, const std::string& role, SheetGraphics& g,
                             bool headerOnTop = false);

inline constexpr double STD_PARTS_HEADER_H = 8, STD_PARTS_ROW_H = 7, STD_PARTS_TEXT_H = 2.5;

}
