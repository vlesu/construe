// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "toolpath/operations.h"
#include "toolpath/toolpath_internal.h"

#include "base_geom/constants.h"
#include "base_geom/geom2.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace construe::toolpath {

namespace {

struct Writer {
    Toolpath p;
    Point3 at = Point3(0, 0, std::numeric_limits<double>::quiet_NaN());

    void rapid(const Point3& q, MoveRole role = MoveRole::Link) {
        Move m;
        m.kind = MoveKind::Rapid;
        m.role = role;
        m.to = q;
        p.moves.push_back(m);
        at = q;
    }
    void feed(const Point3& q, double f, MoveRole role = MoveRole::Cut, int comp = 0) {
        Move m;
        m.kind = MoveKind::Feed;
        m.role = role;
        m.to = q;
        m.feed = f;
        m.compensation = comp;
        p.moves.push_back(m);
        at = q;
    }
    void arc(const Point3& q, const Point3& c, bool cw, double f, MoveRole role = MoveRole::Cut) {
        Move m;
        m.kind = cw ? MoveKind::ArcCw : MoveKind::ArcCcw;
        m.role = role;
        m.to = q;
        m.center = c;
        m.feed = f;
        p.moves.push_back(m);
        at = q;
    }
    void enter(const Point2& xy, double zTop, double z, const Motion2& m) {
        if (std::isnan(at.z()) || at.z() < m.clearance - 1e-9) {
            if (!std::isnan(at.z())) rapid(Point3(at.x(), at.y(), m.clearance), MoveRole::Retract);
        }
        rapid(Point3(xy.x(), xy.y(), m.clearance));
        rapid(Point3(xy.x(), xy.y(), zTop + m.retract), MoveRole::Approach);
        feed(Point3(xy.x(), xy.y(), z), m.plunge, MoveRole::Approach);
    }
    void leave(const Motion2& m) { rapid(Point3(at.x(), at.y(), m.clearance), MoveRole::Retract); }
};

Point3 at3(const Point2& p, double z) { return Point3(p.x(), p.y(), z); }

Loop oriented(Loop l, bool cw) {
    if ((geom2::signedArea(l) < 0) != cw) {
        std::reverse(l.begin() + 1, l.end());
    }
    return l;
}

void followLoop(Writer& w, const Loop& l, double z, double f) {
    for (size_t i = 1; i <= l.size(); ++i) w.feed(at3(l[i % l.size()], z), f);
}

}

std::vector<double> depthLevels(double zTop, double zBottom, double stepdown) {
    if (!(zTop - zBottom > 1e-9)) return {zBottom};
    const int n = std::max(1, int(std::ceil((zTop - zBottom) / std::max(stepdown, 1e-3) - 1e-9)));
    std::vector<double> out;
    for (int i = 1; i <= n; ++i) out.push_back(i == n ? zBottom : zTop - (zTop - zBottom) * i / n);
    return out;
}

Toolpath facing(const BBox2& area, double zTop, double zBottom, double stepdown, double toolDiameter, double stepover, const Motion2& m) {
    Writer w;
    const double r = toolDiameter / 2;
    stepover = std::clamp(stepover, 0.05 * toolDiameter, toolDiameter);
    const double x0 = area.min().x() - r - m.retract, x1 = area.max().x() + r + m.retract;
    const double y0 = area.min().y(), y1 = area.max().y();
    const int n = std::max(1, int(std::ceil((y1 - y0) / stepover - 1e-9)));
    for (double z : depthLevels(zTop, zBottom, stepdown)) {
        w.enter(Point2(x0, y0), zTop, z, m);
        for (int i = 0; i <= n; ++i) {
            const double y = y0 + (y1 - y0) * i / n;
            const bool forward = i % 2 == 0;
            if (i > 0) w.feed(Point3(w.at.x(), y, z), m.feed);
            w.feed(Point3(forward ? x1 : x0, y, z), m.feed);
        }
        w.leave(m);
    }
    return w.p;
}

Toolpath contour(const std::vector<Loop>& loops, const ContourParams& c, const Motion2& m) {
    Writer w;
    const double rough = c.machineCompensation ? c.finish : c.offset + std::max(0.0, c.finish);
    auto pass = [&](double offset, double z, bool comp) {
        for (const auto& l0 : offsetLoops(loops, c.outside ? offset : -offset)) {
            if (geom2::signedArea(l0) < 0) continue;
            const Loop l = oriented(l0, c.outside);
            const Point2 p0 = l[0];
            const Vec2 t = (l[1] - l[0]).normalized();
            const Vec2 n = geom2::perp(t);
            const double R = c.leadRadius;
            const Point2 ctr = p0 + n * R;
            const Point2 s = R > 0 ? Point2(ctr - t * R) : Point2(p0 + n);
            w.enter(s, c.zTop, z, m);
            const int code = comp ? 41 : 0;
            if (R > 0) {
                if (comp) w.feed(at3(s, z), m.feed, MoveRole::Approach, code);
                w.arc(at3(p0, z), at3(ctr, z), false, m.feed, MoveRole::Approach);
            } else {
                w.feed(at3(p0, z), m.feed, MoveRole::Approach, code);
            }
            followLoop(w, l, z, m.feed);
            if (R > 0) w.arc(at3(ctr + t * R, z), at3(ctr, z), false, m.feed, MoveRole::Retract);
            if (comp) w.feed(w.at, m.feed, MoveRole::Retract, 40);
            w.leave(m);
        }
    };
    for (double z : depthLevels(c.zTop, c.zBottom, c.stepdown)) pass(rough, z, c.machineCompensation);
    if (c.finish > 0) pass(c.machineCompensation ? 0 : c.offset, c.zBottom, c.machineCompensation);
    return w.p;
}

Toolpath pocket(const std::vector<Loop>& region, const PocketParams& p, const Motion2& m) {
    Writer w;
    const double inset = p.toolRadius + p.wallStock;
    const std::vector<Loop> first = offsetLoops(region, -inset);
    if (first.empty()) return w.p;
    const double zBottom = p.zBottom + p.floorStock;
    const double step = std::max(p.stepover, 0.01);
    std::vector<Loop> spiral;
    if (p.spiral) {
        std::vector<std::vector<Loop>> rings{first};
        for (int k = 1; k < 10000; ++k) {
            auto next = offsetLoops(first, -step * k);
            if (next.empty()) break;
            rings.push_back(std::move(next));
        }
        if (p.outsideIn) {
            for (const auto& ring : rings)
                for (const auto& l : ring) spiral.push_back(oriented(l, false));
        } else {
            for (auto it = rings.rbegin(); it != rings.rend(); ++it)
                for (const auto& l : *it) spiral.push_back(oriented(l, false));
        }
    }
    BBox2 box;
    for (const auto& l : first)
        for (const auto& q : l) box.extend(q);
    const double rr = p.rampRadius > 0 ? p.rampRadius : p.toolRadius / 2;
    double zPrev = p.zTop;
    for (double z : depthLevels(p.zTop, zBottom, p.stepdown)) {
        if (p.spiral) {
            bool firstLoop = true;
            for (const auto& l : spiral) {
                if (firstLoop) {
                    const Point2 c = l[0] + (l[l.size() / 2] - l[0]) / 2;
                    bool fits = rr > 0 && !p.outsideIn;
                    for (int k = 0; k < 8 && fits; ++k) {
                        const Point2 q = c + rr * Point2(std::cos(k * PI / 4), std::sin(k * PI / 4));
                        int in = 0;
                        for (const auto& fl : first) in += geom2::pointInPolygon(fl, q) ? 1 : 0;
                        fits = in % 2 == 1;
                    }
                    if (fits) {
                        const Point2 s = c + Point2(rr, 0);
                        w.enter(s, p.zTop, zPrev, m);
                        const int turns = std::max(1, int(std::ceil((zPrev - z) / std::max(rr * 0.5, 0.2))));
                        for (int t = 0; t < turns; ++t) {
                            const double za = zPrev - (zPrev - z) * (t + 0.5) / turns, zb = zPrev - (zPrev - z) * (t + 1.0) / turns;
                            w.arc(at3(c - Point2(rr, 0), za), at3(c, za), false, m.plunge, MoveRole::Approach);
                            w.arc(at3(s, zb), at3(c, zb), false, m.plunge, MoveRole::Approach);
                        }
                        w.arc(at3(c - Point2(rr, 0), z), at3(c, z), false, m.feed);
                        w.arc(at3(s, z), at3(c, z), false, m.feed);
                        w.feed(at3(l[0], z), m.feed);
                    } else {
                        w.enter(l[0], p.zTop, z, m);
                    }
                    firstLoop = false;
                } else {
                    w.rapid(at3(Point2(w.at.x(), w.at.y()), zPrev + m.retract), MoveRole::Retract);
                    w.rapid(at3(l[0], zPrev + m.retract), MoveRole::Link);
                    w.feed(at3(l[0], z), m.plunge, MoveRole::Approach);
                }
                followLoop(w, l, z, m.feed);
            }
            w.leave(m);
        } else {
            const double y0 = box.min().y(), y1 = box.max().y();
            const int n = std::max(1, int(std::ceil((y1 - y0) / step - 1e-9)));
            bool forward = true;
            for (int i = 0; i <= n; ++i) {
                const double y = std::clamp(y0 + (y1 - y0) * i / n, y0 + 1e-6, y1 - 1e-6);
                std::vector<double> xs;
                for (const auto& l : first)
                    for (size_t j = 0; j < l.size(); ++j) {
                        const Point2& a = l[j];
                        const Point2& b = l[(j + 1) % l.size()];
                        if ((a.y() <= y) != (b.y() <= y)) xs.push_back(a.x() + (y - a.y()) / (b.y() - a.y()) * (b.x() - a.x()));
                    }
                std::sort(xs.begin(), xs.end());
                std::vector<std::pair<double, double>> spans;
                for (size_t j = 0; j + 1 < xs.size(); j += 2) spans.emplace_back(xs[j], xs[j + 1]);
                if (!forward) std::reverse(spans.begin(), spans.end());
                for (const auto& [xa, xb] : spans) {
                    const double s = forward ? xa : xb, e = forward ? xb : xa;
                    w.enter(Point2(s, y), p.zTop, z, m);
                    w.feed(Point3(e, y, z), m.feed);
                    w.rapid(Point3(e, y, z + m.retract), MoveRole::Retract);
                }
                forward = !forward;
            }
            for (const auto& l : first) {
                const Loop o = oriented(l, false);
                w.enter(o[0], p.zTop, z, m);
                followLoop(w, o, z, m.feed);
                w.rapid(Point3(w.at.x(), w.at.y(), z + m.retract), MoveRole::Retract);
            }
            w.leave(m);
        }
        zPrev = z;
    }
    return w.p;
}

std::vector<size_t> holeOrder(const std::vector<Hole>& holes, const Point2& start) {
    std::vector<size_t> out;
    std::vector<bool> used(holes.size(), false);
    Point2 at = start;
    for (size_t n = 0; n < holes.size(); ++n) {
        size_t best = holes.size();
        for (size_t i = 0; i < holes.size(); ++i) {
            if (used[i]) continue;
            if (best == holes.size()) {
                best = i;
                continue;
            }
            const double di = (holes[i].at - at).squaredNorm(), db = (holes[best].at - at).squaredNorm();
            if (di < db - 1e-12 ||
                (std::abs(di - db) <= 1e-12 && (holes[i].at.x() < holes[best].at.x() ||
                                                (holes[i].at.x() == holes[best].at.x() && holes[i].at.y() < holes[best].at.y()))))
                best = i;
        }
        used[best] = true;
        out.push_back(best);
        at = holes[best].at;
    }
    return out;
}

Toolpath drilling(const std::vector<Hole>& holes, const DrillCycle& cycle, const Point2& start, const Motion2& m) {
    Writer w;
    for (size_t i : holeOrder(holes, start)) {
        const Hole& h = holes[i];
        w.rapid(at3(h.at, m.clearance));
        Move mv;
        mv.kind = MoveKind::Cycle;
        mv.role = MoveRole::Cut;
        mv.to = at3(h.at, h.top);
        mv.cycle = cycle;
        mv.cycle.bottom = h.top - h.depth;
        mv.cycle.retract = h.top + m.retract;
        mv.feed = m.feed;
        w.p.moves.push_back(mv);
    }
    if (!w.p.moves.empty()) w.rapid(Point3(w.at.x(), w.at.y(), m.clearance), MoveRole::Retract);
    return w.p;
}

Toolpath chamfer(const std::vector<EdgeChain>& edges, double width, const ToolShape& tool, const Motion2& m) {
    Writer w;
    const double r0 = tool.tipDiameter / 2;
    const double tg = std::tan((tool.angle > 0 ? tool.angle : 90) / 2 * PI / 180);
    const double x = r0 + TOOLPATH_CHAMFER_CLEAR;
    const double d = tg > 0 ? (x + width - r0) / tg : width;
    for (const auto& e : edges) {
        if (e.points.size() < 2) continue;
        std::vector<Point3> path;
        const size_t n = e.points.size();
        for (size_t i = 0; i < n; ++i) {
            Vec2 nsum = Vec2::Zero();
            for (int s : {-1, 0}) {
                const long a = long(i) + s, b = a + 1;
                if (!e.closed && (a < 0 || b >= long(n))) continue;
                const Point3& pa = e.points[size_t((a + long(n)) % long(n))];
                const Point3& pb = e.points[size_t((b + long(n)) % long(n))];
                Vec2 dir(pb.x() - pa.x(), pb.y() - pa.y());
                if (dir.norm() < 1e-12) continue;
                Vec2 nn = geom2::perp(dir.normalized());
                const bool flip = e.closed ? true : nn.dot(e.outward) < 0;
                if (flip) nn = -nn;
                nsum += nn;
            }
            if (nsum.norm() < 1e-12) continue;
            const Vec2 nn = nsum.normalized();
            path.emplace_back(e.points[i].x() + nn.x() * x, e.points[i].y() + nn.y() * x, e.points[i].z() - d);
        }
        if (path.size() < 2) continue;
        w.enter(Point2(path[0].x(), path[0].y()), path[0].z() + d, path[0].z(), m);
        for (size_t i = 1; i < path.size(); ++i) w.feed(path[i], m.feed);
        if (e.closed) w.feed(path[0], m.feed);
        w.leave(m);
    }
    return w.p;
}

}
