// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_annotate/parts_list_std.h"

#include "drawing_views/primitive_builders.h"
#include "drawing_views/render.h"
#include "drawing_views/standard.h"

namespace construe::drawing {

PartsListStyle partsListStyle(const doc::Element& drawing) {
    switch (drawingKind(drawing)) {
        case DrawingKind::Iso:
        case DrawingKind::Gb: return PartsListStyle::Iso7573;
        case DrawingKind::Ansi: return PartsListStyle::Asme;
        case DrawingKind::Gost: break;
    }
    return PartsListStyle::Gost;
}

std::vector<StdPartsListRow> stdPartsListRows(const SpecContent& c) {
    std::vector<StdPartsListRow> rows;
    for (const auto& it : c.items) {
        if (it.section == "documentation") continue;
        StdPartsListRow r;
        r.reference = it.position;
        r.quantity = it.quantity;
        r.note = it.note;
        if (!it.designation.empty()) r.number = it.designation, r.name = it.name;
        else r.data = it.name;
        rows.push_back(std::move(r));
    }
    return rows;
}

const std::vector<StdPartsListColumn>& stdPartsListColumns(PartsListStyle s) {
    static const std::vector<StdPartsListColumn> iso = {{"Part ref.", 12}, {"Qty", 10}, {"Part number", 38},
                                                        {"Part name", 50}, {"Technical data, designation", 55}, {"Remarks", 15}};
    static const std::vector<StdPartsListColumn> asme = {{"FIND NO.", 12}, {"QTY REQD", 12}, {"CAGE CODE", 16},
                                                         {"PART OR IDENTIFYING NO.", 40}, {"NOMENCLATURE OR DESCRIPTION", 70},
                                                         {"NOTES", 30}};
    return s == PartsListStyle::Asme ? asme : iso;
}

SheetSize stdPartsListSize(const SpecContent& c, PartsListStyle s) {
    double w = 0;
    for (const auto& col : stdPartsListColumns(s)) w += col.width;
    return {w, STD_PARTS_HEADER_H + STD_PARTS_ROW_H * double(stdPartsListRows(c).size())};
}

void appendStdPartsListTable(const SpecContent& c, PartsListStyle s, const Point2& topLeft, const std::string& role, SheetGraphics& g,
                             bool headerOnTop) {
    const auto& cols = stdPartsListColumns(s);
    const auto rows = stdPartsListRows(c);
    const SheetSize sz = stdPartsListSize(c, s);
    const double x0 = topLeft.x(), top = topLeft.y(), bottom = top - sz.height;
    const double hb = headerOnTop ? top - STD_PARTS_HEADER_H : bottom;
    const double headerTop = hb + STD_PARTS_HEADER_H;
    const double dir = headerOnTop ? -1 : 1;
    auto rowCenter = [&](size_t i) { return headerOnTop ? hb - STD_PARTS_ROW_H * (double(i) + 0.5) : headerTop + STD_PARTS_ROW_H * (double(i) + 0.5); };
    std::vector<double> lefts;
    double x = x0;
    for (const auto& col : cols) lefts.push_back(x), x += col.width;
    const double right = x;
    auto line = [&](const Point2& a, const Point2& b, Weight w) { g.primitives.push_back(makeLine(a, b, LineType::Solid, w, role)); };
    line(Point2(x0, top), Point2(right, top), Weight::Thick);
    line(Point2(x0, bottom), Point2(right, bottom), Weight::Thick);
    line(Point2(x0, bottom), Point2(x0, top), Weight::Thick);
    line(Point2(right, bottom), Point2(right, top), Weight::Thick);
    for (size_t k = 1; k < lefts.size(); ++k) line(Point2(lefts[k], bottom), Point2(lefts[k], top), Weight::Thick);
    if (headerOnTop) {
        if (!rows.empty()) line(Point2(x0, hb), Point2(right, hb), Weight::Thick);
    } else {
        line(Point2(x0, headerTop), Point2(right, headerTop), Weight::Thick);
    }
    const double rowsStart = headerOnTop ? hb : headerTop;
    for (size_t k = 1; k < rows.size(); ++k) {
        const double y = rowsStart + dir * STD_PARTS_ROW_H * double(k);
        line(Point2(x0, y), Point2(right, y), Weight::Thin);
    }
    for (size_t k = 0; k < cols.size(); ++k)
        addFittedText(g, Point2(lefts[k] + cols[k].width / 2, hb + STD_PARTS_HEADER_H / 2), cols[k].caption, ISO_LABEL_H,
                      "center middle", 0, cols[k].width - 1, role);
    for (size_t i = 0; i < rows.size(); ++i) {
        const StdPartsListRow& r = rows[i];
        const double yc = rowCenter(i);
        const bool asme = s == PartsListStyle::Asme;
        const std::string cells[] = {r.reference, r.quantity, asme ? std::string() : r.number, asme ? r.number : r.name,
                                     asme ? (r.name.empty() ? r.data : r.name) : r.data, r.note};
        for (size_t k = 0; k < cols.size(); ++k) {
            const bool center = k < 2;
            const Point2 at = center ? Point2(lefts[k] + cols[k].width / 2, yc) : Point2(lefts[k] + 1, yc);
            addFittedText(g, at, cells[k], STD_PARTS_TEXT_H, center ? "center middle" : "left middle", 0, cols[k].width - 2, role);
        }
    }
}

}
