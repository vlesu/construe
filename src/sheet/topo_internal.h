// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "sheet/sheet.h"

#include "base_geom/geom2.h"
#include "kernel/algorithms.h"
#include "kernel/kernel_fwd.h"
#include "kernel/queries.h"
#include "kernel/shape.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace construe::sheet::detail {

spline::Curve ellipseNurbs(const kernel::Segment3& s, const Vec3& normal, bool full, const Transform3& toFlat);

inline bool parallelDirs(const Vec3& a, const Vec3& b) { return 1 - std::abs(a.normalized().dot(b.normalized())) <= SHEET_REC_ANGLE; }
inline bool perpendicularDirs(const Vec3& a, const Vec3& b) { return std::abs(a.normalized().dot(b.normalized())) <= SHEET_REC_ANGLE; }

inline std::optional<std::vector<Loop>> chainLoops(std::vector<Seg> segs) {
    std::vector<Loop> loops;
    std::vector<bool> used(segs.size(), false);
    auto start = [](const Seg& s) { return s.rev ? s.b : s.a; };
    auto end = [](const Seg& s) { return s.rev ? s.a : s.b; };
    for (size_t i = 0; i < segs.size(); ++i) {
        if (used[i]) continue;
        used[i] = true;
        Loop l = {segs[i]};
        if (segs[i].kind == Seg::Kind::Circle) {
            loops.push_back(std::move(l));
            continue;
        }
        const Point2 first = start(segs[i]);
        Point2 cur = end(segs[i]);
        while ((cur - first).norm() > SHEET_REC_TOL) {
            bool found = false;
            for (size_t j = 0; j < segs.size() && !found; ++j) {
                if (used[j] || segs[j].kind == Seg::Kind::Circle) continue;
                Seg s = segs[j];
                if ((s.a - cur).norm() <= SHEET_REC_TOL) {
                    s.rev = false;
                } else if ((s.b - cur).norm() <= SHEET_REC_TOL) {
                    if (s.kind == Seg::Kind::Line) std::swap(s.a, s.b);
                    else s.rev = true;
                } else {
                    continue;
                }
                used[j] = true;
                found = true;
                cur = end(s);
                l.push_back(s);
            }
            if (!found) return std::nullopt;
        }
        loops.push_back(std::move(l));
    }
    return loops;
}

inline double loopArea(const Loop& l) {
    if (l.size() == 1 && l[0].kind == Seg::Kind::Circle) return std::numbers::pi * l[0].r * l[0].r;
    std::vector<Point2> pts;
    for (const auto& s : l) {
        const Point2 a = s.rev ? s.b : s.a;
        pts.push_back(a);
        if (s.kind == Seg::Kind::Arc) {
            const double a0 = std::atan2(s.a.y() - s.c.y(), s.a.x() - s.c.x());
            double a1 = std::atan2(s.b.y() - s.c.y(), s.b.x() - s.c.x());
            if (a1 <= a0) a1 += 2 * std::numbers::pi;
            const double am = (a0 + a1) / 2;
            pts.push_back(s.c + s.r * Vec2(std::cos(am), std::sin(am)));
        }
    }
    double A = 0;
    for (size_t i = 0; i < pts.size(); ++i) {
        const Point2& p = pts[i];
        const Point2& q = pts[(i + 1) % pts.size()];
        A += p.x() * q.y() - q.x() * p.y();
    }
    return std::abs(A) / 2;
}

struct Topo {
    const kernel::Kernel& k;
    const kernel::Shape& s;
    kernel::CanonicalTopology ct;
    std::vector<kernel::SurfaceInfo> surf;
    std::vector<std::vector<int>> faceLE;
    std::vector<std::set<int>> neighbours;

    Topo(const kernel::Kernel& kk, const kernel::Shape& ss);
    int faces() const { return int(surf.size()); }
    int other(int le, int f) const {
        const auto [a, b] = ct.logicalEdges[size_t(le)].faces;
        return a == f ? b : a;
    }
    std::vector<Point3> vertices(int f) const;
};

inline Plane planeOf(const Transform3& F) {
    Plane p;
    p.origin = F * Vec3(0, 0, 0);
    p.x = F.linear() * Vec3::UnitX();
    p.y = F.linear() * Vec3::UnitY();
    p.normal = F.linear() * Vec3::UnitZ();
    return p;
}

inline Point2 startOf(const Seg& s) { return s.rev ? s.b : s.a; }
inline Point2 endOf(const Seg& s) { return s.rev ? s.a : s.b; }
inline double signedArea(const Loop& l) {
    if (l.size() == 1 && l[0].kind == Seg::Kind::Circle) return 1;
    std::vector<Point2> pts;
    double arcs = 0;
    for (const auto& s : l) {
        pts.push_back(startOf(s));
        if (s.kind == Seg::Kind::Arc) {
            const double a0 = std::atan2(s.a.y() - s.c.y(), s.a.x() - s.c.x());
            double a1 = std::atan2(s.b.y() - s.c.y(), s.b.x() - s.c.x());
            if (a1 <= a0) a1 += 2 * std::numbers::pi;
            const double seg = geom2::circularSegmentArea(s.r, a1 - a0);
            arcs += s.rev ? -seg : seg;
        }
    }
    return geom2::signedArea(pts) + arcs;
}
inline void normalizeLoop(Loop& l) {
    if (l.size() == 1 && l[0].kind == Seg::Kind::Circle) return;
    if (signedArea(l) < 0) {
        std::reverse(l.begin(), l.end());
        for (auto& s : l) {
            if (s.kind == Seg::Kind::Line) std::swap(s.a, s.b);
            else s.rev = !s.rev;
        }
    }
    auto key = [](const Point2& p) { return std::pair{std::round(p.x() / SHEET_REC_TOL), std::round(p.y() / SHEET_REC_TOL)}; };
    size_t best = 0;
    for (size_t i = 1; i < l.size(); ++i)
        if (key(startOf(l[i])) < key(startOf(l[best]))) best = i;
    std::rotate(l.begin(), l.begin() + long(best), l.end());
}

inline Seg lineSeg(const Point2& a, const Point2& b, const std::string& lab) {
    Seg s;
    s.kind = Seg::Kind::Line, s.a = a, s.b = b, s.label = lab;
    return s;
}
inline Region rect(const Point2& o, const Vec2& dir, const Vec2& out, double w0, double w1, double s0, double s1, const std::string& l0,
            const std::string& l1, const std::string& lw0, const std::string& lw1) {
    auto P = [&](double w, double s) { return Point2(o + w * dir + s * out); };
    Region r;
    r.outer = {lineSeg(P(w0, s0), P(w1, s0), l0), lineSeg(P(w1, s0), P(w1, s1), lw1), lineSeg(P(w1, s1), P(w0, s1), l1),
               lineSeg(P(w0, s1), P(w0, s0), lw0)};
    return r;
}
inline Region circleRegion(const Point2& c, double r, const std::string& lab) {
    Region g;
    Seg s;
    s.kind = Seg::Kind::Circle, s.c = c, s.r = r, s.label = lab;
    g.outer = {s};
    return g;
}

inline std::vector<std::pair<double, double>> insideIntervals(const Piece& p, const Point2& o, const Vec2& dir) {
    std::vector<double> t = lineCrossings(p.region, o, dir);
    for (const auto& op : p.ops) {
        auto x = lineCrossings(op.region, o, dir);
        t.insert(t.end(), x.begin(), x.end());
    }
    std::sort(t.begin(), t.end());
    std::vector<std::pair<double, double>> out;
    for (size_t i = 0; i + 1 < t.size(); ++i) {
        if (t[i + 1] - t[i] <= SHEET_JOIN_TOL) continue;
        const double mid = (t[i] + t[i + 1]) / 2;
        if (!insidePiece(p, o + mid * dir, 0)) continue;
        if (!out.empty() && std::abs(out.back().second - t[i]) <= SHEET_JOIN_TOL) out.back().second = t[i + 1];
        else out.push_back({t[i], t[i + 1]});
    }
    return out;
}
inline std::optional<std::pair<double, double>> longestInside(const Piece& p, const Point2& o, const Vec2& dir) {
    std::optional<std::pair<double, double>> best;
    for (const auto& iv : insideIntervals(p, o, dir))
        if (!best || iv.second - iv.first > best->second - best->first) best = iv;
    return best;
}

}
