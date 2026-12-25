// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_geom/constants.h"
#include "base_geom/math.h"
#include "base_geom/tolerance.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

namespace construe::geom2 {

inline double cross2(const Vec2& a, const Vec2& b) { return a.x() * b.y() - a.y() * b.x(); }

inline Vec2 perp(const Vec2& v) { return {-v.y(), v.x()}; }

inline double angleOf(const Vec2& v) { return std::atan2(v.y(), v.x()); }
inline double angleOf(const Point2& c, const Point2& p) { return std::atan2(p.y() - c.y(), p.x() - c.x()); }

inline double normalizeAngle0To2Pi(double a) {
    a = std::fmod(a, TWO_PI);
    if (a < 0) a += TWO_PI;
    if (a >= TWO_PI) a -= TWO_PI;
    return a;
}

inline double normalizeAngleSym(double a) {
    a = std::fmod(a, TWO_PI);
    if (a <= -PI) a += TWO_PI;
    if (a > PI) a -= TWO_PI;
    return a;
}

inline double ccwSweep(double from, double to) { return normalizeAngle0To2Pi(to - from); }
inline double ccwSweepPositive(double from, double to) {
    const double s = ccwSweep(from, to);
    return s <= 0 ? TWO_PI : s;
}

inline double ccwAngle(const Vec2& u, const Vec2& v) {
    const double a = std::atan2(cross2(u, v), u.dot(v));
    return a < 0 ? a + TWO_PI : a;
}

inline double sweepFromSinCos(double y, double x) {
    const double t = std::atan2(y, x);
    return t <= 0 ? t + TWO_PI : t;
}

inline double arcSweep(const Point2& c, const Point2& s, const Point2& e) {
    const Vec2 a = s - c, b = e - c;
    return sweepFromSinCos(cross2(a, b), a.dot(b));
}

inline bool onArc(const Point2& c, const Point2& s, double sweep, const Point2& X, double angTol) {
    const double phi = ccwAngle(s - c, X - c);
    return phi <= sweep + angTol || phi >= TWO_PI - angTol;
}

inline double distToSegment(const Point2& p, const Point2& a, const Point2& b) {
    const Vec2 d = b - a;
    const double l2 = d.squaredNorm();
    const double t = l2 > 0 ? std::clamp((p - a).dot(d) / l2, 0.0, 1.0) : 0.0;
    return (p - (a + t * d)).norm();
}

inline double distToLine(const Point2& p, const Point2& a, const Point2& b) {
    const Vec2 d = b - a;
    const double l = d.norm();
    if (l <= 0) return (p - a).norm();
    return std::abs(cross2(p - a, d)) / l;
}

inline std::optional<Point2> lineLine(const Point2& p1, const Vec2& d1, const Point2& p2, const Vec2& d2,
                                      double parallelTol) {
    const double den = cross2(d1, d2);
    if (std::abs(den) <= parallelTol) return std::nullopt;
    return p1 + cross2(p2 - p1, d2) / den * d1;
}

inline std::vector<Point2> lineCircle(const Point2& a, const Vec2& d, const Point2& c, double R, double tol) {
    const Point2 f = a + (c - a).dot(d) * d;
    const double dist = (c - f).norm();
    if (std::abs(dist - R) <= tol) return {f};
    if (dist > R) return {};
    const double h = std::sqrt(R * R - dist * dist);
    return {f - h * d, f + h * d};
}

inline std::vector<Point2> circleCircle(const Point2& c1, double r1, const Point2& c2, double r2, double tol) {
    const Vec2 v = c2 - c1;
    const double d = v.norm();
    if (d <= tol) return {};
    if (std::abs(d - (r1 + r2)) <= tol || std::abs(d - std::abs(r1 - r2)) <= tol) {
        const double sgn = std::abs(d - (r1 + r2)) <= tol ? 1.0 : (r1 >= r2 ? 1.0 : -1.0);
        return {c1 + sgn * r1 * v / d};
    }
    if (d > r1 + r2 || d < std::abs(r1 - r2)) return {};
    const double a = (r1 * r1 - r2 * r2 + d * d) / (2 * d);
    const double h = std::sqrt(std::max(0.0, r1 * r1 - a * a));
    const Point2 m = c1 + a * v / d;
    const Vec2 n = perp(v / d);
    return {m + h * n, m - h * n};
}

inline double signedArea(const std::vector<Point2>& p) {
    double a = 0;
    for (size_t i = 0; i < p.size(); ++i) {
        const Point2& u = p[i];
        const Point2& v = p[(i + 1) % p.size()];
        a += u.x() * v.y() - v.x() * u.y();
    }
    return a / 2;
}

inline double circularSegmentArea(double r, double sweep) { return r * r / 2 * (sweep - std::sin(sweep)); }

inline bool pointInPolygon(const std::vector<Point2>& poly, const Point2& q) {
    bool inside = false;
    for (size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++)
        if ((poly[i].y() > q.y()) != (poly[j].y() > q.y()) &&
            q.x() < (poly[j].x() - poly[i].x()) * (q.y() - poly[i].y()) / (poly[j].y() - poly[i].y()) + poly[i].x())
            inside = !inside;
    return inside;
}

inline bool segmentsCross(const Point2& a, const Point2& b, const Point2& c, const Point2& d) {
    auto side = [](const Point2& o, const Point2& p, const Point2& q) {
        return (p.x() - o.x()) * (q.y() - o.y()) - (p.y() - o.y()) * (q.x() - o.x());
    };
    const double d1 = side(c, d, a), d2 = side(c, d, b), d3 = side(a, b, c), d4 = side(a, b, d);
    return ((d1 > 0) != (d2 > 0)) && ((d3 > 0) != (d4 > 0)) && d1 != 0 && d2 != 0 && d3 != 0 && d4 != 0;
}

inline bool isZeroVec(const Vec2& v) { return v.norm() < DEGENERATE_EPS; }

}
