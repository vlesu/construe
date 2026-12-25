// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_views/render.h"

#include "drawing_views/standard.h"
#include "base_geom/geom2.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <sstream>

namespace construe::drawing {

namespace {

double maxX(const font::Curve2& c) {
    double m = std::max(c.a.x(), c.b.x());
    if (c.kind == font::Curve2::Kind::Arc) {
        const double r = (c.a - c.center).norm();
        double a0 = std::atan2(c.a.y() - c.center.y(), c.a.x() - c.center.x());
        if (a0 < 0) a0 += TWO_PI;
        const double s = geom2::ccwSweepPositive(a0, std::atan2(c.b.y() - c.center.y(), c.b.x() - c.center.x()));
        if (a0 + s >= TWO_PI) m = std::max(m, c.center.x() + r);
    }
    return m;
}

struct Align {
    int h = 0;
    int v = 0;
};
Align parseAlign(const std::string& s) {
    Align a;
    std::istringstream in(s);
    std::string w;
    while (in >> w) {
        if (w == "left") a.h = 0;
        else if (w == "center") a.h = 1;
        else if (w == "right") a.h = 2;
        else if (w == "bottom") a.v = 0;
        else if (w == "middle") a.v = 1;
        else if (w == "top") a.v = 2;
    }
    return a;
}

Result<font::Layout> layoutAtOrigin(const std::string& text, double height, const std::string& fontName,
                                    const std::vector<font::StyleSpan>& styles = {}, std::vector<font::FontPtr>* fonts = nullptr, const font::LayoutOptions& options = {}) {
    auto f = font::loadFont(fontName.empty() ? scopedDrawingFont() : fontName);
    if (!f) return f.error();
    const auto fallbacks = font::fallbackFonts();
    if (fonts) {
        fonts->assign(1, *f);
        fonts->insert(fonts->end(), fallbacks.begin(), fallbacks.end());
    }
    font::LayoutOptions o;
    o.kerning = options.kerning;
    o.styleFiles = options.styleFiles;
    o.ligatures = options.ligatures;
    return font::layoutText(**f, text, height, Point2(0, 0), 0, styles, fallbacks, o);
}

double widthOf(const font::Layout& l) {
    bool any = false;
    double w = 0;
    for (const auto& c : l.contours)
        for (const auto& cv : c) {
            const double x = maxX(cv);
            w = any ? std::max(w, x) : x;
            any = true;
        }
    return any ? w : 0;
}

}

std::vector<double> contract::dashPattern(LineType t) {
    switch (t) {
        case LineType::Dashed: return {DASH_STROKE_MM, DASH_GAP_MM};
        case LineType::DashDot: return {DASHDOT_STROKE_MM, DASHDOT_GAP_MM / 2, DOT_MM, DASHDOT_GAP_MM / 2};
        case LineType::DashDotThick: return {DASHDOT_THICK_STROKE_MM, DASHDOT_THICK_GAP_MM / 2, DOT_MM, DASHDOT_THICK_GAP_MM / 2};
        case LineType::DashDotDot:
            return {DASHDOTDOT_STROKE_MM, DASHDOTDOT_GAP_MM / 3, DOT_MM, DASHDOTDOT_GAP_MM / 3, DOT_MM, DASHDOTDOT_GAP_MM / 3};
        default: return {};
    }
}

double primitivePathLength(const Primitive& p) {
    switch (p.kind) {
        case PrimitiveKind::Line: return p.points.size() == 2 ? (p.points[1] - p.points[0]).norm() : 0.0;
        case PrimitiveKind::Polyline: {
            double L = 0;
            for (size_t i = 1; i < p.points.size(); ++i) L += (p.points[i] - p.points[i - 1]).norm();
            if (p.closed && p.points.size() > 2) L += (p.points.front() - p.points.back()).norm();
            return L;
        }
        case PrimitiveKind::Arc: return p.radius * geom2::ccwSweepPositive(p.start, p.end);
        case PrimitiveKind::Circle: return TWO_PI * p.radius;
        default: return 0.0;
    }
}

std::vector<double> contract::dashPattern(const Primitive& p) {
    std::vector<double> base = dashPattern(p.lineType);
    if (p.lineType != LineType::DashDot && p.lineType != LineType::DashDotDot && p.lineType != LineType::DashDotThick) return base;
    const bool thick = p.lineType == LineType::DashDotThick;
    const double lo = thick ? DASHDOT_THICK_MIN_MM : DASHDOT_MIN_MM, hi = thick ? DASHDOT_THICK_MAX_MM : DASHDOT_MAX_MM;
    const double L = primitivePathLength(p);
    if (!(L > 0)) return base;
    double G = 0;
    for (size_t i = 1; i < base.size(); ++i) G += base[i];
    const double S0 = base[0];
    const bool closed = p.kind == PrimitiveKind::Circle || (p.kind == PrimitiveKind::Polyline && p.closed);
    auto dashOf = [&](int k) { return closed ? L / k - G : (L - k * G) / (k + 1); };
    int best = 0;
    for (int k = 1; dashOf(k) >= lo; ++k)
        if (dashOf(k) <= hi && (best == 0 || std::abs(dashOf(k) - S0) < std::abs(dashOf(best) - S0))) best = k;
    if (best == 0) {
        if (!(dashOf(1) > DOT_MM)) return {};
        best = 1;
    }
    base[0] = dashOf(best);
    return base;
}

std::optional<Primitive> contract::wavyPrimitive(const Primitive& p) {
    if (p.lineType != LineType::Wavy) return std::nullopt;
    std::vector<Point2> path;
    bool closed = false;
    switch (p.kind) {
        case PrimitiveKind::Line:
        case PrimitiveKind::Polyline:
            path = p.points;
            closed = p.kind == PrimitiveKind::Polyline && p.closed;
            if (closed && !path.empty()) path.push_back(path.front());
            break;
        case PrimitiveKind::Circle:
        case PrimitiveKind::Arc: {
            const double a0 = p.kind == PrimitiveKind::Circle ? 0 : p.start;
            const double sw = p.kind == PrimitiveKind::Circle ? 2 * std::numbers::pi : geom2::ccwSweepPositive(p.start, p.end);
            const int n = std::max(8, int(std::ceil(sw * p.radius / WAVY_STEP_MM)));
            for (int i = 0; i <= n; ++i) {
                const double a = a0 + sw * i / n;
                path.push_back(p.center + p.radius * Point2(std::cos(a), std::sin(a)));
            }
            closed = p.kind == PrimitiveKind::Circle;
            break;
        }
        default: return std::nullopt;
    }
    double L = 0;
    for (size_t i = 1; i < path.size(); ++i) L += (path[i] - path[i - 1]).norm();
    if (path.size() < 2 || L < WAVY_LENGTH_MM / 2) return std::nullopt;
    const double waves = std::max(1.0, std::round(L / WAVY_LENGTH_MM * (closed ? 1 : 2)) / (closed ? 1 : 2));
    const double lambda = L / waves;
    Primitive out = p;
    out.kind = PrimitiveKind::Polyline;
    out.lineType = LineType::Solid;
    out.closed = closed;
    out.filled = false;
    out.points.clear();
    double s0 = 0;
    for (size_t i = 1; i < path.size(); ++i) {
        const Point2 a = path[i - 1], b = path[i];
        const double l = (b - a).norm();
        if (l <= 0) continue;
        const Point2 t = (b - a) / l, nrm(-t.y(), t.x());
        const int k = std::max(1, int(std::ceil(l / WAVY_STEP_MM)));
        for (int j = (out.points.empty() ? 0 : 1); j <= k; ++j) {
            const double s = s0 + l * j / k;
            out.points.push_back(a + (l * j / k) * t + WAVY_AMPLITUDE_MM * std::sin(2 * std::numbers::pi * s / lambda) * nrm);
        }
        s0 += l;
    }
    if (closed && out.points.size() > 1) out.points.pop_back();
    return out;
}

Result<double> contract::textWidth(const std::string& text, double height, const std::string& fontName, const std::vector<font::StyleSpan>& styles,
                         const font::LayoutOptions& options) {
    auto l = layoutAtOrigin(text, height, fontName, styles, nullptr, options);
    if (!l) return l.error();
    return widthOf(*l);
}

font::LayoutOptions textOptions(const Primitive& p) {
    font::LayoutOptions o;
    o.kerning = p.kerning;
    o.styleFiles = p.styleFiles;
    o.ligatures = p.ligatures;
    return o;
}

static Result<font::Layout> stackedLayout(const Primitive& p, std::vector<font::FontPtr>& fonts) {
    const size_t from = size_t(p.stackFrom), to = std::max(from, size_t(std::max(p.stackTo, p.stackFrom)));
    const double h = p.height, hs = TEXT_STACK_HEIGHT_FACTOR * h;
    font::Layout out;
    double x = 0;
    auto append = [&](const std::string& t, double height, double dy, double dx) -> Result<double> {
        if (t.empty()) return 0.0;
        std::vector<font::FontPtr> fl;
        auto l = layoutAtOrigin(t, height, p.font, {}, &fl, textOptions(p));
        if (!l) return l.error();
        const int base = int(fonts.size());
        for (auto& f : fl) fonts.push_back(f);
        const Point2 d(dx, dy);
        for (auto c : l->contours) {
            for (auto& cv : c) {
                cv.a += d, cv.b += d, cv.center += d;
                for (auto& q : cv.poles) q += d;
            }
            out.contours.push_back(std::move(c));
        }
        for (auto g : l->glyphs) {
            g.origin += d;
            if (g.font >= 0) g.font += base;
            out.glyphs.push_back(g);
        }
        for (auto& w : l->warnings) out.warnings.push_back(std::move(w));
        return widthOf(*l);
    };
    auto head = append(p.text.substr(0, std::min(from, p.text.size())), h, 0, x);
    if (!head) return head.error();
    x += *head + (*head > 0 ? TEXT_STACK_GAP_FACTOR * h : 0.0);
    const double lowerY = -TEXT_STACK_DROP_FACTOR * h, upperY = lowerY + hs + TEXT_STACK_GAP_FACTOR * h;
    auto up = append(p.stackUpper, hs, upperY, x);
    if (!up) return up.error();
    auto lo = append(p.stackLower, hs, lowerY, x);
    if (!lo) return lo.error();
    x += std::max(*up, *lo);
    if (to < p.text.size()) {
        auto tail = append(p.text.substr(to), h, 0, x + TEXT_STACK_GAP_FACTOR * h);
        if (!tail) return tail.error();
    }
    return out;
}

bool contract::hasOutline(const TextOutline& o) {
    return std::any_of(o.contours.begin(), o.contours.end(), [](const auto& c) { return !c.empty(); });
}

Result<TextOutline> contract::textOutline(const Primitive& p) {
    std::vector<font::FontPtr> fonts;
    auto l = p.stackFrom >= 0 ? stackedLayout(p, fonts) : layoutAtOrigin(p.text, p.height, p.font, p.styles, &fonts, textOptions(p));
    if (!l) return l.error();
    const double w = widthOf(*l);
    const Align al = parseAlign(p.align);
    const Point2 shift(al.h == 0 ? 0 : al.h == 1 ? -w / 2 : -w, al.v == 0 ? 0 : al.v == 1 ? -p.height / 2 : -p.height);
    const double cs = std::cos(p.angle), sn = std::sin(p.angle);
    auto place = [&](const Point2& q) {
        const Point2 s = Point2(q.x() + p.slant * q.y(), q.y()) + shift;
        return Point2(p.position.x() + cs * s.x() - sn * s.y(), p.position.y() + sn * s.x() + cs * s.y());
    };
    TextOutline out;
    out.warnings = std::move(l->warnings);
    out.contours.reserve(l->contours.size());
    for (const auto& c : l->contours) {
        std::vector<font::Curve2> pc;
        pc.reserve(c.size());
        for (const auto& cv : c) {
            if (p.slant != 0 && cv.kind == font::Curve2::Kind::Arc) {
                for (const auto& bz : drawing::arcBeziers(cv)) {
                    font::Curve2 n;
                    n.kind = font::Curve2::Kind::Bezier;
                    for (const auto& q : bz) n.poles.push_back(place(q));
                    n.a = n.poles.front();
                    n.b = n.poles.back();
                    pc.push_back(std::move(n));
                }
                continue;
            }
            font::Curve2 n = cv;
            n.a = place(cv.a);
            n.b = place(cv.b);
            n.center = place(cv.center);
            for (auto& q : n.poles) q = place(q);
            pc.push_back(n);
        }
        out.contours.push_back(std::move(pc));
    }
    out.angle = p.angle;
    for (const auto& g : l->glyphs) {
        if (g.font < 0 || size_t(g.font) >= fonts.size()) continue;
        out.glyphs.push_back({fonts[size_t(g.font)], g.glyph, g.codepoint, g.line, place(g.origin), g.advance, g.em});
    }
    return out;
}

std::vector<std::array<Point2, 4>> contract::arcBeziers(const Point2& c, double r, double a0, double a1) {
    const double sweep = geom2::ccwSweepPositive(a0, a1);
    const int n = std::max(1, int(std::ceil(sweep / (std::numbers::pi / 2) - 1e-12)));
    const double phi = sweep / n;
    const double k = 4.0 / 3.0 * std::tan(phi / 4);
    std::vector<std::array<Point2, 4>> out;
    out.reserve(size_t(n));
    for (int i = 0; i < n; ++i) {
        const double al = a0 + i * phi, be = al + phi;
        const Point2 p0 = c + r * Point2(std::cos(al), std::sin(al));
        const Point2 p3 = c + r * Point2(std::cos(be), std::sin(be));
        const Point2 p1 = p0 + k * r * Point2(-std::sin(al), std::cos(al));
        const Point2 p2 = p3 - k * r * Point2(-std::sin(be), std::cos(be));
        out.push_back({p0, p1, p2, p3});
    }
    return out;
}

std::vector<std::array<Point2, 4>> arcBeziers(const font::Curve2& arc) {
    const double r = (arc.a - arc.center).norm();
    const double a0 = std::atan2(arc.a.y() - arc.center.y(), arc.a.x() - arc.center.x());
    const double a1 = std::atan2(arc.b.y() - arc.center.y(), arc.b.x() - arc.center.x());
    auto out = arcBeziers(arc.center, r, a0, a1);
    if (!out.empty()) {
        out.front()[0] = arc.a;
        out.back()[3] = arc.b;
    }
    return out;
}

std::vector<OrientedCurve> contract::orientContour(const std::vector<font::Curve2>& contour) {
    std::vector<OrientedCurve> out;
    if (contour.empty()) return out;
    Point2 cur = contour.front().a;
    if (contour.size() > 1) {
        const auto& c0 = contour[0];
        const auto& c1 = contour[1];
        auto dist = [&](const Point2& p) { return std::min((p - c1.a).norm(), (p - c1.b).norm()); };
        cur = dist(c0.a) < dist(c0.b) ? c0.b : c0.a;
    }
    for (const auto& c : contour) {
        OrientedCurve oc;
        oc.arc = c.kind == font::Curve2::Kind::Arc;
        oc.center = c.center;
        const bool forward = (c.a - cur).norm() <= (c.b - cur).norm();
        oc.from = forward ? c.a : c.b;
        oc.to = forward ? c.b : c.a;
        oc.ccw = forward;
        if (c.kind == font::Curve2::Kind::Bezier) {
            oc.poles = c.poles;
            if (!forward) std::reverse(oc.poles.begin(), oc.poles.end());
        }
        out.push_back(oc);
        cur = oc.to;
    }
    return out;
}

std::vector<std::array<Point2, 4>> contract::arcBeziers(const OrientedCurve& arc) {
    font::Curve2 c;
    c.kind = font::Curve2::Kind::Arc;
    c.center = arc.center;
    c.a = arc.ccw ? arc.from : arc.to;
    c.b = arc.ccw ? arc.to : arc.from;
    auto bz = drawing::arcBeziers(c);
    if (arc.ccw) return bz;
    std::reverse(bz.begin(), bz.end());
    for (auto& b : bz) std::swap(b[0], b[3]), std::swap(b[1], b[2]);
    return bz;
}

}
