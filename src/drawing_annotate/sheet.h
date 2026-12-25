// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "drawing_annotate/compose.h"
#include "drawing_annotate/cut_sheet.h"
#include "drawing_annotate/dimensioning.h"
#include "drawing_annotate/frame.h"
#include "drawing_annotate/specs.h"
#include "drawing_annotate/tables.h"
#include "drawing_annotate/view_objects.h"
#include "drawing_annotate/welding.h"
#include "drawing_views/sheet_views.h"

#include "font/font.h"

#include <optional>
#include <string>
#include <vector>

namespace construe::drawing {

void appendFrame(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet, const ModelProvider& models,
                 SheetGraphics& out);

void appendAnnotations(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet, const ModelProvider& models,
                       SheetGraphics& out);
void appendDimensionRoughness(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet, const ModelProvider& models,
                              SheetGraphics& out);
void appendGeneralTolerances(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet, const ModelProvider& models,
                             SheetGraphics& out);
std::string referenceDimensionsNote(int references, bool allReference);
inline constexpr double DIM_NUMBER_CLEAR_MM = 0.5;
void breakUnderDimensionNumbers(SheetGraphics& g);
void appendConstructions(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet, const ModelProvider& models,
                         SheetGraphics& out);
void appendDimensions(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet, const ModelProvider& models,
                      SheetGraphics& out);

void appendTexts(const doc::Sheet& sheet, SheetGraphics& out, const ModelProvider* models = nullptr);
std::vector<std::string> sheetTextLines(const std::string& text);
std::string sheetTextFont(const doc::SheetText& t);
font::LayoutOptions sheetTextOptions(const doc::SheetText& t);
struct SheetTextLine {
    std::string text;
    std::vector<font::StyleSpan> styles;
    std::string align = "left";
};
std::vector<SheetTextLine> sheetTextLayoutLines(const doc::SheetText& t);
inline constexpr double SHEET_TEXT_LINE_STEP = 1.7;

void appendTables(const doc::Element& drawing, const doc::Sheet& sheet, const ModelProvider& models, SheetGraphics& out,
                  const doc::Document* d = nullptr);
void appendTables(const doc::Element& drawing, const doc::Sheet& sheet, SheetGraphics& out);
doc::SheetTable builtTable(const doc::Element& drawing, const doc::Sheet& sheet, const doc::SheetTable& t, const ModelProvider& models,
                           const doc::Document* d = nullptr);
struct WeldListRow {
    std::string name, label;
    double length = 0;
    std::optional<double> mass;
};
std::vector<WeldListRow> weldListRows(const doc::Document& d, const std::string& file, const std::string& element, const ModelProvider& models);
std::optional<std::string> weldMassNote(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet, const ModelProvider& models);
inline constexpr int WELD_TABLE_DECIMALS = 1;
inline constexpr int WELD_TABLE_MASS_DECIMALS = 3;
inline constexpr double TABLE_CELL_PAD_MM = 1;
inline constexpr int BEND_TABLE_DECIMALS = 2;
inline constexpr double BEND_LABEL_GAP_MM = 1;
inline constexpr double BEND_VIEW_PARALLEL_TOL = 1e-6;
inline constexpr int HOLE_TABLE_DECIMALS = 2;
inline constexpr double HOLE_LABEL_GAP_MM = 1;
inline constexpr double HOLE_VIEW_PARALLEL_TOL = 1e-6;
inline constexpr double HOLE_COAXIAL_TOL_MM = 1e-6;
inline constexpr int CUT_TABLE_MASS_DECIMALS = 2;
inline constexpr int CONSTRUCTION_BIND_DEPTH = 8;
inline constexpr size_t FLAT_VIEW_CACHE = 16;

}
