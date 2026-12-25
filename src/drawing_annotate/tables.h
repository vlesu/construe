// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "base_error/error.h"
#include "base_json/json.h"
#include "base_geom/math.h"
#include "doc/types.h"
#include "drawing_views/build.h"
#include "drawing_annotate/drawing_annotate_export.h"
#include "drawing_views/graphics.h"

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace construe::drawing {
namespace contract {

inline constexpr double SHEET_TABLE_DEFAULT_HEIGHT_MM = 3.5;
inline constexpr double SHEET_TABLE_DEFAULT_COLUMN_MM = 30;
inline constexpr double SHEET_TABLE_DEFAULT_ROW_MM = 8;
inline constexpr std::array<double, 5> BEND_TABLE_COLUMNS_MM{15, 30, 20, 20, 45};
inline constexpr std::array<double, 7> CUT_TABLE_COLUMNS_MM{12, 60, 20, 25, 12, 25, 20};
inline constexpr int CUT_TABLE_DECIMALS = 1;
inline constexpr std::array<double, 5> WELD_TABLE_COLUMNS_MM{10, 30, 70, 25, 25};
inline constexpr std::array<double, 6> HOLE_TABLE_COLUMNS_MM{15, 20, 20, 25, 25, 25};

struct SheetTableGrid {
    std::vector<double> xs, ys;
};
CONSTRUE_DRAWING_ANNOTATE_API SheetTableGrid sheetTableGrid(const doc::Sheet& sheet, const doc::SheetTable& t);
struct SheetTableArea {
    int row = 0, col = 0, rowSpan = 1, colSpan = 1;
    int cell = -1;
};
CONSTRUE_DRAWING_ANNOTATE_API std::vector<SheetTableArea> sheetTableAreas(const doc::SheetTable& t);
CONSTRUE_DRAWING_ANNOTATE_API std::optional<SheetTableArea> sheetTableCellAt(const SheetTableGrid& g, const doc::SheetTable& t, const Point2& at);
CONSTRUE_DRAWING_ANNOTATE_API Result<doc::SheetTable> editTable(const doc::SheetTable& t, const Json& op);
CONSTRUE_DRAWING_ANNOTATE_API std::vector<std::vector<std::string>> cutTableTexts(const doc::Document& d, const doc::Element& drawing,
                                                                         const doc::SheetTable& t, const ModelProvider& models);
struct HoleTableRow {
    std::string label;
    Point2 at{0, 0};
    double x = 0, y = 0, diameter = 0;
    std::optional<double> depth;
    std::string thread;
};
struct HoleTableData {
    std::vector<HoleTableRow> rows;
    bool originLost = false;
};
CONSTRUE_DRAWING_ANNOTATE_API HoleTableData holeTableData(const doc::Sheet& sheet, const doc::SheetTable& t, const ModelProvider& models,
                                                          const SheetGraphics* built = nullptr);
CONSTRUE_DRAWING_ANNOTATE_API std::vector<std::vector<std::string>> holeTableTexts(const doc::Element& drawing, const HoleTableData& h);
CONSTRUE_DRAWING_ANNOTATE_API std::string csvText(const std::vector<std::vector<std::string>>& rows);

inline constexpr double SHEET_TEXT_DEFAULT_MM = 5;
inline constexpr double SHEET_TEXT_FRAME_TOP = 1.35;
CONSTRUE_DRAWING_ANNOTATE_API std::optional<std::array<Point2, 4>> sheetTextFrame(const doc::SheetText& t, size_t lineCount);
inline constexpr double SHEET_TEXT_BOX_PAD = 0.35;
CONSTRUE_DRAWING_ANNOTATE_API Point2 sheetTextOrigin(const doc::SheetText& t);
CONSTRUE_DRAWING_ANNOTATE_API Point2 sheetTextPositionFor(const doc::SheetText& t, const Point2& origin);

struct SheetBox {
    double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
    bool empty() const { return x1 < x0; }
};
struct SheetRoom {
    enum class Owner { View, Fixed, Dimension, Mark, Other };
    struct Taken {
        Owner owner = Owner::Other;
        std::string view;
        SheetBox box;
    };
    SheetBox field;
    std::vector<Taken> taken;
};
CONSTRUE_DRAWING_ANNOTATE_API SheetRoom sheetRoomOf(const doc::Element& drawing, const doc::Sheet& sheet, const SheetGraphics& g);

}
using namespace contract;
}
