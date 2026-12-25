// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_views/standard.h"

#include "base_geom/constants.h"
#include "base_util/number_format.h"

#include "drawing_views/render.h"
#include "pmi/pmi.h"
#include "doc/model.h"

#include <algorithm>
#include <array>
#include <functional>
#include <mutex>
#include <utility>

namespace construe::drawing {

namespace {

std::mutex& prefMutex() {
    static std::mutex m;
    return m;
}
std::string& prefRef(font::DrawingStandard s) {
    static std::string gost, iso;
    return s == font::DrawingStandard::Iso ? iso : gost;
}

thread_local std::optional<std::string> scopedFont;

std::string lowerAscii(std::string s) {
    for (auto& c : s)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return s;
}

}

DrawingKind contract::drawingKind(const doc::Element& drawing) {
    if (!drawing.standard()) return DrawingKind::Gost;
    if (*drawing.standard() == "iso") return DrawingKind::Iso;
    if (*drawing.standard() == "ansi") return DrawingKind::Ansi;
    if (*drawing.standard() == "gb") return DrawingKind::Gb;
    return DrawingKind::Gost;
}

font::DrawingStandard contract::drawingStandard(const doc::Element& drawing) {
    return drawingKind(drawing) == DrawingKind::Gost ? font::DrawingStandard::Gost : font::DrawingStandard::Iso;
}

const std::vector<std::string>& contract::letterSequence(font::DrawingStandard standard) {
    return standard == font::DrawingStandard::Gost ? pmi::designationLetters() : pmi::latinDesignationLetters();
}

char drawingDecimalSeparator(const doc::Element& drawing) {
    if (!drawing.standard() || *drawing.standard() == "gost") return ',';
    if (*drawing.standard() == "ansi" || *drawing.standard() == "gb") return '.';
    return displayDecimalSeparator();
}

std::string scaleText(const std::string& scale) { return withDecimalSeparator(scale); }

ProjectionMethod contract::projectionMethod(const doc::Element& drawing) {
    switch (drawingKind(drawing)) {
        case DrawingKind::Gost: return ProjectionMethod::First;
        case DrawingKind::Ansi:
            return drawing.projection() && *drawing.projection() == "first" ? ProjectionMethod::First : ProjectionMethod::Third;
        default: return drawing.projection() && *drawing.projection() == "third" ? ProjectionMethod::Third : ProjectionMethod::First;
    }
}

bool contract::projectionFixed(const doc::Element& drawing) { return drawingKind(drawing) == DrawingKind::Gost; }

namespace {
struct AnsiMargin {
    const char* format;
    double atLong, atShort;
};
constexpr AnsiMargin ANSI_MARGINS[] = {
    {"ANSI-A", 6.35, 9.65}, {"ANSI-B", 15.75, 9.65}, {"ANSI-C", 12.7, 19.05}, {"ANSI-D", 25.4, 12.7}, {"ANSI-E", 12.7, 25.4},
};
}

FrameMargins frameMargins(const doc::Element& drawing, const doc::Sheet& sheet, double W, double H) {
    switch (drawingKind(drawing)) {
        case DrawingKind::Gost: return {20, 5, 5, 5};
        case DrawingKind::Iso: return {ISO_FIELD_LEFT, ISO_FIELD, ISO_FIELD, ISO_FIELD};
        case DrawingKind::Gb: {
            if (!drawing.binding()) {
                const double e = std::min(W, H) >= 594 - 1e-6 ? GB_NO_BINDING_LARGE_MM : GB_NO_BINDING_SMALL_MM;
                return {e, e, e, e};
            }
            const double c = std::min(W, H) >= 420 - 1e-6 ? 10 : 5;
            return {GB_BINDING_MM, c, c, c};
        }
        case DrawingKind::Ansi: {
            for (const auto& a : ANSI_MARGINS)
                if (sheet.format() == a.format) {
                    const bool wide = W >= H;
                    const double x = wide ? a.atLong : a.atShort, y = wide ? a.atShort : a.atLong;
                    return {x, x, y, y};
                }
            const double m = ANSI_METRIC_MARGIN_MM;
            return {m, m, m, m};
        }
    }
    return {};
}

void contract::setPreferredDrawingFont(font::DrawingStandard s, std::string name) {
    std::lock_guard lk(prefMutex());
    prefRef(s) = std::move(name);
}

std::string preferredDrawingFont(font::DrawingStandard s) {
    std::lock_guard lk(prefMutex());
    return prefRef(s);
}

std::string contract::drawingFontFor(font::DrawingStandard s) {
    if (const std::string p = preferredDrawingFont(s); !p.empty()) {
        const std::string lp = lowerAscii(p);
        for (const auto& n : font::availableFonts())
            if (lowerAscii(n) == lp) return n;
    }
    std::string f = font::defaultDrawingFont(s);
    return f.empty() ? std::string(DRAWING_DEFAULT_FONT) : f;
}

std::string contract::drawingFont(const doc::Element& drawing) { return drawingFontFor(drawingStandard(drawing)); }

thread_local std::vector<std::optional<std::string>> replacedFonts;

DrawingFontScope::DrawingFontScope(std::string font) {
    replacedFonts.push_back(std::move(scopedFont));
    scopedFont = std::move(font);
}

DrawingFontScope::~DrawingFontScope() {
    scopedFont = std::move(replacedFonts.back());
    replacedFonts.pop_back();
}

std::string scopedDrawingFont() { return scopedFont ? *scopedFont : std::string(DRAWING_DEFAULT_FONT); }

void contract::applyDrawingFont(std::vector<Primitive>& prims, const std::string& font) {
    if (font.empty() || font == DRAWING_DEFAULT_FONT) return;
    for (auto& p : prims)
        if (p.kind == PrimitiveKind::Text && p.font.empty()) p.font = font;
}

ThreeViewsLayout contract::threeViewsLayout(const BBox3& box, double k, ProjectionMethod method, const Point2& pos) {
    const Vec3 ext = box.isEmpty() ? Vec3::Zero() : Vec3(box.max() - box.min());
    const double dy = k * (ext.y() + ext.z()) / 2 + THREE_VIEWS_GAP_MM;
    const double dx = k * (ext.x() + ext.z()) / 2 + THREE_VIEWS_GAP_MM;
    ThreeViewsLayout l;
    l.topDirection = "top";
    if (method == ProjectionMethod::First) {
        l.top = Point2(pos.x(), pos.y() - dy);
        l.sideDirection = "left";
    } else {
        l.top = Point2(pos.x(), pos.y() + dy);
        l.sideDirection = "right";
    }
    l.side = Point2(pos.x() + dx, pos.y());
    return l;
}

bool rectContains(const Rect2& r, const Rect2& o) {
    constexpr double eps = 1e-9;
    return o.min.x() >= r.min.x() - eps && o.min.y() >= r.min.y() - eps && o.max.x() <= r.max.x() + eps && o.max.y() <= r.max.y() + eps;
}
bool rectsOverlap(const Rect2& r, const Rect2& o) {
    constexpr double eps = 1e-9;
    return o.min.x() < r.max.x() - eps && o.max.x() > r.min.x() + eps && o.min.y() < r.max.y() - eps && o.max.y() > r.min.y() + eps;
}

SheetField contract::sheetField(const doc::Element& drawing, const doc::Sheet& sheet, double margin) {
    SheetField f;
    const auto size = sheetSize(drawing, sheet);
    if (!size) return f;
    const double W = size->width, H = size->height, M = margin;
    const Point2 m(M, M);
    auto block = [&](Point2 a, Point2 b) { f.blocked.push_back(Rect2{a - m, b + m}); };
    if (const DrawingKind kind = drawingKind(drawing); kind != DrawingKind::Gost) {
        const FrameMargins fm = frameMargins(drawing, sheet, W, H);
        f.frame = Rect2{Point2(fm.left, fm.bottom) + m, Point2(W - fm.right, H - fm.top) - m};
        const double bw = kind == DrawingKind::Iso ? ISO_BLOCK_W : kind == DrawingKind::Ansi ? ANSI_BLOCK_W : GB_BLOCK_W;
        const double bh = kind == DrawingKind::Iso ? ISO_BLOCK_H : kind == DrawingKind::Ansi ? ANSI_BLOCK_H : GB_BLOCK_H;
        block(Point2(W - fm.right - bw, fm.bottom), Point2(W - fm.right, fm.bottom + bh));
        return f;
    }
    f.frame = Rect2{Point2(20, 5) + m, Point2(W - 5, H - 5) - m};
    const bool first = drawing.sheets().empty() || drawing.sheets().front().id() == sheet.id();
    block(Point2(W - 5 - 185, 5), Point2(W - 5, 5 + (first ? 55 : 15)));
    if (W < H && !(W == 210 && H == 297)) block(Point2(W - 19, H - 75), Point2(W - 5, H - 5));
    else block(Point2(20, H - 19), Point2(90, H - 5));
    return f;
}

namespace {

std::optional<Point2> placeThreeViews(const Vec3& ext, double k, ProjectionMethod method, const Point2& want, const SheetField& field) {
    const double a = k * ext.x(), b = k * ext.y(), c = k * ext.z();
    const double dy = (b + c) / 2 + THREE_VIEWS_GAP_MM, dx = (a + c) / 2 + THREE_VIEWS_GAP_MM;
    const std::array<std::pair<Point2, Point2>, 3> views{{{Point2(0, 0), Point2(a / 2, b / 2)},
                                                          {Point2(0, method == ProjectionMethod::First ? -dy : dy), Point2(a / 2, c / 2)},
                                                          {Point2(dx, 0), Point2(c / 2, b / 2)}}};
    Point2 lo(-1e300, -1e300), hi(1e300, 1e300);
    for (const auto& [ctr, half] : views) {
        lo = lo.cwiseMax(Point2(field.frame.min - (ctr - half)));
        hi = hi.cwiseMin(Point2(field.frame.max - (ctr + half)));
    }
    if (lo.x() > hi.x() + 1e-9 || lo.y() > hi.y() + 1e-9) return std::nullopt;
    auto valid = [&](const Point2& p) {
        for (const auto& [ctr, half] : views) {
            const Rect2 r{p + ctr - half, p + ctr + half};
            if (!rectContains(field.frame, r)) return false;
            for (const auto& bl : field.blocked)
                if (rectsOverlap(bl, r)) return false;
        }
        return true;
    };
    std::vector<double> xs{want.x(), lo.x(), hi.x()}, ys{want.y(), lo.y(), hi.y()};
    for (const auto& [ctr, half] : views)
        for (const auto& bl : field.blocked) {
            xs.push_back(bl.min.x() - ctr.x() - half.x());
            xs.push_back(bl.max.x() - ctr.x() + half.x());
            ys.push_back(bl.min.y() - ctr.y() - half.y());
            ys.push_back(bl.max.y() - ctr.y() + half.y());
        }
    std::optional<Point2> best;
    double bestD = 0;
    for (double x : xs)
        for (double y : ys) {
            const Point2 p(std::clamp(x, lo.x(), std::max(lo.x(), hi.x())), std::clamp(y, lo.y(), std::max(lo.y(), hi.y())));
            if (!valid(p)) continue;
            const double d = (p - want).squaredNorm();
            if (!best || d < bestD - 1e-12) best = p, bestD = d;
        }
    return best;
}

}

ThreeViewsFit contract::fitThreeViews(const BBox3& box, const std::string& scale, bool autoScale, ProjectionMethod method,
                            const Point2& want, const SheetField& field) {
    const Vec3 ext = box.isEmpty() ? Vec3::Zero() : Vec3(box.max() - box.min());
    const double k0 = doc::scaleValue(scale).value_or(1.0);
    ThreeViewsFit r{scale, want, false};
    if (auto p = placeThreeViews(ext, k0, method, want, field)) return {scale, *p, true};
    if (!autoScale) return r;
    std::vector<std::pair<double, std::string>> series;
    for (const auto& s : standardScales()) series.emplace_back(doc::scaleValue(s).value_or(1.0), s);
    std::sort(series.begin(), series.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    for (const auto& [k, s] : series) {
        if (k >= k0) continue;
        r.scale = s;
        if (auto p = placeThreeViews(ext, k, method, want, field)) return {s, *p, true};
    }
    return r;
}

namespace {
struct FormatRow {
    const char* name;
    double shortSide, longSide;
};
constexpr FormatRow FORMATS[] = {
    {"A0", 841, 1189},    {"A1", 594, 841},     {"A2", 420, 594},     {"A3", 297, 420},     {"A4", 210, 297},
    {"A5", 148, 210},
    {"A0x2", 1189, 1682}, {"A0x3", 1189, 2523}, {"A1x3", 841, 1783},  {"A1x4", 841, 2378},  {"A2x3", 594, 1261},
    {"A2x4", 594, 1682},  {"A2x5", 594, 2102},  {"A3x3", 420, 891},   {"A3x4", 420, 1189},  {"A3x5", 420, 1486},
    {"A3x6", 420, 1783},  {"A3x7", 420, 2080},  {"A4x3", 297, 630},   {"A4x4", 297, 841},   {"A4x5", 297, 1051},
    {"A4x6", 297, 1261},  {"A4x7", 297, 1471},  {"A4x8", 297, 1682},  {"A4x9", 297, 1892},
    {"ANSI-A", 215.9, 279.4}, {"ANSI-B", 279.4, 431.8}, {"ANSI-C", 431.8, 558.8}, {"ANSI-D", 558.8, 863.6}, {"ANSI-E", 863.6, 1117.6},
};
}

std::optional<SheetSize> sheetSize(const std::string& format, const std::string& orientation) {
    if (orientation != "portrait" && orientation != "landscape") return std::nullopt;
    for (const auto& f : FORMATS)
        if (format == f.name)
            return orientation == "portrait" ? SheetSize{f.shortSide, f.longSide} : SheetSize{f.longSide, f.shortSide};
    return std::nullopt;
}

std::optional<std::string> contract::fixedOrientation(const doc::Element& drawing, const doc::Sheet& sheet) {
    if (drawingStandard(drawing) != font::DrawingStandard::Gost) return std::nullopt;
    if (sheet.format() == "A4") return std::string("portrait");
    if (sheet.format() == "A5") return std::string("landscape");
    return std::nullopt;
}

std::optional<SheetSize> sheetSize(const doc::Element& drawing, const doc::Sheet& sheet) {
    if (const auto fixed = fixedOrientation(drawing, sheet)) return sheetSize(sheet.format(), *fixed);
    return sheetSize(sheet.format(), sheet.orientation());
}

const std::vector<std::string>& contract::sheetFormats() {
    static const std::vector<std::string> list = [] {
        std::vector<std::string> v;
        for (const auto& f : FORMATS) v.emplace_back(f.name);
        return v;
    }();
    return list;
}

const std::vector<std::string>& contract::standardScales() {
    static const std::vector<std::string> list = {"1:1",   "1:2",   "1:2.5", "1:4",   "1:5",    "1:10",   "1:15",  "1:20",
                                                  "1:25",  "1:40",  "1:50",  "1:75",  "1:100",  "1:200",  "1:400", "1:500",
                                                  "1:800", "1:1000", "2:1",  "2.5:1", "4:1",    "5:1",    "10:1",  "20:1",
                                                  "40:1",  "50:1",  "100:1"};
    return list;
}

Point2 contract::snapDirection(const Point2& from, const Point2& to, double stepDeg) {
    const Point2 d = to - from;
    if (!(d.squaredNorm() > 0) || !(stepDeg > 0)) return to;
    const double step = stepDeg * PI / 180;
    const double a = std::round(std::atan2(d.y(), d.x()) / step) * step;
    const Point2 u(std::cos(a), std::sin(a));
    return from + d.dot(u) * u;
}

}
