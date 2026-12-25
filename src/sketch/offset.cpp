// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "sketch/offset.h"
#include "sketch/curves.h"

#include "base_geom/constants.h"
#include "base_geom/geom2.h"
#include "base_geom/spline.h"
#include "sketch/sketch.h"

#include <algorithm>
#include <cstdlib>
#include <cmath>
#include <functional>
#include <map>
#include <optional>
#include <set>

namespace construe::sketch {

namespace {

using geom2::cross2;
constexpr int ARC_SAMPLES = 16;

struct Curve {
    enum Kind { Line, Arc, Circle, Spline };
    std::string id;
    Kind kind = Line;
    Point2 a = Point2::Zero(), b = Point2::Zero(), c = Point2::Zero();
    double r = 0;
    std::string pa, pb;
    bool construction = false;
    spline::Curve sc;
    bool closedSelf() const { return kind == Circle || (kind == Spline && sc.periodic); }
};

std::pair<Point2, Point2> midAndLeft(const Curve& k) {
    if (k.kind == Curve::Line) return {(k.a + k.b) / 2, geom2::perp(k.b - k.a).normalized()};
    if (k.kind == Curve::Spline) {
        const spline::Flat f = spline::expand(k.sc);
        Point2 d[3];
        spline::derivs(f, (f.a + f.b) / 2, d);
        return {d[0], geom2::perp(d[1]).normalized()};
    }
    const double sw = k.kind == Curve::Circle ? TWO_PI : geom2::ccwSweepPositive(geom2::angleOf(k.c, k.a), geom2::angleOf(k.c, k.b));
    const double a0 = std::atan2((k.a - k.c).y(), (k.a - k.c).x()) + sw / 2;
    const Point2 mid = k.c + k.r * Point2(std::cos(a0), std::sin(a0));
    return {mid, (k.c - mid).normalized()};
}

double sweepOf(const Curve& k) {
    return geom2::ccwSweepPositive(geom2::angleOf(k.c, k.a), geom2::angleOf(k.c, k.b));
}

std::vector<Point2> samples(const Curve& k) {
    if (k.kind == Curve::Line) return {k.a, k.b};
    if (k.kind == Curve::Spline) {
        const spline::Flat f = spline::expand(k.sc);
        const auto br = spline::breaks(f);
        std::vector<Point2> v{spline::eval(f, br.front())};
        for (size_t s = 0; s + 1 < br.size(); ++s)
            for (int i = 1; i <= spline::SPLINE_SPAN_SAMPLES; ++i)
                v.push_back(spline::eval(f, br[s] + (br[s + 1] - br[s]) * i / spline::SPLINE_SPAN_SAMPLES));
        return v;
    }
    const double a0 = std::atan2((k.a - k.c).y(), (k.a - k.c).x());
    const double sw = k.kind == Curve::Circle ? TWO_PI : sweepOf(k);
    std::vector<Point2> v;
    for (int i = 0; i <= ARC_SAMPLES; ++i) v.push_back(k.c + k.r * Point2(std::cos(a0 + sw * i / ARC_SAMPLES), std::sin(a0 + sw * i / ARC_SAMPLES)));
    return v;
}

std::optional<Curve> curveOf(const SketchData& s, const std::string& id) {
    const Entity* e = s.findEntity(id);
    if (!e) return std::nullopt;
    auto pos = [&](const std::string& p) -> std::optional<Point2> {
        const Entity* q = s.findEntity(p);
        if (!q || q->type != EntityType::Point) return std::nullopt;
        return Point2(q->x, q->y);
    };
    Curve k;
    k.id = id;
    k.construction = e->construction;
    if (e->type == EntityType::Line) {
        const auto a = pos(e->p1), b = pos(e->p2);
        if (!a || !b) return std::nullopt;
        k.kind = Curve::Line, k.a = *a, k.b = *b, k.pa = e->p1, k.pb = e->p2;
    } else if (e->type == EntityType::Arc) {
        const auto c = pos(e->center), a = pos(e->start), b = pos(e->end);
        if (!c || !a || !b) return std::nullopt;
        k.kind = Curve::Arc, k.c = *c, k.a = *a, k.b = *b, k.r = (*a - *c).norm(), k.pa = e->start, k.pb = e->end;
    } else if (e->type == EntityType::Circle) {
        const auto c = pos(e->center);
        if (!c) return std::nullopt;
        k.kind = Curve::Circle, k.c = *c, k.r = e->r;
    } else if (e->type == EntityType::Bezier || e->type == EntityType::BSpline) {
        for (const auto& q : e->poles)
            if (!pos(q)) return std::nullopt;
        k.kind = Curve::Spline;
        k.sc = splineCurve(*e, SolvedState{}, &s);
        if (!spline::validate(k.sc).empty()) return std::nullopt;
        if (!k.sc.periodic) k.a = k.sc.poles.front(), k.b = k.sc.poles.back(), k.pa = e->poles.front(), k.pb = e->poles.back();
        return k;
    } else if (e->type == EntityType::Projected) {
        const auto g = acceptsElement(s, SketchOp::Offset, id) ? geometryOf(s, id) : std::nullopt;
        if (!g) return std::nullopt;
        if (g->kind == ElementGeometry::Kind::Line) {
            k.kind = Curve::Line, k.a = g->a, k.b = g->b;
        } else if (g->kind == ElementGeometry::Kind::Arc) {
            k.kind = Curve::Arc, k.c = g->c, k.r = g->r, k.a = g->a, k.b = g->b;
        } else {
            k.kind = Curve::Circle, k.c = g->c, k.r = g->r;
        }
    } else {
        return std::nullopt;
    }
    if (k.kind == Curve::Line && (k.b - k.a).norm() <= OFFSET_MIN) return std::nullopt;
    if (k.kind != Curve::Line && !(k.r > OFFSET_MIN)) return std::nullopt;
    return k;
}

struct Joints {
    std::vector<int> node;
    std::map<int, std::vector<int>> at;
};

Joints joinEnds(const SketchData* s, const std::vector<Curve>& cs) {
    std::map<std::string, std::string> root;
    std::function<std::string(const std::string&)> find = [&](const std::string& x) -> std::string {
        auto it = root.find(x);
        if (it == root.end() || it->second == x) return x;
        return it->second = find(it->second);
    };
    if (s)
        for (const auto& k : s->constraints)
            if (k.type == "coincident" && k.refs.size() == 2) {
                const std::string a = find(k.refs[0]), b = find(k.refs[1]);
                root[a] = a, root[b] = b;
                if (a != b) root[a] = b;
            }
    const int n = int(cs.size()) * 2;
    std::vector<int> uf(n);
    for (int i = 0; i < n; ++i) uf[i] = i;
    std::function<int(int)> top = [&](int x) { return uf[x] == x ? x : uf[x] = top(uf[x]); };
    auto endPos = [&](int e) { return e % 2 ? cs[e / 2].b : cs[e / 2].a; };
    auto endId = [&](int e) { return e % 2 ? cs[e / 2].pb : cs[e / 2].pa; };
    for (int i = 0; i < n; ++i) {
        if (cs[i / 2].closedSelf()) continue;
        for (int j = i + 1; j < n; ++j) {
            if (cs[j / 2].closedSelf()) continue;
            const std::string pi = endId(i), pj = endId(j);
            const bool same = (!pi.empty() && !pj.empty() && find(pi) == find(pj)) || (endPos(i) - endPos(j)).norm() <= OFFSET_JOINT_TOL;
            if (same) uf[top(i)] = top(j);
        }
    }
    Joints out;
    out.node.resize(n);
    for (int i = 0; i < n; ++i) {
        out.node[i] = top(i);
        if (!cs[i / 2].closedSelf()) out.at[out.node[i]].push_back(i);
    }
    return out;
}

int otherEnd(const Joints& g, int e) {
    const auto it = g.at.find(g.node[e]);
    if (it == g.at.end()) return -1;
    for (int x : it->second)
        if (x != e) return x;
    return -1;
}

std::vector<Point2> chainPolygon(const std::vector<Curve>& cs, const std::vector<std::pair<size_t, bool>>& items) {
    std::vector<Point2> poly;
    for (const auto& [k, fwd] : items) {
        auto v = samples(cs[k]);
        if (!fwd) std::reverse(v.begin(), v.end());
        poly.insert(poly.end(), v.begin(), v.end());
    }
    return poly;
}

std::vector<Point2> intersections(const Curve& p, const Curve& q) {
    std::vector<Point2> out;
    if (p.kind == Curve::Line && q.kind == Curve::Line) {
        const Point2 u = p.b - p.a, v = q.b - q.a;
        const double den = cross2(u, v);
        if (std::abs(den) > 1e-12 * u.norm() * v.norm()) out.push_back(p.a + u * (cross2(q.a - p.a, v) / den));
        return out;
    }
    if (p.kind == Curve::Line || q.kind == Curve::Line) {
        const Curve& l = p.kind == Curve::Line ? p : q;
        const Curve& c = p.kind == Curve::Line ? q : p;
        const Point2 u = (l.b - l.a).normalized(), w = l.a - c.c;
        const double bq = w.dot(u), cq = w.squaredNorm() - c.r * c.r, disc = bq * bq - cq;
        if (disc < 0) return out;
        const double sq = std::sqrt(disc);
        out.push_back(l.a + u * (-bq - sq));
        out.push_back(l.a + u * (-bq + sq));
        return out;
    }
    const Point2 dc = q.c - p.c;
    const double dd = dc.norm();
    if (dd <= 1e-12 || dd > p.r + q.r || dd < std::abs(p.r - q.r)) return out;
    const double x = (dd * dd + p.r * p.r - q.r * q.r) / (2 * dd), h = std::sqrt(std::max(0.0, p.r * p.r - x * x));
    const Point2 e = dc / dd, m = p.c + e * x;
    out.push_back(m + geom2::perp(e) * h);
    out.push_back(m - geom2::perp(e) * h);
    return out;
}

Point2 offsetAt(const spline::Flat& f, double u, double d) { return spline::offsetPoint(f, f.a + u * (f.b - f.a), d); }

std::optional<double> splineCorner(const spline::Flat& f, double d, double ue, const Curve& q) {
    auto F = [&](double u) {
        const Point2 P = offsetAt(f, u, d);
        if (q.kind == Curve::Line) return cross2((q.b - q.a).normalized(), P - q.a);
        return (P - q.c).norm() - q.r;
    };
    const int spans = std::max<int>(1, int(spline::breaks(f).size()) - 1);
    const double h = 1.0 / (64.0 * spans);
    const double fe = F(ue);
    if (fe == 0) return ue;
    std::optional<double> best;
    for (int dir : {-1, 1}) {
        double ua = ue, fa = fe;
        for (int i = 1; i * h <= 1.0 + 1e-12; ++i) {
            const double ub = ue + dir * i * h, fb = F(ub);
            if (!std::isfinite(fb)) break;
            if (fa * fb <= 0) {
                double lo = ua, hi = ub, flo = fa;
                for (int it = 0; it < 60; ++it) {
                    const double mid = (lo + hi) / 2, fm = F(mid);
                    if ((fm <= 0) == (flo <= 0)) lo = mid, flo = fm;
                    else hi = mid;
                }
                const double u = (lo + hi) / 2;
                if (!best || std::abs(u - ue) < std::abs(*best - ue)) best = u;
                break;
            }
            ua = ub, fa = fb;
        }
    }
    return best;
}

std::optional<std::pair<double, double>> splinesCorner(const spline::Flat& f1, double d1, double u1e, const spline::Flat& f2, double d2,
                                                       double u2e) {
    double u = u1e, v = u2e;
    auto miss = [&](double a, double b) -> Point2 { return offsetAt(f1, a, d1) - offsetAt(f2, b, d2); };
    Point2 r = miss(u, v);
    const double hs = 1e-7;
    for (int it = 0; it < 30 && r.norm() > 1e-13; ++it) {
        const Point2 du = (miss(u + hs, v) - miss(u - hs, v)) / (2 * hs), dv = (miss(u, v + hs) - miss(u, v - hs)) / (2 * hs);
        const double det = cross2(du, dv);
        if (!(std::abs(det) > 1e-300)) return std::nullopt;
        double a = cross2(-r, dv) / det, b = cross2(du, -r) / det;
        bool moved = false;
        for (int k = 0; k < 20; ++k, a /= 2, b /= 2) {
            const Point2 rn = miss(u + a, v + b);
            if (rn.norm() < r.norm()) {
                u += a, v += b, r = rn, moved = true;
                break;
            }
        }
        if (!moved) break;
    }
    if (r.norm() > OFFSET_JOINT_TOL || std::abs(u - u1e) > 1 || std::abs(v - u2e) > 1) return std::nullopt;
    return std::make_pair(u, v);
}

struct Analysis {
    std::string error, errorId;
    std::vector<Curve> cs;
    OffsetChains chains;
};

Analysis analyze(const SketchData& s, const std::vector<std::string>& sources, const std::string& selfGroup) {
    Analysis an;
    auto fail = [&](const std::string& id) {
        an.error = "sources", an.errorId = id;
        an.chains.error = an.error, an.chains.errorId = id;
        return an;
    };
    if (sources.empty()) return fail("");
    const Group* self = selfGroup.empty() ? nullptr : s.findGroup(selfGroup);
    std::set<std::string> seen;
    for (const auto& id : sources) {
        const auto k = curveOf(s, id);
        if (!k || !seen.insert(id).second || (self && self->hasMember(id))) return fail(id);
        an.cs.push_back(*k);
    }
    const Joints g = joinEnds(&s, an.cs);
    for (const auto& [node, ends] : g.at)
        if (ends.size() > 2) return fail(an.cs[ends[2] / 2].id);
    const size_t n = an.cs.size();
    auto& out = an.chains;
    out.sigma.assign(n, 0);
    std::vector<bool> visited(n, false);
    for (size_t i = 0; i < n; ++i) {
        if (visited[i]) continue;
        visited[i] = true;
        if (an.cs[i].kind == Curve::Circle) {
            out.sigma[i] = -1;
            continue;
        }
        std::vector<std::pair<size_t, bool>> items{{i, true}};
        bool closed = an.cs[i].closedSelf();
        size_t cur = i;
        bool fwd = true;
        for (size_t guard = 0; guard <= n && !closed; ++guard) {
            const int exitEnd = int(2 * cur + (fwd ? 1 : 0));
            const int other = otherEnd(g, exitEnd);
            if (other < 0) break;
            const size_t j = size_t(other / 2);
            const bool jEnd = other % 2 == 1;
            if (j != i && visited[j]) break;
            out.joints.push_back({cur, j, fwd, jEnd});
            if (j == i) {
                closed = true;
                break;
            }
            visited[j] = true;
            items.push_back({j, !jEnd});
            cur = j, fwd = !jEnd;
        }
        if (!closed) {
            cur = i, fwd = true;
            for (size_t guard = 0; guard <= n; ++guard) {
                const int exitEnd = int(2 * cur + (fwd ? 0 : 1));
                const int other = otherEnd(g, exitEnd);
                if (other < 0) break;
                const size_t j = size_t(other / 2);
                const bool jEnd = other % 2 == 1;
                if (visited[j]) break;
                out.joints.push_back({cur, j, !fwd, jEnd});
                visited[j] = true;
                items.insert(items.begin(), {j, jEnd});
                cur = j, fwd = jEnd;
            }
        }
        int sChain = 1;
        if (closed) {
            const Curve& k = an.cs[i];
            const auto [mid, left] = midAndLeft(k);
            double scale = k.kind == Curve::Line ? (k.b - k.a).norm() : k.r;
            if (k.kind == Curve::Spline) {
                Point2 lo = k.sc.poles.front(), hi = lo;
                for (const auto& q : k.sc.poles) lo = lo.cwiseMin(q), hi = hi.cwiseMax(q);
                scale = (hi - lo).norm();
            }
            if (geom2::pointInPolygon(chainPolygon(an.cs, items), mid + left * (1e-4 * std::max(1.0, scale)))) sChain = -1;
        }
        for (const auto& [k, f] : items) out.sigma[k] = sChain * (f ? 1 : -1);
    }
    return an;
}

}

OffsetChains offsetChains(const SketchData& s, const std::vector<std::string>& sources, const std::string& selfGroup) {
    return analyze(s, sources, selfGroup).chains;
}

int offsetSign(const SketchData& s, const std::vector<std::string>& sources, const std::string& curve, int side) {
    const Analysis an = analyze(s, sources, {});
    if (!an.error.empty()) return 0;
    for (size_t k = 0; k < an.cs.size(); ++k)
        if (an.cs[k].id == curve) return side * an.chains.sigma[k] >= 0 ? 1 : -1;
    return 0;
}

OffsetItems offsetItems(const SketchData& s, const std::vector<std::string>& sources, double distance, const std::string& valueText,
                        const std::string& selfGroup) {
    OffsetItems out;
    const Analysis an = analyze(s, sources, selfGroup);
    if (!an.error.empty()) {
        out.error = an.error, out.errorId = an.errorId;
        return out;
    }
    if (!(std::abs(distance) > OFFSET_MIN)) {
        out.error = "distance";
        return out;
    }
    const double d = std::abs(distance);
    const int sg = distance > 0 ? 1 : -1;
    const size_t n = an.cs.size();
    std::vector<Curve> off = an.cs;
    std::vector<int> side(n);
    auto isSpline = [&](size_t k) { return an.cs[k].kind == Curve::Spline; };
    for (size_t k = 0; k < n; ++k) {
        side[k] = an.chains.sigma[k] * sg;
        Curve& o = off[k];
        if (o.kind == Curve::Line) {
            const Point2 nl = geom2::perp(o.b - o.a).normalized() * (side[k] * d);
            o.a += nl, o.b += nl;
        } else if (o.kind == Curve::Spline) {
            const spline::Edit e = spline::offset(an.cs[k].sc, side[k] * d, OFFSET_CURVE_TOL, OFFSET_CURVE_MAX_POLES);
            if (!e.error.empty()) {
                out.error = e.error == "distance" ? "distance" : "sources";
                if (out.error == "sources") out.errorId = an.cs[k].id;
                return out;
            }
            o.sc = e.curve;
            if (!o.sc.periodic) o.a = o.sc.poles.front(), o.b = o.sc.poles.back();
        } else {
            o.r = an.cs[k].r - side[k] * d;
            if (!(o.r > OFFSET_MIN)) {
                out.error = "distance";
                return out;
            }
            if (o.kind == Curve::Arc) {
                o.a = o.c + (an.cs[k].a - o.c).normalized() * o.r;
                o.b = o.c + (an.cs[k].b - o.c).normalized() * o.r;
            }
        }
    }
    const auto& joints = an.chains.joints;
    std::vector<bool> tangentJoint(joints.size(), false), splineJoint(joints.size(), false), cornerJoint(joints.size(), false);
    std::vector<double> lo(n, 0.0), hi(n, 1.0);
    std::vector<int> freeEnds(n, 0);
    auto setEnd = [&](size_t k, bool end, double u) {
        (end ? hi[k] : lo[k]) = u;
        freeEnds[k] |= end ? 2 : 1;
    };
    for (size_t k = 0; k < joints.size(); ++k) {
        const auto& jt = joints[k];
        Point2& q1 = jt.iEnd ? off[jt.i].b : off[jt.i].a;
        Point2& q2 = jt.jEnd ? off[jt.j].b : off[jt.j].a;
        const Point2 m = (q1 + q2) / 2;
        splineJoint[k] = isSpline(jt.i) || isSpline(jt.j);
        if ((q1 - q2).norm() <= OFFSET_JOINT_TOL) {
            if (!splineJoint[k]) q1 = q2 = m;
            else if (!isSpline(jt.i)) q1 = q2;
            else if (!isSpline(jt.j)) q2 = q1;
            tangentJoint[k] = !splineJoint[k] && (off[jt.i].kind == Curve::Arc || off[jt.j].kind == Curve::Arc);
            continue;
        }
        if (splineJoint[k]) {
            const size_t sp = isSpline(jt.i) ? jt.i : jt.j;
            const bool spEnd = sp == jt.i ? jt.iEnd : jt.jEnd;
            bool ok = false;
            if (isSpline(jt.i) && isSpline(jt.j)) {
                const auto r = splinesCorner(spline::expand(an.cs[jt.i].sc), side[jt.i] * d, jt.iEnd ? 1.0 : 0.0, spline::expand(an.cs[jt.j].sc),
                                             side[jt.j] * d, jt.jEnd ? 1.0 : 0.0);
                if (r) setEnd(jt.i, jt.iEnd, r->first), setEnd(jt.j, jt.jEnd, r->second), ok = true;
            } else {
                const size_t other = sp == jt.i ? jt.j : jt.i;
                const auto u = splineCorner(spline::expand(an.cs[sp].sc), side[sp] * d, spEnd ? 1.0 : 0.0, off[other]);
                if (u) setEnd(sp, spEnd, *u), ok = true;
            }
            if (!ok) {
                out.error = "sources", out.errorId = an.cs[sp].id;
                return out;
            }
            cornerJoint[k] = true;
            continue;
        }
        Point2 best = m;
        double bd = 1e300;
        for (const Point2& x : intersections(off[jt.i], off[jt.j]))
            if ((x - m).norm() < bd) bd = (x - m).norm(), best = x;
        q1 = q2 = best;
    }
    for (size_t k = 0; k < n; ++k) {
        if (!freeEnds[k]) continue;
        if (!(hi[k] > lo[k])) {
            out.error = "sources", out.errorId = an.cs[k].id;
            return out;
        }
        const spline::Edit e = spline::offset(an.cs[k].sc, side[k] * d, OFFSET_CURVE_TOL, OFFSET_CURVE_MAX_POLES, lo[k], hi[k]);
        if (!e.error.empty()) {
            out.error = e.error == "distance" ? "distance" : "sources";
            if (out.error == "sources") out.errorId = an.cs[k].id;
            return out;
        }
        off[k].sc = e.curve;
        off[k].a = off[k].sc.poles.front(), off[k].b = off[k].sc.poles.back();
    }
    for (size_t k = 0; k < joints.size(); ++k) {
        if (!cornerJoint[k]) continue;
        const auto& jt = joints[k];
        Point2& q1 = jt.iEnd ? off[jt.i].b : off[jt.i].a;
        Point2& q2 = jt.jEnd ? off[jt.j].b : off[jt.j].a;
        if (!isSpline(jt.i)) q1 = q2;
        else if (!isSpline(jt.j)) q2 = q1;
    }
    auto& items = out.items;
    auto point = [&](const std::string& role, const Point2& p) {
        Entity e;
        e.id = "@" + role, e.type = EntityType::Point, e.x = p.x(), e.y = p.y();
        items.push_back({role, e, std::nullopt});
    };
    auto con = [&](const std::string& role, const std::string& type, std::vector<std::string> refs) -> Constraint& {
        Constraint c;
        c.id = "@" + role, c.type = type, c.refs = std::move(refs);
        items.push_back({role, std::nullopt, c});
        return *items.back().constraint;
    };
    auto endRole = [&](size_t k, bool end) {
        const std::string seg = "seg" + std::to_string(k);
        if (an.cs[k].kind == Curve::Spline) return seg + "/pole" + std::to_string(end ? off[k].sc.poles.size() - 1 : 0);
        return an.cs[k].kind == Curve::Line ? seg + (end ? "/p2" : "/p1") : seg + (end ? "/end" : "/start");
    };
    std::vector<size_t> run(n);
    for (size_t k = 0; k < n; ++k) run[k] = k;
    std::function<size_t(size_t)> root = [&](size_t k) { return run[k] == k ? k : run[k] = root(run[k]); };
    std::vector<bool> tangency(joints.size(), false);
    for (size_t k = 0; k < joints.size(); ++k) {
        if (!tangentJoint[k]) continue;
        const size_t a = root(joints[k].i), b = root(joints[k].j);
        if (a == b) continue;
        run[std::max(a, b)] = std::min(a, b);
        tangency[k] = true;
    }
    std::map<size_t, std::vector<size_t>> anchorsOf;
    for (size_t k = 0; k < joints.size(); ++k)
        if (splineJoint[k] && !cornerJoint[k] && !(isSpline(joints[k].i) && isSpline(joints[k].j)))
            anchorsOf[root(isSpline(joints[k].i) ? joints[k].j : joints[k].i)].push_back(k);
    std::map<size_t, size_t> released;
    for (const auto& [r, ks] : anchorsOf) {
        if (ks.size() > 2) {
            const auto& jt = joints[ks[2]];
            out.error = "sources", out.errorId = an.cs[isSpline(jt.i) ? jt.i : jt.j].id;
            return out;
        }
        if (ks.size() == 2) released[isSpline(joints[ks[0]].i) ? joints[ks[0]].j : joints[ks[0]].i] = ks[0];
    }
    for (size_t k = 0; k < n; ++k) {
        const std::string seg = "seg" + std::to_string(k);
        const Curve& o = off[k];
        Entity e;
        e.id = "@" + seg;
        std::string dimPoint;
        if (o.kind == Curve::Spline) {
            e.type = EntityType::BSpline;
            for (size_t j = 0; j < o.sc.poles.size(); ++j) {
                point(seg + "/pole" + std::to_string(j), o.sc.poles[j]);
                e.poles.push_back("@" + seg + "/pole" + std::to_string(j));
            }
            e.degree = o.sc.degree, e.knots = o.sc.knots, e.mults = o.sc.mults, e.periodic = o.sc.periodic;
            items.push_back({seg, e, std::nullopt});
            con("rel" + std::to_string(k), "offsetCurve", {an.cs[k].id, "@" + seg}).target =
                freeEnds[k] ? std::vector<double>{side[k] * d, lo[k], hi[k], double(freeEnds[k])} : std::vector<double>{side[k] * d};
            continue;
        }
        if (o.kind == Curve::Line) {
            point(seg + "/p1", o.a), point(seg + "/p2", o.b);
            e.type = EntityType::Line, e.p1 = "@" + seg + "/p1", e.p2 = "@" + seg + "/p2";
            dimPoint = seg + "/p1";
        } else if (o.kind == Curve::Arc) {
            point(seg + "/center", o.c), point(seg + "/start", o.a), point(seg + "/end", o.b);
            e.type = EntityType::Arc, e.center = "@" + seg + "/center", e.start = "@" + seg + "/start", e.end = "@" + seg + "/end";
            dimPoint = seg + "/start";
        } else {
            point(seg + "/center", o.c);
            e.type = EntityType::Circle, e.center = "@" + seg + "/center", e.r = o.r;
        }
        items.push_back({seg, e, std::nullopt});
        if (o.kind == Curve::Circle) {
            point(seg + "/on", o.c + Point2(o.r, 0));
            dimPoint = seg + "/on";
        }
        if (!released.count(k)) con("rel" + std::to_string(k), o.kind == Curve::Line ? "parallel" : "concentric", {an.cs[k].id, "@" + seg});
        if (o.kind == Curve::Circle) con("on" + std::to_string(k), "pointOnObject", {"@" + dimPoint, "@" + seg});
        if (root(k) != k) continue;
        if (anchorsOf.count(k)) continue;
        Constraint& dim = con("dim" + std::to_string(k), "distance", {"@" + dimPoint, an.cs[k].id});
        dim.value = valueText;
        dim.driving = true;
        Branch b;
        b.kind = Branch::Kind::Side;
        if (o.kind == Curve::Line) {
            b.side = side[k];
        } else {
            b.side = o.r > an.cs[k].r ? 1 : -1;
            dim.arc = "near";
        }
        dim.branch = b;
    }
    for (size_t k = 0; k < joints.size(); ++k) {
        const auto& jt = joints[k];
        if (isSpline(jt.i) && isSpline(jt.j) && !cornerJoint[k]) continue;
        con("join" + std::to_string(k), "coincident", {"@" + endRole(jt.i, jt.iEnd), "@" + endRole(jt.j, jt.jEnd)});
        if (cornerJoint[k]) continue;
        if (splineJoint[k]) {
            const size_t c = isSpline(jt.i) ? jt.j : jt.i, sp = isSpline(jt.i) ? jt.i : jt.j;
            if (const auto it = released.find(c); it != released.end() && it->second == k && off[c].kind == Curve::Arc)
                con("tan" + std::to_string(k), "tangent", {"@seg" + std::to_string(c), "@seg" + std::to_string(sp)});
            continue;
        }
        if (!tangency[k]) continue;
        const bool lineFirst = off[jt.i].kind == Curve::Line || off[jt.j].kind != Curve::Line;
        const size_t f = lineFirst ? jt.i : jt.j, g = lineFirst ? jt.j : jt.i;
        Constraint& tc = con("tan" + std::to_string(k), "tangent", {"@seg" + std::to_string(f), "@seg" + std::to_string(g)});
        Branch tb;
        const Curve &cf = off[f], &cg = off[g];
        if (cf.kind == Curve::Line) {
            tb.kind = Branch::Kind::Side;
            tb.side = cross2(cf.b - cf.a, cg.c - cf.a) >= 0 ? 1 : -1;
        } else {
            tb.kind = Branch::Kind::Contact;
            const double dc = (cf.c - cg.c).norm();
            tb.contact = std::abs(dc - (cf.r + cg.r)) <= std::abs(dc - std::abs(cf.r - cg.r)) ? "External" : cf.r >= cg.r ? "Internal1" : "Internal2";
        }
        tc.branch = tb;
    }
    return out;
}

bool derivedOffsetDimension(const SketchData& s, const std::string& constraintId) {
    const Group* g = s.groupOfMember(constraintId);
    if (!g || g->type != "offset") return false;
    std::string lead, own;
    long best = -1;
    for (const auto& m : g->members) {
        if (m.role.rfind("dim", 0) != 0) continue;
        const long i = std::strtol(m.role.c_str() + 3, nullptr, 10);
        if (best < 0 || i < best) best = i, lead = m.id;
        if (m.id == constraintId) own = m.id;
    }
    return !own.empty() && own != lead;
}

std::vector<std::string> contourOf(const SketchData& s, const std::string& curve) {
    const auto c0 = curveOf(s, curve);
    if (!c0) return {};
    if (c0->closedSelf()) return {curve};
    std::vector<Curve> cs;
    size_t start = 0;
    for (const auto& e : s.entities) {
        if (e.type != EntityType::Line && e.type != EntityType::Arc && e.type != EntityType::Projected && e.type != EntityType::Bezier &&
            e.type != EntityType::BSpline)
            continue;
        const auto k = curveOf(s, e.id);
        if (!k || k->closedSelf() || k->construction != c0->construction) continue;
        if (e.id == curve) start = cs.size();
        cs.push_back(*k);
    }
    const Joints g = joinEnds(&s, cs);
    std::vector<std::string> out{curve};
    size_t cur = start;
    bool fwd = true;
    for (size_t guard = 0; guard <= cs.size(); ++guard) {
        const int exitEnd = int(2 * cur + (fwd ? 1 : 0));
        if (g.at.at(g.node[exitEnd]).size() != 2) return {};
        const int other = otherEnd(g, exitEnd);
        const size_t j = size_t(other / 2);
        if (j == start) return other % 2 == 0 ? out : std::vector<std::string>{};
        if (std::find(out.begin(), out.end(), cs[j].id) != out.end()) return {};
        out.push_back(cs[j].id);
        cur = j, fwd = other % 2 == 0;
    }
    return {};
}

std::vector<std::string> edgeContour(const std::vector<std::pair<std::string, Projection>>& curves, const std::string& start) {
    auto near = [](const Point2& a, const Point2& b) { return (a - b).norm() <= OFFSET_JOINT_TOL; };
    auto same = [&](const Curve& p, const Curve& q) {
        if (p.kind != q.kind) return false;
        if (p.kind == Curve::Line) return (near(p.a, q.a) && near(p.b, q.b)) || (near(p.a, q.b) && near(p.b, q.a));
        if (!near(p.c, q.c) || std::abs(p.r - q.r) > OFFSET_JOINT_TOL) return false;
        return p.kind == Curve::Circle || (near(p.a, q.a) && near(p.b, q.b));
    };
    std::vector<Curve> cs;
    for (const auto& [name, g] : curves) {
        SketchData one;
        Entity e;
        e.id = name, e.type = EntityType::Projected;
        one.entities.push_back(e);
        one.projections[name] = g;
        const auto k = curveOf(one, name);
        if (!k) continue;
        auto dup = std::find_if(cs.begin(), cs.end(), [&](const Curve& x) { return same(x, *k); });
        if (dup == cs.end()) cs.push_back(*k);
        else if (name == start) *dup = *k;
    }
    size_t s0 = cs.size();
    for (size_t k = 0; k < cs.size(); ++k)
        if (cs[k].id == start) s0 = k;
    if (s0 == cs.size()) return {};
    if (cs[s0].kind == Curve::Circle) return {start};
    const Joints g = joinEnds(nullptr, cs);
    auto tangent = [&](size_t k, bool fwd, bool atEnd) -> Point2 {
        const Curve& c = cs[k];
        Point2 t;
        if (c.kind == Curve::Line) {
            t = (c.b - c.a).normalized();
        } else {
            const bool atB = fwd == atEnd;
            t = geom2::perp(((atB ? c.b : c.a) - c.c).normalized());
        }
        return fwd ? t : Point2(-t);
    };
    struct Trace {
        bool ok = false;
        std::vector<std::pair<size_t, bool>> items;
    };
    auto trace = [&](bool left) {
        Trace tr;
        tr.items = {{s0, true}};
        std::set<size_t> used{s0};
        for (size_t guard = 0; guard <= cs.size(); ++guard) {
            const auto [k, fwd] = tr.items.back();
            const int exitEnd = int(2 * k + (fwd ? 1 : 0));
            const Point2 t = tangent(k, fwd, true);
            int best = -1;
            double ba = 0;
            for (int e : g.at.at(g.node[exitEnd])) {
                if (e / 2 == int(k)) continue;
                const bool f = e % 2 == 0;
                const Point2 t2 = tangent(size_t(e / 2), f, false);
                const double ang = std::atan2(cross2(t, t2), t.dot(t2));
                if (best < 0 || (left ? ang > ba : ang < ba)) best = e, ba = ang;
            }
            if (best < 0) return tr;
            const size_t j = size_t(best / 2);
            const bool f = best % 2 == 0;
            if (j == s0) {
                tr.ok = f;
                return tr;
            }
            if (!used.insert(j).second) return tr;
            tr.items.push_back({j, f});
        }
        return tr;
    };
    auto area = [&](const Trace& tr) {
        const auto poly = chainPolygon(cs, tr.items);
        double a = 0;
        for (size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++) a += cross2(poly[j], poly[i]);
        return std::abs(a) / 2;
    };
    const Trace l = trace(true), r = trace(false);
    const Trace* pick = nullptr;
    if (l.ok && r.ok) pick = area(r) > area(l) * (1 + 1e-9) ? &r : &l;
    else if (l.ok) pick = &l;
    else if (r.ok) pick = &r;
    if (!pick) return {};
    std::vector<std::string> out;
    for (const auto& [k, f] : pick->items) out.push_back(cs[k].id);
    return out;
}

}
