// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_views/primitive_builders.h"
#include "drawing_views/render.h"
#include "drawing_views/standard.h"
#include "drawing_annotate/title_block.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace construe::drawing {

namespace {

struct LineRow {
    double u0, v0, u1, v1;
    Weight w;
};
constexpr Weight K = Weight::Thick, T = Weight::Thin;

constexpr LineRow ANSI_LINES[] = {
    {0, 0, 0, 52, K},       {0, 52, 180, 52, K},    {46, 0, 46, 52, K},     {92, 0, 92, 52, K},
    {0, 37, 46, 37, T},     {0, 22, 46, 22, T},     {0, 10, 46, 10, T},     {28, 0, 28, 10, T},
    {46, 40, 92, 40, T},    {46, 30, 92, 30, T},    {46, 20, 92, 20, T},    {46, 10, 92, 10, T},
    {74, 0, 74, 40, T},     {92, 40, 180, 40, T},   {92, 22, 180, 22, T},   {92, 8, 180, 8, T},
    {104, 8, 104, 22, T},   {124, 8, 124, 22, T},   {168, 8, 168, 22, T},   {120, 0, 120, 8, T},
    {152, 0, 152, 8, T},
};

struct Cell {
    double u0, u1, v0, v1;
    const char* label;
    const char* key;
    double h, fit;
};
constexpr Cell ANSI_CELLS[] = {
    {0, 46, 37, 52, "UNLESS OTHERWISE SPECIFIED:", "dimensionUnits", 2.5, 44},
    {0, 46, 22, 37, "TOLERANCES:", "tolerances", 2.5, 44},
    {0, 46, 10, 22, "MATERIAL", "material", 3.5, 44},
    {0, 28, 0, 10, "FINISH", "finish", 3.5, 26},
    {46, 92, 40, 52, "CONTRACT NO.", "contract", 3.5, 44},
    {46, 74, 30, 40, "DRAWN", "developer", 3.5, 26},
    {74, 92, 30, 40, "DATE", "developerDate", 2.5, 16},
    {46, 74, 20, 30, "CHECKED", "checker", 3.5, 26},
    {74, 92, 20, 30, "DATE", "checkerDate", 2.5, 16},
    {46, 74, 10, 20, "ENGR", "engineer", 3.5, 26},
    {74, 92, 10, 20, "DATE", "engineerDate", 2.5, 16},
    {46, 74, 0, 10, "APPROVED", "approver", 3.5, 26},
    {74, 92, 0, 10, "DATE", "approverDate", 2.5, 16},
    {92, 180, 40, 52, "DESIGN ACTIVITY", "organization", 5, 86},
    {92, 180, 22, 40, "TITLE", "name", 5, 86},
    {92, 104, 8, 22, "SIZE", "size", 5, 10},
    {104, 124, 8, 22, "CAGE CODE", "cageCode", 3.5, 18},
    {124, 168, 8, 22, "DWG NO.", "designation", 5, 42},
    {168, 180, 8, 22, "REV", "revision", 3.5, 10},
    {92, 120, 0, 8, "SCALE", "scale", 3.5, 26},
    {120, 152, 0, 8, "WEIGHT, kg", "mass", 3.5, 30},
    {152, 180, 0, 8, "SHEET", "sheet", 3.5, 26},
};

constexpr double ANSI_CONT_U0 = 92;
constexpr LineRow ANSI_CONT_LINES[] = {
    {92, 0, 92, 22, K},     {92, 22, 180, 22, K},   {92, 8, 180, 8, T},     {104, 8, 104, 22, T},
    {124, 8, 124, 22, T},   {168, 8, 168, 22, T},   {120, 0, 120, 8, T},    {152, 0, 152, 8, T},
};

constexpr double ANSI_APP_W = 70, ANSI_APP_ROW = 7;

struct AnsiZones {
    const char* format;
    int n, m;
};
constexpr AnsiZones ANSI_ZONES[] = {{"ANSI-C", 4, 4}, {"ANSI-D", 8, 4}, {"ANSI-E", 8, 8}};
constexpr const char* ANSI_ZONE_LETTERS = "ABCDEFGHJKLMNPQRSTUVWXYZ";

const AnsiZones* ansiZones(const std::string& format) {
    for (const auto& z : ANSI_ZONES)
        if (format == z.format) return &z;
    return nullptr;
}

}

const std::vector<std::string>& ansiTitleBlockKeys() {
    static const std::vector<std::string> keys = {"dimensionUnits", "tolerances", "finish", "contract", "engineer",
                                                  "engineerDate",   "size",       "cageCode", "nextAssy", "usedOn"};
    return keys;
}

void appendAnsiZones(double W, double H, const FrameMargins& m, const std::string& format, SheetGraphics& g) {
    const AnsiZones* z = ansiZones(format);
    if (!z) return;
    const double xl = m.left, xr = W - m.right, yb = m.bottom, yt = H - m.top;
    const double sx = (xr - xl) / z->n, sy = (yt - yb) / z->m;
    auto mark = [&](const Point2& a, const Point2& b) { g.primitives.push_back(makeLine(a, b, LineType::Solid, T, "frame")); };
    auto text = [&](const Point2& at, const std::string& t) { addFittedText(g, at, t, 3.5, "center middle", 0, 0, "frame"); };
    for (int k = 1; k < z->n; ++k) {
        const double x = xr - k * sx;
        mark(Point2(x, yt), Point2(x, H));
        mark(Point2(x, 0), Point2(x, yb));
    }
    for (int k = 1; k < z->m; ++k) {
        const double y = yb + k * sy;
        mark(Point2(xr, y), Point2(W, y));
        mark(Point2(0, y), Point2(xl, y));
    }
    for (int i = 1; i <= z->n; ++i) {
        const double x = xr - (i - 0.5) * sx;
        text(Point2(x, (yt + H) / 2), std::to_string(i));
        text(Point2(x, yb / 2), std::to_string(i));
    }
    for (int j = 1; j <= z->m; ++j) {
        const double y = yb + (j - 0.5) * sy;
        const std::string l(1, ANSI_ZONE_LETTERS[(j - 1) % 24]);
        text(Point2((xr + W) / 2, y), l);
        text(Point2(xl / 2, y), l);
    }
}

std::optional<std::string> ansiZoneAt(double W, double H, const FrameMargins& m, const std::string& format, const Point2& pt) {
    const AnsiZones* z = ansiZones(format);
    if (!z) return std::nullopt;
    const double xl = m.left, xr = W - m.right, yb = m.bottom, yt = H - m.top;
    if (pt.x() < xl || pt.x() > xr || pt.y() < yb || pt.y() > yt) return std::nullopt;
    const int i = std::clamp(int(std::floor((xr - pt.x()) / ((xr - xl) / z->n))) + 1, 1, z->n);
    const int j = std::clamp(int(std::floor((pt.y() - yb) / ((yt - yb) / z->m))) + 1, 1, z->m);
    return std::string(1, ANSI_ZONE_LETTERS[(j - 1) % 24]) + std::to_string(i);
}

void appendAnsiTitleFrame(double W, double H, const FrameMargins& m, ProjectionMethod method,
                          const std::map<std::string, std::string>& values, SheetGraphics& g, bool first,
                          const std::vector<doc::DocumentChange>& changes) {
    {
        Primitive f;
        f.kind = PrimitiveKind::Polyline;
        f.points = {Point2(m.left, m.bottom), Point2(W - m.right, m.bottom), Point2(W - m.right, H - m.top), Point2(m.left, H - m.top)};
        f.closed = true;
        f.weight = K;
        f.role = "frame";
        g.primitives.push_back(std::move(f));
    }
    const Point2 o(W - m.right - ANSI_BLOCK_W, m.bottom);
    const CalendarDate now = today();
    auto cell = [&](const Cell& c) {
        addFittedText(g, o + Point2(c.u0 + 1, c.v1 - 1), c.label, ISO_LABEL_H, "left top", 0, 0, "titleBlock");
        const auto it = values.find(c.key);
        if (it != values.end())
            addFittedText(g, o + Point2((c.u0 + c.u1) / 2, (c.v0 + c.v1 - 3) / 2),
                          hasDateTemplate(it->second) ? expandDateTemplates(it->second, now) : it->second, c.h, "center middle", 0,
                          c.fit, "titleBlock");
    };
    if (!first) {
        for (const auto& l : ANSI_CONT_LINES)
            g.primitives.push_back(makeLine(o + Point2(l.u0, l.v0), o + Point2(l.u1, l.v1), LineType::Solid, l.w, "titleBlock"));
        for (const auto& c : ANSI_CELLS)
            if (c.u0 >= ANSI_CONT_U0 && c.v1 <= 22) cell(c);
        return;
    }
    for (const auto& l : ANSI_LINES)
        g.primitives.push_back(makeLine(o + Point2(l.u0, l.v0), o + Point2(l.u1, l.v1), LineType::Solid, l.w, "titleBlock"));
    appendProjectionSymbol(o + Point2(37, 5), method, g);
    for (const auto& c : ANSI_CELLS) cell(c);
    static const std::vector<RevisionColumn> cols = {{"ZONE", 15, &doc::DocumentChange::zone},
                                                     {"REV", 12, &doc::DocumentChange::number},
                                                     {"DESCRIPTION", 86, &doc::DocumentChange::description, true},
                                                     {"DATE", 22, &doc::DocumentChange::date},
                                                     {"APPROVED", 35, &doc::DocumentChange::approver}};
    appendRevisionTable(g, W - m.right - 170, H - m.top, true, "REVISIONS", cols, changes);
    auto has = [&](const char* k) {
        const auto it = values.find(k);
        return it != values.end() && !it->second.empty();
    };
    if (has("nextAssy") || has("usedOn")) {
        const double x0 = o.x() - ANSI_APP_W, y0 = o.y(), R = ANSI_APP_ROW, hw = ANSI_APP_W / 2;
        auto line = [&](const Point2& a, const Point2& b, Weight w) { g.primitives.push_back(makeLine(a, b, LineType::Solid, w, "titleBlock")); };
        line(Point2(x0, y0), Point2(x0, y0 + 3 * R), K);
        line(Point2(x0, y0 + 3 * R), Point2(o.x(), y0 + 3 * R), K);
        line(Point2(x0, y0 + 2 * R), Point2(o.x(), y0 + 2 * R), K);
        line(Point2(x0, y0 + R), Point2(o.x(), y0 + R), T);
        line(Point2(x0 + hw, y0), Point2(x0 + hw, y0 + 2 * R), K);
        addFittedText(g, Point2(x0 + hw, y0 + 2.5 * R), "APPLICATION", 2.5, "center middle", 0, ANSI_APP_W - 1, "titleBlock");
        addFittedText(g, Point2(x0 + hw / 2, y0 + 1.5 * R), "NEXT ASSY", 2.5, "center middle", 0, hw - 1, "titleBlock");
        addFittedText(g, Point2(x0 + 1.5 * hw, y0 + 1.5 * R), "USED ON", 2.5, "center middle", 0, hw - 1, "titleBlock");
        for (const auto& [k, cx] : {std::pair<const char*, double>{"nextAssy", x0 + hw / 2}, {"usedOn", x0 + 1.5 * hw}})
            if (has(k)) addFittedText(g, Point2(cx, y0 + 0.5 * R), values.at(k), 2.5, "center middle", 0, hw - 2, "titleBlock");
    }
}

}
