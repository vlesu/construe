// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_views/primitive_builders.h"
#include "drawing_views/render.h"
#include "base_util/strings.h"

namespace construe::drawing {

Primitive makeLine(const Point2& a, const Point2& b, LineType lt, Weight w, const std::string& role) {
    Primitive p;
    p.kind = PrimitiveKind::Line;
    p.points = {a, b};
    p.lineType = lt;
    p.weight = w;
    p.role = role;
    return p;
}

Primitive makeText(const Point2& at, const std::string& text, double height, const std::string& align, const std::string& role,
                   double angle) {
    Primitive p;
    p.kind = PrimitiveKind::Text;
    p.position = at;
    p.text = text;
    p.height = height;
    p.angle = angle;
    p.align = align;
    p.role = role;
    return p;
}

double textWidthOrEstimate(const std::string& text, double height) {
    if (text.empty()) return 0;
    if (const auto w = textWidth(text, height)) return *w;
    return NO_FONT_CHAR_WIDTH * height * double(codePointCount(text));
}

double fittedHeight(const std::string& text, double height, double fit) {
    if (fit > 0)
        if (const auto w = textWidth(text, height); w && *w > fit) return height * fit / *w;
    return height;
}

void addFittedText(SheetGraphics& g, const Point2& pos, const std::string& text, double height, const std::string& align,
                   double angle, double fit, const std::string& role) {
    if (text.empty()) return;
    g.primitives.push_back(makeText(pos, text, fittedHeight(text, height, fit), align, role, angle));
}

std::string replaceAll(std::string s, const std::string& from, const std::string& to) {
    if (from.empty()) return s;
    for (size_t at = s.find(from); at != std::string::npos; at = s.find(from, at + to.size())) s.replace(at, from.size(), to);
    return s;
}

}
