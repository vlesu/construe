// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "toolpath/operations.h"
#include "toolpath/toolpath_internal.h"

#include "base_geom/constants.h"
#include "base_geom/geom2.h"
#include "kernel/kernel_projection.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace construe::toolpath {

namespace {

Point3 rz(double r, double z) { return Point3(r, 0, z); }

void rapid(Toolpath& p, const Point3& q, MoveRole role = MoveRole::Link) {
    Move m;
    m.kind = MoveKind::Rapid;
    m.role = role;
    m.to = q;
    p.moves.push_back(m);
}

void feed(Toolpath& p, const Point3& q, double f, MoveRole role = MoveRole::Cut) {
    Move m;
    m.kind = MoveKind::Feed;
    m.role = role;
    m.to = q;
    m.feed = f;
    m.feedPerRev = true;
    p.moves.push_back(m);
}

std::vector<std::pair<double, double>> intervalsAt(const std::vector<Loop>& loops, double z) {
    std::vector<double> vs;
    for (const auto& l : loops)
        for (size_t i = 0; i < l.size(); ++i) {
            const Point2& a = l[i];
            const Point2& b = l[(i + 1) % l.size()];
            if ((a.x() <= z) != (b.x() <= z)) vs.push_back(a.y() + (z - a.x()) / (b.x() - a.x()) * (b.y() - a.y()));
        }
    std::sort(vs.begin(), vs.end());
    std::vector<std::pair<double, double>> out;
    for (size_t i = 0; i + 1 < vs.size(); i += 2) out.emplace_back(vs[i], vs[i + 1]);
    return out;
}

}

Result<TurnProfile> turnProfile(const kernel::Kernel& k, const kernel::Shape& s, const Point3& origin, const Vec3& axis, double chord) {
    Plane pl;
    pl.origin = origin;
    pl.x = axis.normalized();
    const Vec3 ref = std::abs(pl.x.z()) < 0.9 ? Vec3::UnitZ() : Vec3::UnitX();
    pl.y = (ref - pl.x * ref.dot(pl.x)).normalized();
    pl.normal = pl.x.cross(pl.y);
    auto sectionLoops = [&](const Plane& q) -> Result<std::vector<Loop>> {
        auto cs = kernel::projection(k).planeSection(s, q, false);
        if (!cs) return cs.error();
        std::vector<std::vector<Point2>> pieces;
        for (const auto& c : *cs) pieces.push_back(curvePoints2(c, chord));
        return unionLoops(chainLoops(pieces, TOOLPATH_CHAIN_TOL));
    };
    auto first = sectionLoops(pl);
    if (!first) return first.error();
    const std::vector<Loop> loops = *first;
    if (loops.empty()) return Error("TOOLPATH_NOT_REVOLUTION").with("detail", std::string("no section through the axis"));
    Plane pl2 = pl;
    pl2.y = pl.normal;
    pl2.normal = pl2.x.cross(pl2.y);
    auto second = sectionLoops(pl2);
    if (!second) return second.error();
    std::vector<double> us;
    for (const auto& l : loops)
        for (const auto& q : l) us.push_back(q.x());
    std::sort(us.begin(), us.end());
    us.erase(std::unique(us.begin(), us.end(), [](double a, double b) { return std::abs(a - b) < 1e-9; }), us.end());
    TurnProfile out;
    out.zMin = us.front();
    out.zMax = us.back();
    std::vector<Point2> outer, bore;
    bool anyBore = false;
    auto sample = [&](double z) {
        const auto iv = intervalsAt(loops, z);
        double up = 0, down = 0, boreR = 0;
        bool axisInside = false;
        for (const auto& [a, b] : iv) {
            up = std::max(up, b);
            down = std::max(down, -a);
            if (a <= 0 && b >= 0) axisInside = true;
        }
        double up2 = 0;
        for (const auto& [a, b] : intervalsAt(*second, z)) up2 = std::max({up2, b, -a});
        const double tol = std::max(TOOLPATH_REVOLUTION_TOL, 4 * chord);
        if (!iv.empty() && (std::abs(up - down) > tol || std::abs(up - up2) > tol))
            return Result<Point3>(Error("TOOLPATH_NOT_REVOLUTION").with("detail", std::string("the section is not symmetric about the axis")));
        if (!axisInside && !iv.empty()) {
            boreR = up;
            for (const auto& [a, b] : iv)
                if (a > 0) boreR = std::min(boreR, a);
        }
        return Result<Point3>(Point3(up, boreR, axisInside ? 1 : 0));
    };
    const double eps = 1e-4;
    for (auto it = us.rbegin(); it != us.rend(); ++it) {
        for (double z : {*it + eps, *it - eps}) {
            if (z > out.zMax || z < out.zMin) continue;
            auto v = sample(z);
            if (!v) return v.error();
            const Point2 o(*it, v->x());
            if (outer.empty() || (outer.back() - o).norm() > 1e-9) outer.push_back(o);
            if (v->y() > 0) anyBore = true;
            const Point2 b(*it, v->y());
            if (bore.empty() || (bore.back() - b).norm() > 1e-9) bore.push_back(b);
        }
    }
    auto simplify = [](std::vector<Point2> p) {
        std::vector<Point2> r;
        for (const auto& q : p) {
            while (r.size() >= 2 && std::abs(geom2::cross2(r.back() - r[r.size() - 2], q - r.back())) < 1e-9) r.pop_back();
            r.push_back(q);
        }
        return r;
    };
    out.outer = simplify(outer);
    if (anyBore) out.bore = simplify(bore);
    return out;
}

Toolpath turnFace(const TurnParams& t) {
    Toolpath p;
    const double r0 = t.stockRadius + t.clearance;
    const double rn = t.noseRadius;
    for (double z : depthLevels(t.zFront, 0, t.depthOfCut)) {
        rapid(p, rz(r0, z + rn + t.clearance));
        rapid(p, rz(r0, z + rn), MoveRole::Approach);
        feed(p, rz(-rn, z + rn), t.feed);
        rapid(p, rz(-rn, z + rn + t.clearance), MoveRole::Retract);
    }
    rapid(p, rz(r0, t.zFront + t.clearance), MoveRole::Retract);
    return p;
}

Toolpath turnRough(const TurnProfile& prof, const TurnParams& t, bool internal) {
    Toolpath p;
    const std::vector<Point2>& pr = internal ? prof.bore : prof.outer;
    if (pr.empty()) return p;
    const double zStart = std::max(t.zFront, prof.zMax) + t.clearance;
    const double sgn = internal ? 1 : -1;
    auto allowance = [&](double r) { return internal ? r - t.stock : r + t.stock; };
    double target = internal ? -1e300 : 1e300;
    for (const auto& q : pr) target = internal ? std::max(target, allowance(q.y())) : std::min(target, allowance(q.y()));
    auto blocks = [&](double r, double rp) { return internal ? r <= rp + 1e-9 : r >= rp - 1e-9; };
    const double rOut = t.stockRadius - sgn * t.clearance;
    for (int i = 1; i < 100000; ++i) {
        double rp = t.stockRadius + sgn * t.depthOfCut * i;
        const bool last = internal ? rp >= target - 1e-9 : rp <= target + 1e-9;
        if (last) rp = target;
        double zEnd = prof.zMin;
        for (size_t s = 0; s < pr.size(); ++s) {
            const double ra = allowance(pr[s].y());
            if (blocks(ra, rp)) {
                if (s == 0) {
                    zEnd = pr[0].x() + t.stock;
                } else {
                    const double rb = allowance(pr[s - 1].y());
                    const double f = std::abs(ra - rb) < 1e-12 ? 1 : (rp - rb) / (ra - rb);
                    zEnd = pr[s - 1].x() + (pr[s].x() - pr[s - 1].x()) * std::clamp(f, 0.0, 1.0) + t.stock;
                }
                break;
            }
        }
        if (zEnd < zStart - t.clearance) {
            const double rc = rp - sgn * t.noseRadius, zc = zEnd + t.noseRadius;
            rapid(p, rz(rOut, zStart));
            rapid(p, rz(rc, zStart), MoveRole::Approach);
            feed(p, rz(rc, zc), t.feed);
            feed(p, rz(rc - sgn * t.clearance / 2, zc + t.clearance / 2), t.feed, MoveRole::Retract);
            rapid(p, rz(rOut, zc + t.clearance / 2), MoveRole::Retract);
        }
        if (last) break;
    }
    rapid(p, rz(rOut, zStart), MoveRole::Retract);
    return p;
}

Toolpath turnFinish(const TurnProfile& prof, const TurnParams& t, bool internal) {
    Toolpath p;
    std::vector<Point2> pr;
    double reach = internal ? 1e300 : -1e300;
    for (const Point2& q : internal ? prof.bore : prof.outer) {
        reach = internal ? std::min(reach, q.y()) : std::max(reach, q.y());
        const Point2 e(q.x(), reach);
        if (pr.empty() || (pr.back() - e).norm() > 1e-9) pr.push_back(e);
    }
    if (pr.size() < 2) return p;
    const double side = internal ? -1 : 1;
    struct Off {
        Point2 a, b;
        Vec2 n;
    };
    std::vector<Off> segs;
    for (size_t i = 0; i + 1 < pr.size(); ++i) {
        const Vec2 d = pr[i + 1] - pr[i];
        if (d.norm() < 1e-12) continue;
        Vec2 n(d.y(), -d.x());
        n.normalize();
        if (n.y() * side < 0 || (std::abs(n.y()) < 1e-12 && n.x() < 0)) n = -n;
        segs.push_back({pr[i] + n * t.noseRadius, pr[i + 1] + n * t.noseRadius, n});
    }
    std::vector<Point2> path;
    for (size_t i = 0; i < segs.size(); ++i) {
        if (i == 0) path.push_back(segs[0].a);
        if (i + 1 == segs.size()) {
            path.push_back(segs[i].b);
            break;
        }
        const Off& u = segs[i];
        const Off& w = segs[i + 1];
        const auto x = geom2::lineLine(u.a, u.b - u.a, w.a, w.b - w.a, 1e-12);
        const Vec2 du = (u.b - u.a).normalized(), dw = (w.b - w.a).normalized();
        const bool inner = geom2::cross2(du, dw) * geom2::cross2(du, u.n) > 0;
        if (x && inner) {
            path.push_back(*x);
        } else {
            path.push_back(u.b);
            const Point2 c = u.b - u.n * t.noseRadius;
            const double a0 = std::atan2(u.n.y(), u.n.x());
            double sw = std::atan2(w.n.y(), w.n.x()) - a0;
            while (sw > PI) sw -= TWO_PI;
            while (sw < -PI) sw += TWO_PI;
            const int k = std::max(1, int(std::ceil(std::abs(sw) / TOOLPATH_NOSE_ARC_STEP)));
            for (int q = 1; q <= k; ++q) {
                const double ang = a0 + sw * q / k;
                path.push_back(c + Point2(std::cos(ang), std::sin(ang)) * t.noseRadius);
            }
        }
    }
    const double zStart = std::max(t.zFront, prof.zMax) + t.clearance;
    rapid(p, rz(path[0].y(), zStart));
    feed(p, rz(path[0].y(), path[0].x()), t.feed, MoveRole::Approach);
    for (size_t i = 1; i < path.size(); ++i) feed(p, rz(path[i].y(), path[i].x()), t.feed);
    rapid(p, rz(path.back().y() + side * t.clearance, path.back().x()), MoveRole::Retract);
    rapid(p, rz(t.stockRadius + side * t.clearance, zStart), MoveRole::Retract);
    return p;
}

Toolpath turnGroove(double z0, double z1, double top, double bottom, double width, const TurnParams& t) {
    Toolpath p;
    if (z0 < z1) std::swap(z0, z1);
    const double half = width / 2;
    const double zs = z0 - half, ze = z1 + half;
    const double out = top + t.clearance;
    const double step = std::max(width * TOOLPATH_GROOVE_STEP, 0.01);
    const int n = ze >= zs ? 0 : int(std::ceil((zs - ze) / step - 1e-9));
    for (int i = 0; i <= n; ++i) {
        const double z = n == 0 ? zs : zs - (zs - ze) * i / n;
        rapid(p, rz(out, z));
        feed(p, rz(bottom + t.stock + t.noseRadius, z), t.feed);
        rapid(p, rz(out, z), MoveRole::Retract);
    }
    rapid(p, rz(out, zs));
    feed(p, rz(bottom + t.noseRadius, zs), t.feed);
    feed(p, rz(bottom + t.noseRadius, ze), t.feed);
    feed(p, rz(out, ze), t.feed, MoveRole::Retract);
    return p;
}

Toolpath turnThread(double z0, double z1, double majorRadius, double pitch, double depth, int passes, bool internal, const TurnParams& t) {
    Toolpath p;
    passes = std::max(1, passes);
    const double sgn = internal ? 1 : -1;
    const double r0 = internal ? majorRadius - depth : majorRadius;
    const double lead = 2 * pitch;
    const double out = r0 - sgn * t.clearance;
    for (int i = 1; i <= passes; ++i) {
        const double d = depth * std::sqrt(double(i) / passes);
        const double r = r0 + sgn * d;
        rapid(p, rz(out, z0 + lead));
        rapid(p, rz(r, z0 + lead), MoveRole::Approach);
        Move m;
        m.kind = MoveKind::Feed;
        m.role = MoveRole::Cut;
        m.to = rz(r, z1);
        m.feed = pitch;
        m.feedPerRev = true;
        m.text = "thread";
        p.moves.push_back(m);
        rapid(p, rz(out, z1), MoveRole::Retract);
    }
    rapid(p, rz(out, z0 + lead), MoveRole::Retract);
    return p;
}

Toolpath turnDrill(double depth, double peck, const TurnParams& t) {
    Toolpath p;
    rapid(p, rz(0, t.zFront + t.clearance));
    Move m;
    m.kind = MoveKind::Cycle;
    m.role = MoveRole::Cut;
    m.to = rz(0, 0);
    m.cycle.kind = peck > 0 ? DrillCycle::Kind::Peck : DrillCycle::Kind::Simple;
    m.cycle.peck = peck;
    m.cycle.bottom = -depth;
    m.cycle.retract = t.zFront + t.clearance / 2;
    m.feed = t.feed;
    m.feedPerRev = true;
    p.moves.push_back(m);
    return p;
}

}
