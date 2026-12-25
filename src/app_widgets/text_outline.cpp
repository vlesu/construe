// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_widgets/text_box_api.h"
#include "drawing_views/paint.h"
#include "font/font.h"
#include "sketch/sketch.h"

#include <cmath>

namespace construe::app {

std::vector<std::vector<Point2>> textPolylines(const sketch::Entity& e, const Point2& anchor) {
    std::vector<std::vector<Point2>> out;
    auto f = font::loadFont(e.font);
    if (!f) return out;
    const auto lay = font::layoutText(**f, e.text, e.height, anchor, e.angle, e.styles, font::fallbackFonts(e.fallbackFonts), sketch::textLayoutOptions(e));
    for (const auto& contour : lay.contours) out.push_back(contourPolyline(contour));
    return out;
}

std::vector<std::vector<Point2>> sketchTextPolylines(const sketch::SketchData& s, const sketch::Entity& e, const sketch::SolvedState& state) {
    std::vector<std::vector<Point2>> out;
    auto f = font::loadFont(e.font);
    if (!f) return out;
    const auto lay = sketch::textLayout(s, e, **f, state);
    for (const auto& contour : lay.contours) out.push_back(contourPolyline(contour));
    return out;
}

std::vector<Point2> contourPolyline(const std::vector<font::Curve2>& contour) {
    std::vector<Point2> pl;
    for (const auto& k : drawing::orientContour(contour)) {
        if (!k.poles.empty()) {
            if (pl.empty()) pl.push_back(k.from);
            for (int i = 1; i <= 8; ++i) {
                std::vector<Point2> q = k.poles;
                const double t = i / 8.0;
                for (size_t r = q.size() - 1; r >= 1; --r)
                    for (size_t j = 0; j < r; ++j) q[j] = (1 - t) * q[j] + t * q[j + 1];
                pl.push_back(q[0]);
            }
            pl.back() = k.to;
            continue;
        }
        if (!k.arc) {
            if (pl.empty()) pl.push_back(k.from);
            pl.push_back(k.to);
            continue;
        }
        const Point2 a = k.from - k.center, b = k.to - k.center;
        const double r = a.norm(), a0 = std::atan2(a.y(), a.x());
        double sw = std::atan2(a.x() * b.y() - a.y() * b.x(), a.dot(b));
        if (k.ccw && sw < 0) sw += 2 * 3.14159265358979323846;
        if (!k.ccw && sw > 0) sw -= 2 * 3.14159265358979323846;
        for (int i = pl.empty() ? 0 : 1; i <= 8; ++i) pl.push_back(k.center + r * Point2(std::cos(a0 + sw * i / 8), std::sin(a0 + sw * i / 8)));
        pl.back() = k.to;
    }
    return pl;
}

}
