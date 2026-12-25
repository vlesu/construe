// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_views/render.h"
#include "drawing_views/primitive_builders.h"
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

constexpr LineRow ISO_LINES[] = {
    {0, 0, 0, 36, K},    {0, 36, 180, 36, K}, {0, 27, 180, 27, T}, {0, 9, 180, 9, T},   {45, 18, 180, 18, T},
    {45, 0, 45, 36, T},  {90, 0, 90, 36, T},  {135, 27, 135, 36, T}, {20, 0, 20, 9, T}, {72, 0, 72, 9, T},
    {155, 9, 155, 18, T}, {130, 0, 130, 9, T}, {150, 0, 150, 9, T},
};

struct Cell {
    double u0, u1, v0, v1;
    const char* label;
    const char* key;
    double h, fit;
};
constexpr Cell ISO_CELLS[] = {
    {0, 45, 27, 36, "Responsible dept.", "department", 3.5, 43},
    {45, 90, 27, 36, "Technical reference", "technicalReference", 3.5, 43},
    {90, 135, 27, 36, "Document type", "documentType", 3.5, 43},
    {135, 180, 27, 36, "Document status", "documentStatus", 3.5, 43},
    {0, 45, 9, 27, "Legal owner", "organization", 5, 43},
    {45, 90, 18, 27, "Created by", "developer", 3.5, 43},
    {45, 90, 9, 18, "Approved by", "approver", 3.5, 43},
    {90, 180, 18, 27, "Title", "name", 5, 88},
    {90, 155, 9, 18, "Identification number", "designation", 5, 63},
    {155, 180, 9, 18, "Rev.", "revision", 3.5, 23},
    {0, 20, 0, 9, "Scale", "scale", 3.5, 18},
    {45, 72, 0, 9, "Material", "material", 3.5, 25},
    {72, 90, 0, 9, "Mass, kg", "mass", 3.5, 16},
    {90, 130, 0, 9, "Date of issue", "issueDate", 3.5, 38},
    {130, 150, 0, 9, "Lang.", "language", 3.5, 18},
    {150, 180, 0, 9, "Sheet", "sheet", 3.5, 28},
};

constexpr double REVISION_ROW_H = 7, REVISION_TEXT_H = 2.5;

constexpr double ISO_SHORT_W = 90, ISO_SHORT_H = 9;
constexpr LineRow ISO_SHORT_LINES[] = {{0, 0, 0, 9, K}, {0, 9, 90, 9, K}, {60, 0, 60, 9, T}};
constexpr Cell ISO_SHORT_CELLS[] = {
    {0, 60, 0, 9, "Identification number", "designation", 5, 58},
    {60, 90, 0, 9, "Sheet", "sheet", 3.5, 28},
};

constexpr double ISO_ZONE_MM = 50;
constexpr double ISO_ZONE_TEXT_MM = 3.5;
constexpr const char* ISO_ZONE_LETTERS = "ABCDEFGHJKLMNPQRSTUVWXYZ";

int isoZoneCount(double L) { return 2 * std::max(1, int(std::floor(L / 100 + 0.5))); }

std::string isoZoneLetter(int j) { return std::string(1, ISO_ZONE_LETTERS[(j - 1) % 24]); }

std::vector<double> isoZoneBounds(double lo, double hi, double mid, int n) {
    std::vector<double> b(size_t(n) + 1);
    b.front() = lo;
    b.back() = hi;
    for (int t = 1; t < n; ++t) b[size_t(t)] = mid + (t - n / 2) * ISO_ZONE_MM;
    return b;
}

Primitive line(const Point2& a, const Point2& b, Weight w, const char* role, LineType lt = LineType::Solid) {
    return makeLine(a, b, lt, w, role);
}

void addText(SheetGraphics& g, const Point2& pos, const std::string& text, double h, const char* align, double fit) {
    addFittedText(g, pos, text, h, align, 0, fit, "titleBlock");
}

}

void appendProjectionSymbol(const Point2& c, ProjectionMethod m, SheetGraphics& g) {
    const double h = PROJECTION_SYMBOL_H;
    const double x0 = c.x() - 2.5 * h;
    const double t0 = m == ProjectionMethod::First ? x0 : x0 + 3 * h;
    const Point2 cc(m == ProjectionMethod::First ? x0 + 4 * h : x0 + h, c.y());
    Primitive trap;
    trap.kind = PrimitiveKind::Polyline;
    trap.points = {Point2(t0, c.y() - h / 2), Point2(t0 + 2 * h, c.y() - h), Point2(t0 + 2 * h, c.y() + h), Point2(t0, c.y() + h / 2)};
    trap.closed = true;
    trap.role = "titleBlock";
    g.primitives.push_back(std::move(trap));
    for (double r : {h, h / 2}) {
        Primitive ci;
        ci.kind = PrimitiveKind::Circle;
        ci.center = cc;
        ci.radius = r;
        ci.role = "titleBlock";
        g.primitives.push_back(std::move(ci));
    }
    g.primitives.push_back(line(Point2(x0 - 1, c.y()), Point2(x0 + 5 * h + 1, c.y()), T, "titleBlock", LineType::DashDot));
    g.primitives.push_back(line(Point2(cc.x(), c.y() - h - 1), Point2(cc.x(), c.y() + h + 1), T, "titleBlock", LineType::DashDot));
}

const std::vector<std::string>& isoTitleBlockKeys() {
    static const std::vector<std::string> keys = {"department", "technicalReference", "documentType", "documentStatus",
                                                  "revision",   "issueDate",          "language"};
    return keys;
}

void appendIsoTitleFrame(double W, double H, ProjectionMethod method, const std::map<std::string, std::string>& values,
                         SheetGraphics& g, bool first, bool symbol, const std::vector<doc::DocumentChange>& changes) {
    {
        Primitive f;
        f.kind = PrimitiveKind::Polyline;
        f.points = {Point2(ISO_FIELD_LEFT, ISO_FIELD), Point2(W - ISO_FIELD, ISO_FIELD), Point2(W - ISO_FIELD, H - ISO_FIELD),
                    Point2(ISO_FIELD_LEFT, H - ISO_FIELD)};
        f.closed = true;
        f.weight = K;
        f.role = "frame";
        g.primitives.push_back(std::move(f));
        const double over = ISO_CENTRING_OVERSHOOT_MM;
        g.primitives.push_back(line(Point2(0, H / 2), Point2(ISO_FIELD_LEFT + over, H / 2), K, "frame"));
        g.primitives.push_back(line(Point2(W, H / 2), Point2(W - ISO_FIELD - over, H / 2), K, "frame"));
        g.primitives.push_back(line(Point2(W / 2, H), Point2(W / 2, H - ISO_FIELD - over), K, "frame"));
        const double y1 = W / 2 < W - ISO_FIELD - ISO_BLOCK_W ? ISO_FIELD + over : ISO_FIELD;
        g.primitives.push_back(line(Point2(W / 2, 0), Point2(W / 2, y1), K, "frame"));
    }
    const CalendarDate now = today();
    auto fields = [&](const Point2& o, const auto& cells) {
        for (const auto& c : cells) {
            addText(g, o + Point2(c.u0 + 1, c.v1 - 1), c.label, ISO_LABEL_H, "left top", 0);
            const auto it = values.find(c.key);
            if (it != values.end())
                addText(g, o + Point2((c.u0 + c.u1) / 2, (c.v0 + c.v1 - 3) / 2),
                        hasDateTemplate(it->second) ? expandDateTemplates(it->second, now) : it->second, c.h, "center middle", c.fit);
        }
    };
    if (!first) {
        const Point2 o(W - ISO_FIELD - ISO_SHORT_W, ISO_FIELD);
        for (const auto& l : ISO_SHORT_LINES) g.primitives.push_back(line(o + Point2(l.u0, l.v0), o + Point2(l.u1, l.v1), l.w, "titleBlock"));
        fields(o, ISO_SHORT_CELLS);
        return;
    }
    const Point2 o(W - ISO_FIELD - ISO_BLOCK_W, ISO_FIELD);
    for (const auto& l : ISO_LINES) g.primitives.push_back(line(o + Point2(l.u0, l.v0), o + Point2(l.u1, l.v1), l.w, "titleBlock"));
    if (symbol) appendProjectionSymbol(o + Point2(32.5, 4.5), method, g);
    fields(o, ISO_CELLS);
    static const std::vector<RevisionColumn> cols = {{"Rev.", 15, &doc::DocumentChange::number},
                                                     {"Description", 105, &doc::DocumentChange::description, true},
                                                     {"Date", 30, &doc::DocumentChange::date},
                                                     {"Approved", 30, &doc::DocumentChange::approver}};
    appendRevisionTable(g, o.x(), o.y() + ISO_BLOCK_H, false, nullptr, cols, changes);
}

void appendRevisionTable(SheetGraphics& g, double x, double y, bool down, const char* title, const std::vector<RevisionColumn>& cols,
                         const std::vector<doc::DocumentChange>& changes) {
    if (changes.empty()) return;
    constexpr double ROW = REVISION_ROW_H, TH = REVISION_TEXT_H;
    double w = 0;
    for (const auto& c : cols) w += c.width;
    const int rows = int(changes.size()) + 1 + (title && down ? 1 : 0);
    const double y0 = down ? y - ROW * rows : y, y1 = down ? y : y + ROW * rows;
    auto line = [&](const Point2& a, const Point2& b, Weight wt) { g.primitives.push_back(makeLine(a, b, LineType::Solid, wt, "titleBlock")); };
    line(Point2(x, y0), Point2(x + w, y0), K);
    line(Point2(x, y1), Point2(x + w, y1), K);
    line(Point2(x, y0), Point2(x, y1), K);
    line(Point2(x + w, y0), Point2(x + w, y1), K);
    auto rowBottom = [&](int k) { return down ? y - ROW * double(k + 1 + (title ? 1 : 0)) : y + ROW * double(k); };
    if (title && down) {
        line(Point2(x, y - ROW), Point2(x + w, y - ROW), K);
        addFittedText(g, Point2(x + w / 2, y - ROW / 2), title, TH, "center middle", 0, w - 1, "titleBlock");
    }
    const double capBottom = rowBottom(0), capTop = capBottom + ROW;
    line(Point2(x, down ? capBottom : capTop), Point2(x + w, down ? capBottom : capTop), K);
    for (int k = 1; k < int(changes.size()); ++k) {
        const double yy = down ? rowBottom(k) : rowBottom(k) + ROW;
        line(Point2(x, yy), Point2(x + w, yy), T);
    }
    double cx = x;
    for (size_t i = 0; i < cols.size(); ++i) {
        if (i > 0) line(Point2(cx, capBottom - (down ? ROW * double(changes.size()) : 0)), Point2(cx, down ? capTop : y1), K);
        addFittedText(g, Point2(cx + cols[i].width / 2, capBottom + ROW / 2), cols[i].caption, TH, "center middle", 0, cols[i].width - 1, "titleBlock");
        for (size_t k = 0; k < changes.size(); ++k) {
            const std::string& v = changes[k].*(cols[i].field);
            if (v.empty()) continue;
            const double yc = rowBottom(int(k) + 1) + ROW / 2;
            addFittedText(g, cols[i].left ? Point2(cx + 1, yc) : Point2(cx + cols[i].width / 2, yc), v, TH, cols[i].left ? "left middle" : "center middle",
                          0, cols[i].width - 2, "titleBlock");
        }
        cx += cols[i].width;
    }
}

void appendIsoZones(double W, double H, bool a4, SheetGraphics& g) {
    const double L = ISO_FIELD_LEFT, F = ISO_FIELD, xr = W - F, yt = H - F;
    const int n = isoZoneCount(W), m = isoZoneCount(H);
    const auto bx = isoZoneBounds(L, xr, W / 2, n);
    const auto by = isoZoneBounds(F, yt, H / 2, m);
    auto mark = [&](const Point2& a, const Point2& b) { g.primitives.push_back(line(a, b, T, "frame")); };
    auto text = [&](const Point2& at, const std::string& s) { addFittedText(g, at, s, ISO_ZONE_TEXT_MM, "center middle", 0, 0, "frame"); };
    for (int t = 1; t < n; ++t) {
        if (t == n / 2) continue;
        mark(Point2(bx[size_t(t)], yt), Point2(bx[size_t(t)], H));
        if (!a4) mark(Point2(bx[size_t(t)], 0), Point2(bx[size_t(t)], F));
    }
    for (int t = 1; t < m; ++t) {
        if (t == m / 2) continue;
        mark(Point2(xr, by[size_t(t)]), Point2(W, by[size_t(t)]));
        if (!a4) mark(Point2(0, by[size_t(t)]), Point2(L, by[size_t(t)]));
    }
    for (int i = 1; i <= n; ++i) {
        const double x = (bx[size_t(i - 1)] + bx[size_t(i)]) / 2;
        text(Point2(x, H - F / 2), std::to_string(i));
        if (!a4) text(Point2(x, F / 2), std::to_string(i));
    }
    for (int j = 1; j <= m; ++j) {
        const double y = (by[size_t(m - j)] + by[size_t(m - j + 1)]) / 2;
        text(Point2(W - F / 2, y), isoZoneLetter(j));
        if (!a4) text(Point2(L / 2, y), isoZoneLetter(j));
    }
}

std::optional<std::string> isoZoneAt(double W, double H, const Point2& pt) {
    const double L = ISO_FIELD_LEFT, F = ISO_FIELD;
    if (pt.x() < L || pt.x() > W - F || pt.y() < F || pt.y() > H - F) return std::nullopt;
    const int n = isoZoneCount(W), m = isoZoneCount(H);
    const int i = std::clamp(int(std::floor((pt.x() - W / 2) / ISO_ZONE_MM)) + n / 2 + 1, 1, n);
    const int j = std::clamp(int(std::floor((H / 2 - pt.y()) / ISO_ZONE_MM)) + m / 2 + 1, 1, m);
    return isoZoneLetter(j) + std::to_string(i);
}

}
