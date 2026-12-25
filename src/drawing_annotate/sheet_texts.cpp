// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_annotate/sheet.h"
#include "base_geom/constants.h"
#include "drawing_views/primitive_builders.h"
#include "drawing_views/render.h"
#include "drawing_views/standard.h"
#include "doc/model.h"
#include "drawing_annotate/sheet_marks.h"
#include "drawing_annotate/sheet_parts.h"

#include <algorithm>
#include <cmath>
#include <optional>

namespace construe::drawing {

namespace {

std::vector<std::string> codePoints(const std::string& s) {
    std::vector<std::string> out;
    for (size_t i = 0; i < s.size();) {
        const auto c = static_cast<unsigned char>(s[i]);
        const size_t n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 1;
        out.push_back(s.substr(i, n));
        i += n;
    }
    return out;
}

SheetTextLine makeLine(const std::vector<std::string>& cps, const std::vector<int>& idx, size_t from, size_t to,
                       const std::vector<font::StyleSpan>& spans) {
    SheetTextLine l;
    for (size_t k = from; k < to; ++k) {
        l.text += cps[size_t(idx[k])];
        bool b = false, it = false, un = false;
        for (const auto& sp : spans)
            if (idx[k] >= sp.from && idx[k] < sp.to) b |= sp.bold, it |= sp.italic, un |= sp.underline;
        if (!(b || it || un)) continue;
        const int pos = int(k - from);
        if (!l.styles.empty()) {
            auto& last = l.styles.back();
            if (last.to == pos && last.bold == b && last.italic == it && last.underline == un) {
                last.to = pos + 1;
                continue;
            }
        }
        l.styles.push_back({pos, pos + 1, b, it, un});
    }
    return l;
}

}

std::vector<std::string> sheetTextLines(const std::string& text) {
    std::vector<std::string> out(1);
    for (char ch : text) {
        if (ch == '\n') out.emplace_back();
        else if (ch != '\r') out.back().push_back(ch);
    }
    return out;
}

std::string sheetTextFont(const doc::SheetText& t) {
    if (t.font() == "gost") return drawingFontFor(font::DrawingStandard::Gost);
    if (t.font() == "iso") return drawingFontFor(font::DrawingStandard::Iso);
    return t.font();
}

font::LayoutOptions sheetTextOptions(const doc::SheetText& t) {
    font::LayoutOptions o;
    o.kerning = t.kerning();
    o.styleFiles = t.styleFiles();
    o.ligatures = t.ligatures();
    return o;
}

std::vector<SheetTextLine> sheetTextLayoutLines(const doc::SheetText& t) {
    const auto cps = codePoints(t.text());
    const std::string font = sheetTextFont(t);
    const font::LayoutOptions options = sheetTextOptions(t);
    std::vector<std::vector<int>> paras(1);
    for (size_t i = 0; i < cps.size(); ++i) {
        if (cps[i] == "\n") paras.emplace_back();
        else if (cps[i] != "\r") paras.back().push_back(int(i));
    }
    std::vector<SheetTextLine> out;
    for (size_t pi = 0; pi < paras.size(); ++pi) {
        const auto& p = paras[pi];
        const std::string align = pi < t.aligns().size() && (t.aligns()[pi] == "center" || t.aligns()[pi] == "right") ? t.aligns()[pi] : "left";
        const size_t first = out.size();
        if (t.boxWidth() <= 0 || p.empty()) {
            out.push_back(makeLine(cps, p, 0, p.size(), t.styles()));
            out.back().align = align;
            continue;
        }
        auto fits = [&](size_t from, size_t to) {
            const SheetTextLine l = makeLine(cps, p, from, to, t.styles());
            const auto w = textWidth(l.text, t.height(), font, l.styles, options);
            return !w || *w <= t.boxWidth() + 1e-9;
        };
        auto space = [&](size_t k) { return cps[size_t(p[k])] == " "; };
        size_t start = 0;
        while (start < p.size()) {
            size_t best = start, firstEnd = p.size();
            bool found = false;
            for (size_t j = start + 1; j <= p.size(); ++j) {
                if (j < p.size() && !(space(j) && !space(j - 1))) continue;
                if (firstEnd == p.size()) firstEnd = j;
                if (!fits(start, j)) break;
                best = j;
                found = true;
            }
            if (!found) {
                best = start + 1;
                while (best < firstEnd && fits(start, best + 1)) ++best;
            }
            out.push_back(makeLine(cps, p, start, best, t.styles()));
            start = best;
            while (start < p.size() && space(start)) ++start;
        }
        for (size_t k = first; k < out.size(); ++k) out[k].align = align;
    }
    return out;
}

namespace {

double blockWidth(const doc::SheetText& t, const std::vector<SheetTextLine>& lines) {
    if (t.boxWidth() > 0) return t.boxWidth();
    const std::string font = sheetTextFont(t);
    const font::LayoutOptions options = sheetTextOptions(t);
    double b = 0;
    for (const auto& l : lines)
        if (const auto w = textWidth(l.text, t.height(), font, l.styles, options)) b = std::max(b, *w);
    return b;
}

Point2 anchorPoint(const doc::SheetText& t, double block, size_t lineCount) {
    if (t.anchor().empty()) return Point2(0, 0);
    const double yb = -double(std::max<size_t>(lineCount, 1) - 1) * SHEET_TEXT_LINE_STEP * t.height();
    const std::string h = t.anchor().substr(0, t.anchor().find(' '));
    const std::string v = t.anchor().substr(t.anchor().find(' ') + 1);
    const double x = h == "center" ? block / 2 : h == "right" ? block : 0.0;
    const double y = v == "middle" ? (yb + t.height()) / 2 : v == "top" ? t.height() : yb;
    return Point2(x, y);
}

Point2 rotated(const Point2& q, double deg) {
    const double a = deg * PI / 180, c = std::cos(a), s = std::sin(a);
    return Point2(c * q.x() - s * q.y(), s * q.x() + c * q.y());
}

Point2 originOf(const doc::SheetText& t, const std::vector<SheetTextLine>& lines) {
    const Point2 P(t.position()[0], t.position()[1]);
    if (t.anchor().empty()) return P;
    return P - rotated(anchorPoint(t, blockWidth(t, lines), lines.size()), t.angle());
}

}

Point2 contract::sheetTextOrigin(const doc::SheetText& t) {
    if (t.anchor().empty()) return Point2(t.position()[0], t.position()[1]);
    return originOf(t, sheetTextLayoutLines(t));
}

Point2 contract::sheetTextPositionFor(const doc::SheetText& t, const Point2& origin) {
    if (t.anchor().empty()) return origin;
    const auto lines = sheetTextLayoutLines(t);
    return origin + rotated(anchorPoint(t, blockWidth(t, lines), lines.size()), t.angle());
}

std::optional<std::array<Point2, 4>> contract::sheetTextFrame(const doc::SheetText& t, size_t lineCount) {
    if (t.boxWidth() <= 0) return std::nullopt;
    const double n = double(std::max<size_t>(lineCount, 1));
    const double top = SHEET_TEXT_FRAME_TOP * t.height();
    const double h = std::max(t.boxHeight(), n * SHEET_TEXT_LINE_STEP * t.height());
    const double a = t.angle() * PI / 180, c = std::cos(a), s = std::sin(a);
    const Point2 o = sheetTextOrigin(t);
    auto at = [&](double x, double y) { return Point2(o.x() + c * x - s * y, o.y() + s * x + c * y); };
    return std::array<Point2, 4>{at(0, top), at(t.boxWidth(), top), at(t.boxWidth(), top - h), at(0, top - h)};
}

void appendTexts(const doc::Sheet& sheet, SheetGraphics& out, const ModelProvider* models) {
    for (const auto& t : sheet.texts()) {
        const double a = t.angle() * PI / 180;
        const Point2 down(std::sin(a), -std::cos(a));
        const auto lines = sheetTextLayoutLines(t);
        const std::string font = sheetTextFont(t);
        const font::LayoutOptions options = sheetTextOptions(t);
        std::vector<std::optional<double>> widths;
        for (const auto& l : lines) {
            std::optional<double> wd;
            if (l.align != "left")
                if (const auto r = textWidth(l.text, t.height(), font, l.styles, options)) wd = *r;
            widths.push_back(wd);
        }
        const double block = blockWidth(t, lines);
        const Point2 origin = originOf(t, lines);
        const Point2 along(std::cos(a), std::sin(a));
        const std::string role = "text:" + t.id();
        for (size_t i = 0; i < lines.size(); ++i) {
            Primitive p;
            p.kind = PrimitiveKind::Text;
            p.position = origin + double(i) * SHEET_TEXT_LINE_STEP * t.height() * down;
            if (widths[i]) p.position += std::max(0.0, block - *widths[i]) * (lines[i].align == "center" ? 0.5 : 1.0) * along;
            p.height = t.height();
            p.angle = a;
            p.text = lines[i].text;
            p.styles = lines[i].styles;
            p.kerning = t.kerning();
            p.styleFiles = t.styleFiles();
            p.ligatures = t.ligatures();
            p.font = font;
            p.align = "left bottom";
            p.role = role;
            out.primitives.push_back(std::move(p));
        }
        auto at = [&](double x, double y) { return Point2(origin + rotated(Point2(x, y), t.angle())); };
        const double pad = SHEET_TEXT_BOX_PAD * t.height();
        const double n = double(std::max<size_t>(lines.size(), 1));
        const double top = t.height() + pad;
        const double bottom = top - std::max(t.boxHeight(), n * SHEET_TEXT_LINE_STEP * t.height());
        if (t.frame()) {
            Primitive f;
            f.kind = PrimitiveKind::Polyline;
            f.closed = true;
            f.points = {at(-pad, top), at(block + pad, top), at(block + pad, bottom), at(-pad, bottom)};
            f.role = role;
            out.primitives.push_back(std::move(f));
        }
        if (t.view().empty() || !t.target()) continue;
        if (sheet.viewIndex(t.view()) < 0) {
            out.errors.push_back({t.id(), Error("DRAWING_MARK_VIEW_NOT_FOUND").with("view", t.view())});
            continue;
        }
        if (!viewTriad(sheet, t.view())) continue;
        const ViewPlacement* pl = findPlacement(out, t.view());
        if (!pl) continue;
        const Point2 q((*t.target())[0], (*t.target())[1]);
        if (models && !partAtPoint(sheet, t.view(), q, *models)) {
            out.errors.push_back({t.id(), Error("DRAWING_MARK_SOURCE_LOST").with("source", t.id())});
            continue;
        }
        const Point2 S = pl->toSheet(q);
        const Point2 s0 = at(-pad, bottom), s1 = at(block + pad, bottom);
        Primitive shelf;
        shelf.kind = PrimitiveKind::Line;
        shelf.points = {s0, s1};
        shelf.role = role;
        out.primitives.push_back(shelf);
        Primitive leader = shelf;
        leader.points = {S, (S - s0).norm() <= (S - s1).norm() ? s0 : s1};
        out.primitives.push_back(std::move(leader));
        Primitive dot;
        dot.kind = PrimitiveKind::Polyline;
        dot.closed = true;
        dot.filled = true;
        dot.role = role;
        for (int i = 0; i < 16; ++i) {
            const double b = 2 * PI * i / 16;
            dot.points.push_back(S + BALLOON_DOT_R_MM * Point2(std::cos(b), std::sin(b)));
        }
        out.primitives.push_back(std::move(dot));
    }
}

}
