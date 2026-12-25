// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/thin_profile.h"

#include "base_geom/geom2.h"
#include "base_ids/ids.h"
#include "base_geom/constants.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace construe::regen::thin {

using namespace construe::geom2;

namespace {

double sweepOf(const Seg& s) {
    if (s.kind == Seg::Kind::Circle) return 2 * PI;
    const double ccwSw = arcSweep(s.c, s.ccw ? s.a : s.b, s.ccw ? s.b : s.a);
    return s.ccw ? ccwSw : -ccwSw;
}

Point2 pointAt(const Seg& s, double t) {
    if (s.kind == Seg::Kind::Line) return s.a + t * (s.b - s.a);
    const Vec2 v0 = s.kind == Seg::Kind::Circle ? Vec2(s.r, 0) : Vec2(s.a - s.c);
    const double phi = std::atan2(v0.y(), v0.x()) + t * sweepOf(s);
    return s.c + s.r * Vec2(std::cos(phi), std::sin(phi));
}

Seg reversedSeg(const Seg& s) {
    Seg r = s;
    std::swap(r.a, r.b);
    r.ccw = !s.ccw;
    return r;
}

bool onSeg(const Seg& s, const Point2& X, double tol) {
    if (s.kind == Seg::Kind::Line) return distToSegment(X, s.a, s.b) <= tol;
    if (std::abs((X - s.c).norm() - s.r) > tol) return false;
    if (s.kind == Seg::Kind::Circle) return true;
    const double angTol = tol / std::max(s.r, 1e-12);
    const Point2 st = s.ccw ? s.a : s.b, en = s.ccw ? s.b : s.a;
    return onArc(s.c, st, arcSweep(s.c, st, en), X, angTol);
}

std::vector<Point2> carrierCrossings(const Seg& p, const Seg& q) {
    const bool pl = p.kind == Seg::Kind::Line, ql = q.kind == Seg::Kind::Line;
    if (pl && ql) {
        auto x = lineLine(p.a, p.b - p.a, q.a, q.b - q.a, 1e-12);
        std::vector<Point2> out;
        if (x) out.push_back(*x);
        return out;
    }
    if (pl || ql) {
        const Seg& l = pl ? p : q;
        const Seg& c = pl ? q : p;
        const Vec2 d = l.b - l.a;
        if (d.norm() <= 0) return {};
        return lineCircle(l.a, d.normalized(), c.c, c.r, 1e-9);
    }
    return circleCircle(p.c, p.r, q.c, q.r, 1e-9);
}

Seg offsetSeg(const Seg& s, double d, const std::string& prefix, Failure& fail, bool& ok) {
    Seg o = s;
    o.id = prefix + s.id;
    ok = true;
    if (s.kind == Seg::Kind::Line) {
        const Vec2 t = s.b - s.a;
        const Vec2 n = perp(Vec2(t.normalized()));
        o.a = s.a + d * n;
        o.b = s.b + d * n;
        return o;
    }
    o.r = s.ccw ? s.r - d : s.r + d;
    if (o.r <= THIN_MIN_RADIUS) {
        fail = {"radius", {s.id}};
        ok = false;
        return o;
    }
    if (s.kind == Seg::Kind::Arc) {
        o.a = s.c + o.r * Vec2((s.a - s.c).normalized());
        o.b = s.c + o.r * Vec2((s.b - s.c).normalized());
    }
    return o;
}

}

Vec2 startTangent(const Seg& s) {
    if (s.kind == Seg::Kind::Line) return Vec2((s.b - s.a).normalized());
    const Vec2 rad = s.kind == Seg::Kind::Circle ? Vec2(1, 0) : Vec2((s.a - s.c).normalized());
    return s.ccw ? perp(rad) : Vec2(-perp(rad));
}

Vec2 endTangent(const Seg& s) {
    if (s.kind == Seg::Kind::Line) return Vec2((s.b - s.a).normalized());
    const Vec2 rad = s.kind == Seg::Kind::Circle ? Vec2(1, 0) : Vec2((s.b - s.c).normalized());
    return s.ccw ? perp(rad) : Vec2(-perp(rad));
}

std::optional<std::vector<Chain>> chainsOf(const std::vector<WorldCurve>& curves, const Plane& frame, Failure& fail) {
    std::vector<Seg> segs;
    std::vector<Chain> out;
    const Vec3 n = frame.normal.normalized();
    for (const auto& w : curves) {
        Seg s;
        s.id = w.id;
        const bool ccw = w.axis.normalized().dot(n) >= 0;
        if (w.kind == WorldCurve::Kind::Line) {
            s.kind = Seg::Kind::Line;
            s.a = frame.toLocal(w.a);
            s.b = frame.toLocal(w.b);
            if ((s.b - s.a).norm() <= THIN_JOINT_TOL) continue;
        } else if (w.kind == WorldCurve::Kind::Arc) {
            s.kind = Seg::Kind::Arc;
            s.a = frame.toLocal(w.a);
            s.b = frame.toLocal(w.b);
            s.c = frame.toLocal(w.center);
            s.r = (s.a - s.c).norm();
            s.ccw = ccw;
        } else {
            s.kind = Seg::Kind::Circle;
            s.c = frame.toLocal(w.center);
            s.r = w.radius;
            Chain ch;
            ch.closed = true;
            ch.segs.push_back(s);
            out.push_back(ch);
            continue;
        }
        segs.push_back(s);
    }
    const size_t m = segs.size();
    auto endPt = [&](size_t e) { return e % 2 == 0 ? segs[e / 2].a : segs[e / 2].b; };
    std::vector<int> cluster(2 * m, -1);
    std::vector<std::vector<size_t>> members;
    for (size_t e = 0; e < 2 * m; ++e) {
        for (size_t c = 0; c < members.size() && cluster[e] < 0; ++c)
            if ((endPt(members[c][0]) - endPt(e)).norm() <= THIN_JOINT_TOL) cluster[e] = int(c), members[c].push_back(e);
        if (cluster[e] < 0) cluster[e] = int(members.size()), members.push_back({e});
    }
    for (const auto& c : members)
        if (c.size() > 2) {
            fail.detail = "branch";
            for (size_t e : c) fail.ids.push_back(segs[e / 2].id);
            return std::nullopt;
        }
    std::vector<bool> used(m, false);
    auto walk = [&](size_t start, Chain& ch) {
        size_t e = start;
        while (true) {
            const size_t ci = e / 2;
            if (used[ci]) break;
            used[ci] = true;
            const bool fwd = e % 2 == 0;
            ch.segs.push_back(fwd ? segs[ci] : reversedSeg(segs[ci]));
            const size_t other = fwd ? e + 1 : e - 1;
            const auto& cl = members[size_t(cluster[other])];
            if (cl.size() == 1) break;
            e = cl[0] == other ? cl[1] : cl[0];
        }
    };
    for (size_t i = 0; i < m; ++i) {
        if (used[i]) continue;
        std::vector<size_t> comp{i};
        std::vector<bool> inComp(m, false);
        inComp[i] = true;
        for (size_t k = 0; k < comp.size(); ++k)
            for (size_t e : {2 * comp[k], 2 * comp[k] + 1})
                for (size_t o : members[size_t(cluster[e])])
                    if (!inComp[o / 2]) inComp[o / 2] = true, comp.push_back(o / 2);
        std::vector<size_t> free;
        for (size_t ci : comp)
            for (size_t e : {2 * ci, 2 * ci + 1})
                if (members[size_t(cluster[e])].size() == 1) free.push_back(e);
        Chain ch;
        if (free.empty()) {
            size_t first = comp[0];
            for (size_t ci : comp)
                if (compareIds(segs[ci].id, segs[first].id) < 0) first = ci;
            walk(2 * first, ch);
            ch.closed = true;
            std::vector<Point2> poly;
            for (const auto& s : ch.segs)
                for (int k = 0; k < 8; ++k) poly.push_back(pointAt(s, k / 8.0));
            if (signedArea(poly) < 0) {
                std::vector<Seg> rev;
                for (auto it = ch.segs.rbegin(); it != ch.segs.rend(); ++it) rev.push_back(reversedSeg(*it));
                size_t k0 = 0;
                for (size_t k = 0; k < rev.size(); ++k)
                    if (compareIds(rev[k].id, rev[k0].id) < 0) k0 = k;
                std::rotate(rev.begin(), rev.begin() + long(k0), rev.end());
                ch.segs = rev;
            }
        } else {
            size_t start = free[0];
            const size_t c0 = free[0] / 2, c1 = free[1] / 2;
            if (c0 == c1) start = std::min(free[0], free[1]);
            else if (compareIds(segs[c1].id, segs[c0].id) < 0) start = free[1];
            walk(start, ch);
        }
        out.push_back(ch);
    }
    auto minId = [](const Chain& ch) {
        std::string best = ch.segs.front().id;
        for (const auto& s : ch.segs)
            if (compareIds(s.id, best) < 0) best = s.id;
        return best;
    };
    std::stable_sort(out.begin(), out.end(), [&](const Chain& x, const Chain& y) { return compareIds(minId(x), minId(y)) < 0; });
    return out;
}

std::optional<std::vector<Seg>> offsetChain(const Chain& ch, double d, const std::string& prefix, const std::string& joint,
                                            Failure& fail) {
    const size_t n = ch.segs.size();
    std::vector<Seg> off(n);
    for (size_t i = 0; i < n; ++i) {
        bool ok = true;
        off[i] = offsetSeg(ch.segs[i], d, prefix, fail, ok);
        if (!ok) return std::nullopt;
    }
    if (n == 1 && ch.closed) return off;
    std::vector<Seg> out;
    std::vector<std::optional<Seg>> joints(n);
    const size_t nj = ch.closed ? n : n - 1;
    for (size_t j = 0; j < nj; ++j) {
        const size_t i = j, k = (j + 1) % n;
        Seg& P = off[i];
        Seg& N = off[k];
        if ((P.b - N.a).norm() <= THIN_JOINT_TOL) {
            N.a = P.b;
            continue;
        }
        const Point2 V = ch.segs[i].b;
        const double turn = cross2(endTangent(ch.segs[i]), startTangent(ch.segs[k]));
        if (std::abs(turn) <= THIN_TANGENT_SIN && endTangent(ch.segs[i]).dot(startTangent(ch.segs[k])) < 0) {
            fail = {"cusp", {ch.segs[i].id, ch.segs[k].id}};
            return std::nullopt;
        }
        const bool gap = turn * d < 0;
        if (gap && P.kind == Seg::Kind::Line && N.kind == Seg::Kind::Line) {
            auto x = lineLine(P.a, P.b - P.a, N.a, N.b - N.a, 1e-12);
            if (!x) {
                fail = {"cusp", {ch.segs[i].id, ch.segs[k].id}};
                return std::nullopt;
            }
            P.b = *x;
            N.a = *x;
            continue;
        }
        if (gap) {
            Seg J;
            J.id = joint + ch.segs[i].id;
            J.kind = Seg::Kind::Arc;
            J.a = P.b;
            J.b = N.a;
            J.c = V;
            J.r = std::abs(d);
            J.ccw = turn > 0;
            joints[j] = J;
            continue;
        }
        const auto xs = carrierCrossings(P, N);
        std::optional<Point2> best;
        for (const auto& x : xs)
            if (!best || (x - V).norm() < (*best - V).norm()) best = x;
        const double tol = std::max(1e-7, 1e-9 * std::abs(d));
        if (!best || !onSeg(P, *best, tol) || !onSeg(N, *best, tol)) {
            fail = {"thickness", {ch.segs[i].id, ch.segs[k].id}};
            return std::nullopt;
        }
        P.b = *best;
        N.a = *best;
    }
    for (size_t i = 0; i < n; ++i) {
        const Seg& s = off[i];
        if (s.kind == Seg::Kind::Line && ((s.b - s.a).norm() <= THIN_JOINT_TOL || (s.b - s.a).dot(ch.segs[i].b - ch.segs[i].a) <= 0)) {
            fail = {"thickness", {ch.segs[i].id}};
            return std::nullopt;
        }
        if (s.kind == Seg::Kind::Arc && (s.b - s.a).norm() <= THIN_JOINT_TOL) {
            fail = {"thickness", {ch.segs[i].id}};
            return std::nullopt;
        }
        if (s.kind == Seg::Kind::Arc && std::abs(sweepOf(s)) > std::abs(sweepOf(ch.segs[i])) + 1e-9) {
            fail = {"thickness", {ch.segs[i].id}};
            return std::nullopt;
        }
        out.push_back(s);
        if (joints[i]) out.push_back(*joints[i]);
    }
    return out;
}

Chain extended(const Chain& ch, double L) {
    Chain e;
    const Seg& f = ch.segs.front();
    const Seg& l = ch.segs.back();
    Seg s0;
    s0.id = "rs" + f.id;
    s0.a = f.a - L * startTangent(f);
    s0.b = f.a;
    Seg s1;
    s1.id = "re" + l.id;
    s1.a = l.b;
    s1.b = l.b + L * endTangent(l);
    e.segs.push_back(s0);
    for (const auto& s : ch.segs) e.segs.push_back(s);
    e.segs.push_back(s1);
    return e;
}

kernel::Segment3 toSegment3(const Seg& s, const Plane& frame) {
    kernel::Segment3 g;
    g.id = s.id;
    switch (s.kind) {
        case Seg::Kind::Line:
            g.kind = kernel::Segment3::Kind::Line;
            g.p1 = frame.toWorld(s.a);
            g.p2 = frame.toWorld(s.b);
            break;
        case Seg::Kind::Arc:
            g.kind = kernel::Segment3::Kind::Arc;
            g.center = frame.toWorld(s.c);
            g.start = frame.toWorld(s.ccw ? s.a : s.b);
            g.end = frame.toWorld(s.ccw ? s.b : s.a);
            g.radius = s.r;
            g.reversed = !s.ccw;
            break;
        case Seg::Kind::Circle:
            g.kind = kernel::Segment3::Kind::Circle;
            g.center = frame.toWorld(s.c);
            g.radius = s.r;
            break;
    }
    return g;
}

std::optional<kernel::Profile> bandProfile(const Chain& ch, double left, double right, const Plane& frame, Failure& fail) {
    auto side = [&](double d, const char* prefix, const char* joint) -> std::optional<std::vector<Seg>> {
        return offsetChain(ch, d, prefix, joint, fail);
    };
    auto L = side(left, "wl", "wjl");
    if (!L) return std::nullopt;
    auto R = side(-right, "wr", "wjr");
    if (!R) return std::nullopt;
    kernel::Profile p;
    p.plane = frame;
    if (ch.closed) {
        kernel::Loop3 outer, hole;
        for (const auto& s : *R) outer.segments.push_back(toSegment3(s, frame));
        for (const auto& s : *L) hole.segments.push_back(toSegment3(s, frame));
        p.outer = outer;
        p.holes.push_back(hole);
        return p;
    }
    for (const auto& s : *L) p.outer.segments.push_back(toSegment3(s, frame));
    Seg capEnd;
    capEnd.id = "we" + ch.segs.back().id;
    capEnd.a = L->back().b;
    capEnd.b = R->back().b;
    p.outer.segments.push_back(toSegment3(capEnd, frame));
    for (auto it = R->rbegin(); it != R->rend(); ++it) p.outer.segments.push_back(toSegment3(reversedSeg(*it), frame));
    Seg capStart;
    capStart.id = "ws" + ch.segs.front().id;
    capStart.a = R->front().a;
    capStart.b = L->front().a;
    p.outer.segments.push_back(toSegment3(capStart, frame));
    return p;
}

std::vector<Point2> samplePoints(const Chain& ch, int n) {
    std::vector<Point2> out;
    for (const auto& s : ch.segs)
        for (int k = 0; k <= n; ++k) out.push_back(pointAt(s, double(k) / n));
    return out;
}

}
