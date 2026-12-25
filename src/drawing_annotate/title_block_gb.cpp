// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_views/primitive_builders.h"
#include "drawing_views/render.h"
#include "drawing_views/standard.h"
#include "drawing_annotate/title_block.h"

#include <utility>

namespace construe::drawing {

namespace {

struct LineRow {
    double u0, v0, u1, v1;
    Weight w;
};
constexpr Weight K = Weight::Thick, T = Weight::Thin;

constexpr LineRow GB_LINES[] = {
    {0, 0, 0, 56, K},      {0, 56, 180, 56, K},   {80, 0, 80, 56, K},    {130, 0, 130, 56, K},
    {0, 28, 130, 28, K},   {0, 35, 80, 35, T},    {0, 42, 80, 42, T},    {0, 49, 80, 49, T},
    {10, 28, 10, 56, T},   {20, 28, 20, 56, T},   {36, 28, 36, 56, T},   {52, 28, 52, 56, T},
    {64, 28, 64, 56, T},   {0, 7, 80, 7, T},      {0, 14, 80, 14, T},    {0, 21, 80, 21, T},
    {12, 0, 12, 28, T},    {24, 0, 24, 28, T},    {40, 0, 40, 28, T},    {52, 0, 52, 28, T},
    {64, 0, 64, 28, T},    {80, 18, 130, 18, K},  {80, 9, 130, 9, K},    {106, 9, 106, 28, K},
    {118, 9, 118, 28, K},  {86.5, 9, 86.5, 18, T}, {93, 9, 93, 18, T},   {99.5, 9, 99.5, 18, T},
    {130, 39, 180, 39, K}, {130, 21, 180, 21, K}, {130, 9, 180, 9, T},
};

struct Caption {
    double u0, u1, v0, v1;
    const char* text;
};
constexpr Caption GB_CAPTIONS[] = {
    {0, 10, 28, 35, "Mark"},       {10, 20, 28, 35, "Qty"},      {20, 36, 28, 35, "Zone"},
    {36, 52, 28, 35, "Change No."}, {52, 64, 28, 35, "Sign."},    {64, 80, 28, 35, "Date"},
    {0, 12, 21, 28, "Designed"},   {40, 52, 21, 28, "Standard."}, {0, 12, 7, 14, "Checked"},
    {0, 12, 0, 7, "Process"},      {40, 52, 0, 7, "Approved"},   {80, 106, 18, 28, "Stage"},
    {106, 118, 18, 28, "Weight"},  {118, 130, 18, 28, "Scale"},
};
constexpr double GB_CAPTION_H = 2.5;

struct Cell {
    double u0, u1, v0, v1;
    const char* key;
    double h, fit;
};
constexpr Cell GB_CELLS[] = {
    {12, 24, 21, 28, "developer", 2.5, 11},     {24, 40, 21, 28, "developerDate", 2.5, 15},
    {52, 64, 21, 28, "normControl", 2.5, 11},   {64, 80, 21, 28, "normControlDate", 2.5, 15},
    {12, 24, 7, 14, "checker", 2.5, 11},        {24, 40, 7, 14, "checkerDate", 2.5, 15},
    {12, 24, 0, 7, "process", 2.5, 11},         {24, 40, 0, 7, "processDate", 2.5, 15},
    {52, 64, 0, 7, "approver", 2.5, 11},        {64, 80, 0, 7, "approverDate", 2.5, 15},
    {80, 130, 28, 56, "material", 5, 48},       {80, 86.5, 9, 18, "letter1", 3.5, 5.5},
    {86.5, 93, 9, 18, "letter2", 3.5, 5.5},     {93, 99.5, 9, 18, "letter3", 3.5, 5.5},
    {99.5, 106, 9, 18, "letter4", 3.5, 5.5},    {106, 118, 9, 18, "mass", 3.5, 11},
    {118, 130, 9, 18, "scale", 3.5, 11},        {130, 180, 39, 56, "organization", 5, 48},
    {130, 180, 21, 39, "name", 7, 48},          {130, 180, 9, 21, "designation", 5, 48},
};

constexpr size_t GB_CHANGE_ROWS = 3;

}

const std::vector<std::string>& gbTitleBlockKeys() {
    static const std::vector<std::string> keys = {"process", "processDate", "letter4"};
    return keys;
}

void appendGbTitleFrame(double W, double H, const FrameMargins& m, ProjectionMethod method,
                        const std::map<std::string, std::string>& values, SheetGraphics& g,
                        const std::vector<doc::DocumentChange>& changes) {
    {
        Primitive f;
        f.kind = PrimitiveKind::Polyline;
        f.points = {Point2(m.left, m.bottom), Point2(W - m.right, m.bottom), Point2(W - m.right, H - m.top), Point2(m.left, H - m.top)};
        f.closed = true;
        f.weight = K;
        f.role = "frame";
        g.primitives.push_back(std::move(f));
        const double over = ISO_CENTRING_OVERSHOOT_MM;
        auto mark = [&](const Point2& a, const Point2& b) { g.primitives.push_back(makeLine(a, b, LineType::Solid, K, "frame")); };
        mark(Point2(0, H / 2), Point2(m.left + over, H / 2));
        mark(Point2(W, H / 2), Point2(W - m.right - over, H / 2));
        mark(Point2(W / 2, H), Point2(W / 2, H - m.top - over));
        mark(Point2(W / 2, 0), Point2(W / 2, W / 2 < W - m.right - GB_BLOCK_W ? m.bottom + over : m.bottom));
    }
    const Point2 o(W - m.right - GB_BLOCK_W, m.bottom);
    for (const auto& l : GB_LINES)
        g.primitives.push_back(makeLine(o + Point2(l.u0, l.v0), o + Point2(l.u1, l.v1), LineType::Solid, l.w, "titleBlock"));
    appendProjectionSymbol(o + Point2(155, 4.5), method, g);
    for (const auto& c : GB_CAPTIONS)
        addFittedText(g, o + Point2((c.u0 + c.u1) / 2, (c.v0 + c.v1) / 2), c.text, GB_CAPTION_H, "center middle", 0, c.u1 - c.u0 - 1,
                      "titleBlock");
    const CalendarDate now = today();
    auto value = [&](const char* key) {
        const auto it = values.find(key);
        if (it == values.end()) return std::string();
        return hasDateTemplate(it->second) ? expandDateTemplates(it->second, now) : it->second;
    };
    for (const auto& c : GB_CELLS)
        addFittedText(g, o + Point2((c.u0 + c.u1) / 2, (c.v0 + c.v1) / 2), value(c.key), c.h, "center middle", 0, c.fit, "titleBlock");
    struct ChangeCol {
        double u0, u1;
        std::string doc::DocumentChange::*field;
    };
    static const ChangeCol changeCols[] = {{0, 10, &doc::DocumentChange::number},   {10, 20, &doc::DocumentChange::changed},
                                           {20, 36, &doc::DocumentChange::zone},    {36, 52, &doc::DocumentChange::document},
                                           {52, 64, &doc::DocumentChange::approver}, {64, 80, &doc::DocumentChange::date}};
    const size_t from = changes.size() > GB_CHANGE_ROWS ? changes.size() - GB_CHANGE_ROWS : 0;
    for (size_t k = from; k < changes.size(); ++k) {
        const double vc = 35 + 7 * double(k - from) + 3.5;
        for (const auto& col : changeCols)
            if (const std::string& t = changes[k].*(col.field); !t.empty())
                addFittedText(g, o + Point2((col.u0 + col.u1) / 2, vc), t, GB_CAPTION_H, "center middle", 0, col.u1 - col.u0 - 1, "titleBlock");
    }
    const std::string sheet = value("sheet"), sheets = value("sheets");
    if (!sheet.empty() || !sheets.empty())
        addFittedText(g, o + Point2(105, 4.5), "Sheet " + sheet + " of " + sheets, 3.5, "center middle", 0, 48, "titleBlock");
}

}
