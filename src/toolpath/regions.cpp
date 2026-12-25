// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "toolpath/operations.h"
#include "toolpath/toolpath_internal.h"

#include "base_geom/constants.h"
#include "base_geom/geom2.h"
#include "kernel/kernel_projection.h"
#include "kernel/queries.h"

#include <clipper2/clipper.h>

#include <algorithm>
#include <cmath>

namespace construe::toolpath {

namespace {

namespace C2 = Clipper2Lib;

C2::PathsD toPaths(const std::vector<Loop>& loops) {
    C2::PathsD out;
    for (const auto& l : loops) {
        C2::PathD p;
        p.reserve(l.size());
        for (const auto& q : l) p.emplace_back(q.x(), q.y());
        if (p.size() >= 3) out.push_back(std::move(p));
    }
    return out;
}

std::vector<Loop> fromPaths(const C2::PathsD& paths) {
    std::vector<Loop> out;
    for (const auto& p : paths) {
        Loop l;
        for (const auto& q : p) l.emplace_back(q.x, q.y);
        if (l.size() >= 3 && std::abs(geom2::signedArea(l)) > TOOLPATH_MIN_AREA) out.push_back(std::move(l));
    }
    return normalizeLoops(std::move(out));
}

}

std::vector<Loop> normalizeLoops(std::vector<Loop> loops) {
    for (size_t i = 0; i < loops.size(); ++i) {
        int depth = 0;
        for (size_t j = 0; j < loops.size(); ++j)
            if (i != j && geom2::pointInPolygon(loops[j], loops[i][0])) ++depth;
        const bool ccw = geom2::signedArea(loops[i]) > 0;
        if (ccw != (depth % 2 == 0)) std::reverse(loops[i].begin(), loops[i].end());
    }
    for (auto& l : loops) {
        size_t k = 0;
        for (size_t i = 1; i < l.size(); ++i)
            if (l[i].y() < l[k].y() - 1e-12 || (std::abs(l[i].y() - l[k].y()) <= 1e-12 && l[i].x() < l[k].x())) k = i;
        std::rotate(l.begin(), l.begin() + std::ptrdiff_t(k), l.end());
    }
    std::stable_sort(loops.begin(), loops.end(), [](const Loop& a, const Loop& b) {
        const double aa = std::abs(geom2::signedArea(a)), ab = std::abs(geom2::signedArea(b));
        if (std::abs(aa - ab) > 1e-9) return aa > ab;
        if (a[0].y() != b[0].y()) return a[0].y() < b[0].y();
        return a[0].x() < b[0].x();
    });
    return loops;
}

std::vector<Loop> offsetLoops(const std::vector<Loop>& loops, double delta) {
    const C2::PathsD unified = C2::Union(toPaths(loops), C2::FillRule::EvenOdd, TOOLPATH_DECIMALS);
    if (std::abs(delta) < 1e-12) return fromPaths(unified);
    return fromPaths(C2::InflatePaths(unified, delta, C2::JoinType::Round, C2::EndType::Polygon, 2.0, TOOLPATH_DECIMALS, TOOLPATH_ARC_TOL));
}

std::vector<Loop> subtractLoops(const std::vector<Loop>& a, const std::vector<Loop>& b) {
    return fromPaths(C2::Difference(toPaths(a), toPaths(b), C2::FillRule::NonZero, TOOLPATH_DECIMALS));
}

std::vector<Loop> unionLoops(const std::vector<Loop>& a) { return fromPaths(C2::Union(toPaths(a), C2::FillRule::NonZero, TOOLPATH_DECIMALS)); }

double regionArea(const std::vector<Loop>& loops) {
    double s = 0;
    for (const auto& l : loops) s += geom2::signedArea(l);
    return s;
}

std::vector<Point2> curvePoints2(const kernel::Curve2& c, double chord) {
    std::vector<Point2> out;
    auto arcPts = [&](const Point2& ctr, double r, double a0, double sweep) {
        const double step = r > chord ? 2 * std::acos(std::max(-1.0, 1 - chord / r)) : PI / 4;
        const int n = std::max(4, int(std::ceil(std::abs(sweep) / std::max(step, 1e-3))));
        for (int k = 0; k <= n; ++k) {
            const double a = a0 + sweep * k / n;
            out.emplace_back(ctr.x() + r * std::cos(a), ctr.y() + r * std::sin(a));
        }
    };
    switch (c.kind) {
        case kernel::Curve2::Kind::Line:
            out = {c.p1, c.p2};
            break;
        case kernel::Curve2::Kind::Arc: {
            const double a0 = std::atan2(c.start.y() - c.center.y(), c.start.x() - c.center.x());
            const double a1 = std::atan2(c.end.y() - c.center.y(), c.end.x() - c.center.x());
            double sw = a1 - a0;
            while (sw <= 0) sw += TWO_PI;
            arcPts(c.center, c.radius, a0, sw);
            out.front() = c.start, out.back() = c.end;
            break;
        }
        case kernel::Curve2::Kind::Circle:
            arcPts(c.center, c.radius, 0, TWO_PI);
            break;
        case kernel::Curve2::Kind::Ellipse:
        case kernel::Curve2::Kind::EllipseArc: {
            const int n = 64;
            const double ca = std::cos(c.angle), sa = std::sin(c.angle);
            for (int k = 0; k <= n; ++k) {
                const double t = TWO_PI * k / n;
                const double x = c.radius * std::cos(t), y = c.minor * std::sin(t);
                out.emplace_back(c.center.x() + x * ca - y * sa, c.center.y() + x * sa + y * ca);
            }
            break;
        }
        case kernel::Curve2::Kind::Spline: {
            const spline::Flat f = spline::expand(c.spline);
            const int n = 48;
            for (int k = 0; k <= n; ++k) out.push_back(spline::eval(f, f.a + (f.b - f.a) * k / n));
            break;
        }
        case kernel::Curve2::Kind::Point:
            break;
    }
    return out;
}

std::vector<Loop> chainLoops(const std::vector<std::vector<Point2>>& pieces, double tol) {
    std::vector<Loop> loops;
    std::vector<bool> used(pieces.size(), false);
    for (size_t s = 0; s < pieces.size(); ++s) {
        if (used[s] || pieces[s].size() < 2) continue;
        used[s] = true;
        Loop l = pieces[s];
        bool closed = (l.front() - l.back()).norm() <= tol;
        while (!closed) {
            bool grown = false;
            for (size_t j = 0; j < pieces.size() && !grown; ++j) {
                if (used[j] || pieces[j].size() < 2) continue;
                if ((pieces[j].front() - l.back()).norm() <= tol) {
                    l.insert(l.end(), pieces[j].begin() + 1, pieces[j].end());
                    used[j] = grown = true;
                } else if ((pieces[j].back() - l.back()).norm() <= tol) {
                    l.insert(l.end(), pieces[j].rbegin() + 1, pieces[j].rend());
                    used[j] = grown = true;
                }
            }
            if (!grown) break;
            closed = (l.front() - l.back()).norm() <= tol;
        }
        if (!closed) continue;
        l.pop_back();
        if (l.size() >= 3) loops.push_back(std::move(l));
    }
    return loops;
}

Result<std::vector<Loop>> sliceRegions(const kernel::Kernel& k, const kernel::Shape& s, double z, double chord) {
    Plane pl;
    pl.origin = Point3(0, 0, z);
    auto cs = kernel::projection(k).planeSection(s, pl, false);
    if (!cs) return cs.error();
    std::vector<std::vector<Point2>> pieces;
    for (const auto& c : *cs) pieces.push_back(curvePoints2(c, chord));
    return fromPaths(C2::Union(toPaths(chainLoops(pieces, TOOLPATH_CHAIN_TOL)), C2::FillRule::EvenOdd, TOOLPATH_DECIMALS));
}

}
