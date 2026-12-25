// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_drawing/sheet_snap.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace construe::app::sheetsnap {

namespace {

constexpr double INF = std::numeric_limits<double>::infinity();
constexpr double PARALLEL_SIN = 1e-6;
constexpr double AXIS_TOL = 1e-6;

struct GLine {
    Guide g;
    Point2 p{0, 0}, dir{1, 0};
    double dist = INF;
};

std::optional<Point2> cross(const GLine& u, const GLine& v) {
    const double den = u.dir.x() * v.dir.y() - u.dir.y() * v.dir.x();
    if (std::abs(den) <= PARALLEL_SIN) return std::nullopt;
    const Point2 w = v.p - u.p;
    const double s = (w.x() * v.dir.y() - w.y() * v.dir.x()) / den;
    return Point2(u.p + s * u.dir);
}

void nearestGuides(const std::vector<Source>& sources, const std::vector<Segment>& segments, const Point2& at, double tol,
                   std::optional<GLine>& vert, std::optional<GLine>& hor, std::optional<GLine>& ext) {
    for (const auto& s : sources) {
        const double dx = std::abs(at.x() - s.at.x()), dy = std::abs(at.y() - s.at.y());
        if (dx <= tol && (!vert || dx < vert->dist)) vert = GLine{Guide{GuideKind::Vertical, s.tag, s.at, 0}, s.at, Point2(0, 1), dx};
        if (dy <= tol && (!hor || dy < hor->dist)) hor = GLine{Guide{GuideKind::Horizontal, s.tag, s.at, 0}, s.at, Point2(1, 0), dy};
    }
    for (const auto& sg : segments) {
        const auto f = perpendicularFoot(at, sg.a, sg.b);
        if (!f) continue;
        const double t = f->second;
        if (t >= 0 && t <= 1) continue;
        const double d = (f->first - at).norm();
        if (d > tol || (ext && d >= ext->dist)) continue;
        ext = GLine{Guide{GuideKind::Extension, sg.tag, t < 0 ? sg.a : sg.b, t}, sg.a, Point2((sg.b - sg.a).normalized()), d};
    }
}

}

std::optional<Inference> inferAt(const std::vector<Source>& sources, const std::vector<Segment>& segments, const Point2& at, double tol) {
    std::optional<GLine> vert, hor, ext;
    nearestGuides(sources, segments, at, tol, vert, hor, ext);
    const std::pair<std::optional<GLine>*, std::optional<GLine>*> pairs[] = {{&vert, &hor}, {&ext, &vert}, {&ext, &hor}};
    for (const auto& [u, v] : pairs) {
        if (!*u || !*v) continue;
        const auto x = cross(**u, **v);
        if (!x || (*x - at).norm() > 2 * tol) continue;
        Inference r;
        r.point = *x;
        for (const GLine* g : {&**u, &**v}) {
            Guide gd = g->g;
            if (gd.kind == GuideKind::Extension) {
                const auto& sg = *std::find_if(segments.begin(), segments.end(), [&](const Segment& s) { return s.tag == gd.tag; });
                if (const auto f = perpendicularFoot(*x, sg.a, sg.b)) gd.at = f->second;
            }
            r.guides.push_back(gd);
        }
        return r;
    }
    const GLine* best = nullptr;
    for (const auto* g : {&vert, &hor, &ext})
        if (*g && (!best || (*g)->dist < best->dist)) best = &**g;
    if (!best) return std::nullopt;
    Inference r;
    r.point = best->p + (at - best->p).dot(best->dir) * best->dir;
    Guide gd = best->g;
    if (gd.kind == GuideKind::Extension) {
        const auto& sg = *std::find_if(segments.begin(), segments.end(), [&](const Segment& s) { return s.tag == gd.tag; });
        if (const auto f = perpendicularFoot(r.point, sg.a, sg.b)) gd.at = f->second;
    }
    r.guides.push_back(gd);
    return r;
}

std::optional<OnSegment> guideOnSegment(const Point2& a, const Point2& b, const Point2& p, const std::vector<Source>& sources,
                                        const std::vector<Segment>& segments, int skip, double tol) {
    const Point2 ab = b - a;
    const double len = ab.norm();
    if (!(len > 0)) return std::nullopt;
    const GLine seg{Guide{}, a, Point2(ab / len), 0};
    std::vector<Segment> others;
    for (const auto& s : segments)
        if (s.tag != skip) others.push_back(s);
    std::optional<GLine> vert, hor, ext;
    nearestGuides(sources, others, p, tol, vert, hor, ext);
    std::optional<OnSegment> best;
    double bestD = INF;
    for (const auto* g : {&vert, &hor, &ext}) {
        if (!*g) continue;
        const auto x = cross(seg, **g);
        if (!x) continue;
        const double share = (*x - a).dot(ab) / (len * len);
        const double d = (*x - p).norm();
        if (share < 0 || share > 1 || d > tol || d >= bestD) continue;
        Guide gd = (*g)->g;
        if (gd.kind == GuideKind::Extension) {
            const auto& sg = *std::find_if(others.begin(), others.end(), [&](const Segment& s) { return s.tag == gd.tag; });
            if (const auto f = perpendicularFoot(*x, sg.a, sg.b)) gd.at = f->second;
        }
        best = OnSegment{*x, share, gd};
        bestD = d;
    }
    return best;
}

std::vector<Point2> tangentPoints(const Point2& f, const Point2& c, double r) {
    const Point2 v = f - c;
    const double d = v.norm();
    if (!(r > 0) || !(d > r)) return {};
    const double phi = std::atan2(v.y(), v.x()), beta = std::acos(r / d);
    return {Point2(c + r * Point2(std::cos(phi + beta), std::sin(phi + beta))), Point2(c + r * Point2(std::cos(phi - beta), std::sin(phi - beta)))};
}

std::optional<std::pair<Point2, double>> perpendicularFoot(const Point2& f, const Point2& a, const Point2& b) {
    const Point2 ab = b - a;
    const double l2 = ab.squaredNorm();
    if (!(l2 > 0)) return std::nullopt;
    const double t = (f - a).dot(ab) / l2;
    return std::pair{Point2(a + t * ab), t};
}

bool angleOnArc(double angle, double start, double end) {
    constexpr double TWO_PI = 2 * std::numbers::pi;
    double e = end;
    while (e <= start) e += TWO_PI;
    double a = angle;
    while (a < start) a += TWO_PI;
    while (a >= start + TWO_PI) a -= TWO_PI;
    return a <= e + 1e-12;
}

std::optional<RayHit> onRay(const Point2& origin, const Point2& dir, const Point2& cursor, const std::vector<Source>& vertices,
                            const std::vector<Source>& sources, const std::vector<Segment>& segments, double tol) {
    const double lc = std::max(0.0, (cursor - origin).dot(dir));
    std::optional<RayHit> best;
    double bestD = INF;
    auto offer = [&](RayHit h, double lambda) {
        if (lambda < 0) return;
        const double d = std::abs(lambda - lc);
        if (d > tol || d >= bestD) return;
        best = h;
        bestD = d;
    };
    for (const auto& v : vertices) {
        const double lambda = (v.at - origin).dot(dir);
        const Point2 q = origin + lambda * dir;
        if ((v.at - q).norm() <= tol) offer(RayHit{RayHit::Kind::Vertex, q, v.tag, 0}, lambda);
    }
    for (const auto& s : sources) {
        const double lambda = (s.at - origin).dot(dir);
        if (lambda <= 1e-9) continue;
        offer(RayHit{RayHit::Kind::Projection, Point2(origin + lambda * dir), s.tag, 0}, lambda);
    }
    const GLine ray{Guide{}, origin, dir, 0};
    for (const auto& sg : segments) {
        const Point2 ab = sg.b - sg.a;
        if (!(ab.norm() > 0)) continue;
        const auto x = cross(ray, GLine{Guide{}, sg.a, Point2(ab.normalized()), 0});
        if (!x) continue;
        const double share = (*x - sg.a).dot(ab) / ab.squaredNorm();
        const bool on = share >= 0 && share <= 1;
        offer(RayHit{on ? RayHit::Kind::Line : RayHit::Kind::Extension, *x, sg.tag, share}, (*x - origin).dot(dir));
    }
    return best;
}

const char* guideHintKey(GuideKind k) {
    switch (k) {
        case GuideKind::Vertical: return "ui.snap.vertical";
        case GuideKind::Horizontal: return "ui.snap.horizontal";
        case GuideKind::Extension: return "ui.snap.extension";
    }
    return "";
}

const char* guideCoord(GuideKind k) {
    switch (k) {
        case GuideKind::Vertical: return "x";
        case GuideKind::Horizontal: return "y";
        case GuideKind::Extension: return "";
    }
    return "";
}

const char* rayAxis(const Point2& dir) {
    if (std::abs(std::abs(dir.x()) - 1) <= AXIS_TOL) return "x";
    if (std::abs(std::abs(dir.y()) - 1) <= AXIS_TOL) return "y";
    return "";
}

}
