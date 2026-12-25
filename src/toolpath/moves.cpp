// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "toolpath/moves.h"

#include "base_geom/constants.h"

#include <algorithm>
#include <cmath>

namespace construe::toolpath {

namespace {

struct ArcGeom {
    double r = 0, a0 = 0, sweep = 0;
};

bool turningPlane(const Move& mv, const Point3&) { return mv.planeXZ; }

Point2 planar(const Point3& p, bool xz) { return xz ? Point2(p.x(), p.z()) : Point2(p.x(), p.y()); }

ArcGeom arcOf(const Point2& a, const Point2& b, const Point2& c, bool cw) {
    ArcGeom g;
    g.r = (a - c).norm();
    g.a0 = std::atan2(a.y() - c.y(), a.x() - c.x());
    const double a1 = std::atan2(b.y() - c.y(), b.x() - c.x());
    double s = a1 - g.a0;
    if (cw) {
        while (s >= 0) s -= TWO_PI;
    } else {
        while (s <= 0) s += TWO_PI;
    }
    if ((a - b).norm() < 1e-9) s = cw ? -TWO_PI : TWO_PI;
    g.sweep = s;
    return g;
}

double arcLength(const Move& mv, const Point3& from) {
    const bool xz = turningPlane(mv, from);
    const ArcGeom g = arcOf(planar(from, xz), planar(mv.to, xz), planar(mv.center, xz), mv.kind == MoveKind::ArcCw);
    const double along = xz ? mv.to.y() - from.y() : mv.to.z() - from.z();
    return std::hypot(g.r * std::abs(g.sweep), along);
}

}

PathStats pathStats(const Toolpath& p, const Point3& start, const Motion& m) {
    PathStats s;
    Point3 at = start;
    double feed = 0;
    bool perRev = false;
    auto feedRate = [&](double f, bool rev) {
        const double v = rev ? f * m.rpmForPerRev : f;
        return std::min(v > 0 ? v : m.feedMax, m.feedMax);
    };
    for (const auto& mv : p.moves) {
        switch (mv.kind) {
            case MoveKind::Rapid: {
                const double l = (mv.to - at).norm();
                s.rapidLength += l;
                s.time += l / m.rapid * 60;
                at = mv.to;
                break;
            }
            case MoveKind::Feed: {
                if (mv.feed > 0) feed = mv.feed, perRev = mv.feedPerRev;
                const double l = (mv.to - at).norm();
                s.cutLength += l;
                s.time += l / feedRate(feed, perRev) * 60;
                at = mv.to;
                break;
            }
            case MoveKind::ArcCw:
            case MoveKind::ArcCcw: {
                if (mv.feed > 0) feed = mv.feed, perRev = mv.feedPerRev;
                const double l = arcLength(mv, at);
                s.cutLength += l;
                s.time += l / feedRate(feed, perRev) * 60;
                at = mv.to;
                break;
            }
            case MoveKind::Cycle: {
                if (mv.feed > 0) feed = mv.feed, perRev = mv.feedPerRev;
                const Point3 above(mv.to.x(), mv.to.y(), at.z());
                const double lxy = (above - at).norm();
                const double toR = std::abs(at.z() - mv.cycle.retract);
                const double depth = std::abs(mv.cycle.retract - mv.cycle.bottom);
                double cut = depth;
                double rapids = lxy + toR + depth;
                if (mv.cycle.kind == DrillCycle::Kind::Peck && mv.cycle.peck > 0) {
                    const int n = int(std::ceil(depth / mv.cycle.peck - 1e-9));
                    for (int i = 1; i < n; ++i) rapids += 2 * i * mv.cycle.peck;
                }
                double f = feedRate(feed, perRev);
                if (mv.cycle.kind == DrillCycle::Kind::Tap) {
                    cut = 2 * depth;
                    rapids -= depth;
                }
                s.rapidLength += rapids;
                s.cutLength += cut;
                s.time += rapids / m.rapid * 60 + cut / f * 60 + mv.cycle.dwell;
                at = Point3(mv.to.x(), mv.to.y(), at.z());
                break;
            }
            case MoveKind::ToolChange:
                ++s.toolChanges;
                s.time += m.toolChange;
                break;
            default:
                break;
        }
    }
    return s;
}

std::vector<TravelIssue> checkTravel(const Toolpath& p, const BBox3& travel, const Vec3& offset) {
    std::vector<TravelIssue> out;
    auto check = [&](size_t i, const Point3& q) {
        const Point3 w = q + offset;
        for (int a = 0; a < 3; ++a)
            if (w[a] < travel.min()[a] - 1e-9 || w[a] > travel.max()[a] + 1e-9) {
                if (std::none_of(out.begin(), out.end(), [&](const TravelIssue& t) { return t.move == i && t.axis == a; }))
                    out.push_back({i, a, w[a]});
            }
    };
    Point3 at = Point3::Zero();
    bool started = false;
    for (size_t i = 0; i < p.moves.size(); ++i) {
        const Move& mv = p.moves[i];
        switch (mv.kind) {
            case MoveKind::Rapid:
            case MoveKind::Feed:
                check(i, mv.to);
                at = mv.to, started = true;
                break;
            case MoveKind::ArcCw:
            case MoveKind::ArcCcw: {
                check(i, mv.to);
                if (started) {
                    const ArcGeom g = arcOf(Point2(at.x(), at.y()), Point2(mv.to.x(), mv.to.y()), Point2(mv.center.x(), mv.center.y()),
                                            mv.kind == MoveKind::ArcCw);
                    for (int q = 0; q < 4; ++q) {
                        const double ang = q * PI / 2;
                        double d = ang - g.a0;
                        if (g.sweep > 0) {
                            while (d < 0) d += TWO_PI;
                            if (d > g.sweep) continue;
                        } else {
                            while (d > 0) d -= TWO_PI;
                            if (d < g.sweep) continue;
                        }
                        check(i, Point3(mv.center.x() + g.r * std::cos(ang), mv.center.y() + g.r * std::sin(ang), mv.to.z()));
                    }
                }
                at = mv.to, started = true;
                break;
            }
            case MoveKind::Cycle:
                check(i, Point3(mv.to.x(), mv.to.y(), mv.cycle.bottom));
                check(i, Point3(mv.to.x(), mv.to.y(), std::max(mv.cycle.retract, at.z())));
                at = Point3(mv.to.x(), mv.to.y(), at.z()), started = true;
                break;
            default:
                break;
        }
    }
    return out;
}

std::vector<Segment> expand(const Toolpath& p, const Point3& start, double chord) {
    std::vector<Segment> out;
    Point3 at = start;
    chord = std::max(chord, 1e-4);
    for (size_t i = 0; i < p.moves.size(); ++i) {
        const Move& mv = p.moves[i];
        switch (mv.kind) {
            case MoveKind::Rapid:
            case MoveKind::Feed:
                out.push_back({at, mv.to, mv.kind == MoveKind::Rapid, mv.role, i});
                at = mv.to;
                break;
            case MoveKind::ArcCw:
            case MoveKind::ArcCcw: {
                const bool xz = turningPlane(mv, at);
                const ArcGeom g = arcOf(planar(at, xz), planar(mv.to, xz), planar(mv.center, xz), mv.kind == MoveKind::ArcCw);
                const double step = g.r > chord ? 2 * std::acos(1 - chord / g.r) : PI / 2;
                const int n = std::max(2, int(std::ceil(std::abs(g.sweep) / step)));
                const Point2 c = planar(mv.center, xz);
                Point3 prev = at;
                for (int k = 1; k <= n; ++k) {
                    const double t = double(k) / n;
                    const double ang = g.a0 + g.sweep * t;
                    Point3 q;
                    if (xz) {
                        q = Point3(c.x() + g.r * std::cos(ang), at.y() + (mv.to.y() - at.y()) * t, c.y() + g.r * std::sin(ang));
                    } else {
                        q = Point3(c.x() + g.r * std::cos(ang), c.y() + g.r * std::sin(ang), at.z() + (mv.to.z() - at.z()) * t);
                    }
                    if (k == n) q = mv.to;
                    out.push_back({prev, q, false, mv.role, i});
                    prev = q;
                }
                at = mv.to;
                break;
            }
            case MoveKind::Cycle: {
                const Point3 above(mv.to.x(), mv.to.y(), at.z());
                const Point3 r(mv.to.x(), mv.to.y(), mv.cycle.retract);
                const Point3 bottom(mv.to.x(), mv.to.y(), mv.cycle.bottom);
                out.push_back({at, above, true, MoveRole::Link, i});
                out.push_back({above, r, true, MoveRole::Approach, i});
                out.push_back({r, bottom, false, MoveRole::Cut, i});
                out.push_back({bottom, above, true, MoveRole::Retract, i});
                at = above;
                break;
            }
            default:
                break;
        }
    }
    return out;
}

}
