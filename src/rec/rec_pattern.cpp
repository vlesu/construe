// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "rec/rec_internal.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <numeric>

namespace construe::rec::detail {

namespace {

using C2 = kernel::Curve2::Kind;

struct Loop {
    std::vector<kernel::Curve2> curves;
    Point2 centroid = Point2::Zero();
    double length = 0;
    int lines = 0, arcs = 0, circles = 0, splines = 0;
    Eigen::AlignedBox2d box;
};

double arcSweep(const kernel::Curve2& c) {
    const double a0 = std::atan2(c.start.y() - c.center.y(), c.start.x() - c.center.x());
    double a1 = std::atan2(c.end.y() - c.center.y(), c.end.x() - c.center.x());
    while (a1 <= a0 + 1e-12) a1 += 2 * PI;
    return a1 - a0;
}

std::optional<std::vector<Loop>> loopsOf(const std::vector<kernel::Curve2>& cs) {
    const size_t n = cs.size();
    std::vector<size_t> parent(n);
    std::iota(parent.begin(), parent.end(), size_t(0));
    std::function<size_t(size_t)> find = [&](size_t x) { return parent[x] == x ? x : parent[x] = find(parent[x]); };
    auto ends = [&](const kernel::Curve2& c) -> std::vector<Point2> {
        if (c.kind == C2::Line) return {c.p1, c.p2};
        if (c.kind == C2::Arc) return {c.start, c.end};
        if (c.kind == C2::Spline && !c.spline.periodic && !c.spline.poles.empty()) return {c.spline.poles.front(), c.spline.poles.back()};
        return {};
    };
    for (size_t i = 0; i < n; ++i) {
        if (cs[i].kind == C2::Point) return std::nullopt;
        if (cs[i].kind == C2::Spline && (cs[i].spline.poles.size() < 2 || !spline::validate(cs[i].spline).empty())) return std::nullopt;
        for (const auto& p : ends(cs[i])) {
            bool matched = false;
            for (size_t j = 0; j < n; ++j) {
                if (j == i) continue;
                for (const auto& q : ends(cs[j]))
                    if ((p - q).norm() <= REC_LIN_TOL * 10) {
                        matched = true;
                        parent[find(i)] = find(j);
                    }
            }
            if (!matched) return std::nullopt;
        }
    }
    std::map<size_t, Loop> by;
    std::vector<size_t> order;
    for (size_t i = 0; i < n; ++i) {
        const size_t r = find(i);
        if (!by.count(r)) order.push_back(r);
        Loop& L = by[r];
        const auto& c = cs[i];
        L.curves.push_back(c);
        double len = 0;
        Point2 m;
        if (c.kind == C2::Line) {
            len = (c.p2 - c.p1).norm();
            m = (c.p1 + c.p2) / 2;
            L.box.extend(c.p1), L.box.extend(c.p2);
            ++L.lines;
        } else if (c.kind == C2::Arc) {
            const double sw = arcSweep(c);
            len = c.radius * sw;
            const double a0 = std::atan2(c.start.y() - c.center.y(), c.start.x() - c.center.x()), am = a0 + sw / 2;
            m = c.center + c.radius * (std::sin(sw / 2) / (sw / 2)) * Point2(std::cos(am), std::sin(am));
            L.box.extend(c.start), L.box.extend(c.end);
            for (int q = 0; q < 4; ++q) {
                double a = q * PI / 2;
                while (a < a0) a += 2 * PI;
                if (a <= a0 + sw) L.box.extend(c.center + c.radius * Point2(std::cos(a), std::sin(a)));
            }
            ++L.arcs;
        } else if (c.kind == C2::Spline) {
            const auto f = spline::expand(c.spline);
            const auto ts = spline::flattenParams(f, REC_LIN_TOL * 10);
            m = Point2::Zero();
            Point2 prev = spline::eval(f, ts.front());
            L.box.extend(prev);
            for (size_t q = 1; q < ts.size(); ++q) {
                const Point2 cur = spline::eval(f, ts[q]);
                const double l = (cur - prev).norm();
                len += l;
                m += (prev + cur) / 2 * l;
                L.box.extend(cur);
                prev = cur;
            }
            m = len > 0 ? Point2(m / len) : prev;
            ++L.splines;
        } else {
            len = 2 * PI * c.radius;
            m = c.center;
            L.box.extend(c.center - Point2(c.radius, c.radius)), L.box.extend(c.center + Point2(c.radius, c.radius));
            ++L.circles;
        }
        L.centroid += m * len;
        L.length += len;
    }
    std::vector<Loop> out;
    for (size_t r : order) {
        Loop L = by[r];
        if (L.length > 0) L.centroid /= L.length;
        out.push_back(L);
    }
    return out;
}

bool sameKindCounts(const Loop& a, const Loop& b) {
    return a.lines == b.lines && a.arcs == b.arcs && a.circles == b.circles && a.splines == b.splines && a.curves.size() == b.curves.size() &&
           std::abs(a.length - b.length) <= REC_LIN_TOL * 100;
}

struct Curve3 {
    C2 kind;
    Point3 a, b, c;
    double r = 0;
    std::vector<Point3> poles;
    spline::Curve spline;
    template <class F>
    void apply(const F& f) {
        a = f(a), b = f(b), c = f(c);
        for (auto& q : poles) q = f(q);
    }
};
Curve3 toWorld(const kernel::Curve2& k, const Plane& P) {
    Curve3 w{k.kind, Point3::Zero(), Point3::Zero(), Point3::Zero(), k.radius, {}, {}};
    if (k.kind == C2::Line) w.a = P.toWorld(k.p1), w.b = P.toWorld(k.p2);
    else if (k.kind == C2::Spline) {
        w.spline = k.spline;
        for (const auto& q : k.spline.poles) w.poles.push_back(P.toWorld(q));
        w.a = P.toWorld(k.p1), w.b = P.toWorld(k.p2);
    }
    else if (k.kind == C2::Arc) w.c = P.toWorld(k.center), w.a = P.toWorld(k.start), w.b = P.toWorld(k.end);
    else w.c = P.toWorld(k.center);
    return w;
}
kernel::Curve2 toLocal(const Curve3& w, const Plane& P, bool swapArc) {
    kernel::Curve2 k;
    k.kind = w.kind;
    k.radius = w.r;
    if (w.kind == C2::Line) k.p1 = P.toLocal(w.a), k.p2 = P.toLocal(w.b);
    else if (w.kind == C2::Spline) {
        k.spline = w.spline;
        for (size_t i = 0; i < w.poles.size(); ++i) k.spline.poles[i] = P.toLocal(w.poles[i]);
        k.p1 = P.toLocal(w.a), k.p2 = P.toLocal(w.b);
    } else if (w.kind == C2::Arc) {
        k.center = P.toLocal(w.c);
        k.start = P.toLocal(swapArc ? w.b : w.a);
        k.end = P.toLocal(swapArc ? w.a : w.b);
    } else {
        k.center = P.toLocal(w.c);
    }
    return k;
}

bool sameCurveSet(const std::vector<kernel::Curve2>& a, const std::vector<kernel::Curve2>& b) {
    if (a.size() != b.size()) return false;
    std::vector<bool> used(b.size(), false);
    for (const auto& x : a) {
        bool f = false;
        for (size_t j = 0; j < b.size() && !f; ++j)
            if (!used[j] && sameCurve(x, b[j], REC_LIN_TOL * 100)) used[j] = true, f = true;
        if (!f) return false;
    }
    return true;
}

std::optional<std::string> mirrorOf(const Loop& a, const Loop& b, const Plane& P) {
    const Point3 ca = P.toWorld(a.centroid), cb = P.toWorld(b.centroid);
    for (const auto& [name, n] : detail::datumPlaneNormals()) {
        if (std::abs(((ca + cb) / 2).dot(n)) > REC_LIN_TOL * 100) continue;
        const Vec3 v = cb - ca;
        if (v.norm() <= REC_LIN_TOL * 100 || !parallel(v, n, REC_ANGLE_TOL * 100)) continue;
        std::vector<kernel::Curve2> moved;
        for (const auto& c : a.curves) {
            Curve3 w = toWorld(c, P);
            w.apply([&](const Point3& p) { return reflect(p, n); });
            moved.push_back(toLocal(w, P, true));
        }
        if (sameCurveSet(moved, b.curves)) return name;
    }
    return std::nullopt;
}

}

std::optional<PatternFit> fitPattern(const std::vector<Point3>& ptsIn, const Vec3& nIn) {
    const size_t N = ptsIn.size();
    if (N < 2) return std::nullopt;
    const Vec3 n = nIn.normalized();
    std::vector<size_t> idx(N);
    std::iota(idx.begin(), idx.end(), size_t(0));
    std::sort(idx.begin(), idx.end(), [&](size_t a, size_t b) { return lexLess3(ptsIn[a], ptsIn[b]); });
    for (size_t i = 1; i < N; ++i)
        if ((ptsIn[idx[i]] - ptsIn[idx[i - 1]]).norm() <= REC_LIN_TOL * 100) return std::nullopt;
    PatternFit fit;
    fit.seed = idx[0];
    const Point3 p0 = ptsIn[idx[0]];
    fit.motion.assign(N, Motion{});
    if (N >= 3) {
        Point3 o = Point3::Zero();
        for (const auto& p : ptsIn) o += p;
        o /= double(N);
        bool ok = true;
        for (const auto& p : ptsIn) ok = ok && std::abs((p - o).dot(n)) <= REC_LIN_TOL * 100;
        const double R = (p0 - o).norm();
        ok = ok && R > REC_LIN_TOL * 100;
        for (const auto& p : ptsIn) ok = ok && std::abs((p - o).norm() - R) <= REC_LIN_TOL * 100;
        if (ok) {
            Vec3 ax = -n;
            const Vec3 u = (p0 - o).normalized();
            std::vector<double> ang(N);
            for (size_t i = 0; i < N; ++i) {
                const Vec3 r = ptsIn[i] - o;
                double t = std::atan2(ax.dot(u.cross(r)), u.dot(r));
                if (t < -1e-9) t += 2 * PI;
                ang[i] = t;
            }
            std::vector<double> sorted = ang;
            std::sort(sorted.begin(), sorted.end());
            for (size_t i = 0; i < N; ++i) ok = ok && std::abs(sorted[i] - 2 * PI * double(i) / double(N)) <= 1e-6;
            if (ok) {
                fit.circular = true;
                fit.origin = o;
                fit.axis = ax;
                fit.count = int(N);
                for (size_t i = 0; i < N; ++i) {
                    fit.motion[i].rotate = true;
                    fit.motion[i].angle = ang[i];
                }
                return fit;
            }
        }
    }
    std::vector<Op::Direction> dirs;
    size_t total = 1;
    for (int axi = 0; axi < 3; ++axi) {
        Vec3 e = Vec3::Zero();
        e[axi] = 1;
        std::vector<double> vals;
        for (const auto& p : ptsIn) {
            bool seen = false;
            for (double v : vals) seen = seen || std::abs(v - p[axi]) <= REC_LIN_TOL * 10;
            if (!seen) vals.push_back(p[axi]);
        }
        if (vals.size() < 2) continue;
        if (!perpendicular(e, n, 1e-9)) return std::nullopt;
        std::sort(vals.begin(), vals.end());
        const double step = vals[1] - vals[0];
        for (size_t i = 1; i < vals.size(); ++i)
            if (std::abs(vals[i] - vals[0] - step * double(i)) > REC_LIN_TOL * 10) return std::nullopt;
        dirs.push_back({e, int(vals.size()), step});
        total *= vals.size();
    }
    if (dirs.empty() || dirs.size() > 2 || total != N) return std::nullopt;
    fit.linear = dirs;
    for (size_t i = 0; i < N; ++i) fit.motion[i].shift = ptsIn[i] - p0;
    return fit;
}

std::vector<Op> splitPatterns(const std::vector<Op>& block) {
    std::vector<Op> out;
    for (const Op& op : block) {
        const int shift = int(out.size()) - int(&op - block.data());
        auto keep = [&] {
            Op o = op;
            if (o.target >= 0) o.target += shift;
            out.push_back(o);
        };
        if (op.kind != Op::Kind::Extrude || op.curves.size() < 2) {
            keep();
            continue;
        }
        auto loops = loopsOf(op.curves);
        if (!loops || loops->size() < 2) {
            keep();
            continue;
        }
        const auto& L = *loops;
        std::vector<bool> isFree(L.size(), true);
        for (size_t i = 0; i < L.size(); ++i)
            for (size_t j = 0; j < L.size(); ++j) {
                if (i == j) continue;
                Eigen::AlignedBox2d a = L[i].box, b = L[j].box;
                a.min().array() -= REC_LIN_TOL * 10, a.max().array() += REC_LIN_TOL * 10;
                if (a.intersects(b)) isFree[i] = false;
            }
        std::vector<bool> taken(L.size(), false);
        std::vector<bool> tried(L.size(), false);
        struct Group {
            size_t seed;
            PatternFit fit;
            std::vector<size_t> members;
            std::string mirror;
            std::string mirror2;
            bool three = false;
        };
        std::vector<Group> groups;
        for (size_t i = 0; i < L.size(); ++i) {
            if (!isFree[i] || taken[i] || tried[i]) continue;
            std::vector<size_t> m{i};
            for (size_t j = i + 1; j < L.size(); ++j)
                if (isFree[j] && !taken[j] && !tried[j] && sameKindCounts(L[i], L[j])) m.push_back(j);
            auto doubleMirror = [&]() -> bool {
                if (m.size() != 3 && m.size() != 4) return false;
                size_t sd = m[0];
                for (size_t x : m)
                    if (lexLess3(op.plane.toWorld(L[x].centroid), op.plane.toWorld(L[sd].centroid))) sd = x;
                if (m.size() == 3) {
                    for (size_t c : m) {
                        std::vector<size_t> o;
                        for (size_t x : m)
                            if (x != c) o.push_back(x);
                        const auto p1 = mirrorOf(L[c], L[o[0]], op.plane), p2 = mirrorOf(L[c], L[o[1]], op.plane);
                        if (!p1 || !p2 || *p1 == *p2) continue;
                        for (size_t x : m) taken[x] = true;
                        groups.push_back({c, PatternFit{}, m, *p1, *p2, true});
                        return true;
                    }
                    return false;
                }
                for (size_t a : m) {
                    if (a == sd) continue;
                    const auto p1 = mirrorOf(L[sd], L[a], op.plane);
                    if (!p1) continue;
                    std::vector<size_t> rest;
                    for (size_t x : m)
                        if (x != sd && x != a) rest.push_back(x);
                    for (int sw = 0; sw < 2; ++sw) {
                        const size_t b = rest[size_t(sw)], c = rest[size_t(1 - sw)];
                        const auto p2 = mirrorOf(L[sd], L[b], op.plane);
                        if (!p2 || *p2 == *p1) continue;
                        const auto p3 = mirrorOf(L[a], L[c], op.plane);
                        if (!p3 || *p3 != *p2) continue;
                        for (size_t x : m) taken[x] = true;
                        groups.push_back({sd, PatternFit{}, m, *p1, *p2, false});
                        return true;
                    }
                }
                return false;
            };
            auto giveUp = [&] {
                if (doubleMirror()) return;
                for (size_t x : m) tried[x] = true;
            };
            if (m.size() < 2) continue;
            if (m.size() == 2) {
                const bool firstSeed = !lexLess3(op.plane.toWorld(L[m[1]].centroid), op.plane.toWorld(L[m[0]].centroid));
                const size_t sd = firstSeed ? m[0] : m[1], other = firstSeed ? m[1] : m[0];
                if (auto plane = mirrorOf(L[sd], L[other], op.plane)) {
                    for (size_t x : m) taken[x] = true;
                    groups.push_back({sd, PatternFit{}, m, *plane, {}, false});
                    continue;
                }
            }
            std::vector<Point3> pts;
            for (size_t x : m) pts.push_back(op.plane.toWorld(L[x].centroid));
            auto fit = fitPattern(pts, op.plane.normal);
            if (!fit) {
                giveUp();
                continue;
            }
            const Loop& seed = L[m[fit->seed]];
            bool ok = true;
            for (size_t q = 0; q < m.size() && ok; ++q) {
                if (q == fit->seed) continue;
                const Motion& mv = fit->motion[q];
                const Motion& m0 = fit->motion[fit->seed];
                std::vector<kernel::Curve2> moved;
                for (const auto& c : seed.curves) {
                    Curve3 w = toWorld(c, op.plane);
                    auto apply = [&](const Point3& p) -> Point3 {
                        if (mv.rotate) return fit->origin + rotateAbout(p - fit->origin, fit->axis.normalized(), mv.angle - m0.angle);
                        return p + mv.shift - m0.shift;
                    };
                    w.apply(apply);
                    moved.push_back(toLocal(w, op.plane, false));
                }
                ok = sameCurveSet(moved, L[m[q]].curves);
            }
            if (!ok) {
                giveUp();
                continue;
            }
            for (size_t x : m) taken[x] = true;
            groups.push_back({m[fit->seed], *fit, m, {}, {}, false});
        }
        if (groups.empty()) {
            keep();
            continue;
        }
        Op rest = op;
        rest.curves.clear();
        for (size_t i = 0; i < L.size(); ++i)
            if (!taken[i]) rest.curves.insert(rest.curves.end(), L[i].curves.begin(), L[i].curves.end());
        if (!rest.curves.empty()) {
            if (rest.target >= 0) rest.target += shift;
            out.push_back(rest);
        }
        for (const auto& g : groups) {
            Op seed = op;
            seed.target = -1;
            seed.curves = L[g.seed].curves;
            out.push_back(seed);
            if (!g.mirror.empty()) {
                Op mi;
                mi.kind = Op::Kind::Mirror;
                mi.target = int(out.size()) - 1;
                mi.mirrorPlane = g.mirror;
                out.push_back(mi);
                if (!g.mirror2.empty()) {
                    Op m2;
                    m2.kind = Op::Kind::Mirror;
                    m2.target = int(out.size()) - (g.three ? 2 : 1);
                    m2.both = !g.three;
                    m2.mirrorPlane = g.mirror2;
                    out.push_back(m2);
                }
                continue;
            }
            Op p;
            p.kind = Op::Kind::Pattern;
            p.target = int(out.size()) - 1;
            p.plane = op.plane;
            for (size_t x : g.members) p.curves.insert(p.curves.end(), L[x].curves.begin(), L[x].curves.end());
            if (g.fit.circular) {
                p.circular = true;
                p.axisOrigin = g.fit.origin;
                p.axisDir = g.fit.axis;
                p.count = g.fit.count;
            } else {
                p.linear = g.fit.linear;
            }
            out.push_back(p);
        }
    }
    return out;
}

namespace {

struct ExtrudeTool {
    std::vector<Curve3> curves;
    Vec3 dir;
    Point3 origin;
};
ExtrudeTool toolOf(const Op& op) {
    ExtrudeTool t;
    for (const auto& c : op.curves) t.curves.push_back(toWorld(c, op.plane));
    t.dir = op.reverse ? Vec3(-op.plane.normal) : op.plane.normal;
    t.origin = op.plane.origin;
    return t;
}
bool plainExtrude(const Op& op) {
    return op.kind == Op::Kind::Extrude && op.target < 0 && !op.text && op.sketchOf < 0 && op.shared.empty() && !op.curves.empty();
}
template <class F, class D>
bool sameToolMoved(const Op& a, const Op& b, const F& f, const D& df) {
    if (a.cut != b.cut || a.through != b.through || a.both != b.both || std::abs(a.depth - b.depth) > REC_LIN_TOL * 10) return false;
    if (a.curves.size() != b.curves.size()) return false;
    const ExtrudeTool ta = toolOf(a), tb = toolOf(b);
    if ((df(ta.dir) - tb.dir).norm() > REC_ANGLE_TOL * 100) return false;
    if (std::abs((f(ta.origin) - tb.origin).dot(tb.dir)) > REC_LIN_TOL * 100) return false;
    const bool reflection = df(Vec3::UnitX()).cross(df(Vec3::UnitY())).dot(df(Vec3::UnitZ())) < 0;
    std::vector<kernel::Curve2> moved;
    for (auto w : ta.curves) {
        w.apply(f);
        moved.push_back(toLocal(w, b.plane, reflection != (b.plane.normal.dot(df(a.plane.normal)) < 0)));
    }
    return sameCurveSet(moved, b.curves);
}

}

std::vector<Op> copiesOfOperations(const std::vector<Op>& block) {
    std::vector<Op> out;
    std::vector<int> newIndex(block.size(), -1);
    std::vector<bool> taken(block.size(), false);
    auto emit = [&](Op o, size_t from) {
        if (o.target >= 0) o.target = newIndex[size_t(o.target)];
        newIndex[from] = int(out.size());
        out.push_back(std::move(o));
    };
    auto passable = [&](size_t q, const Op& op) {
        const Op& o = block[q];
        return taken[q] || (o.kind == Op::Kind::Extrude && o.cut == op.cut && o.target < 0 && o.sketchOf < 0);
    };
    for (size_t i = 0; i < block.size(); ++i) {
        if (taken[i]) continue;
        const Op& op = block[i];
        if (!plainExtrude(op)) {
            emit(op, i);
            continue;
        }
        if (i + 1 < block.size() && !taken[i + 1] && plainExtrude(block[i + 1])) {
            std::optional<std::string> plane;
            for (const auto& [name, n] : datumPlaneNormals()) {
                if (plane) break;
                auto f = [&](const Point3& p) { return reflect(p, n); };
                auto df = [&](const Vec3& v) { return Vec3(v - 2 * v.dot(n) * n); };
                if (sameToolMoved(op, block[i + 1], f, df)) plane = name;
            }
            if (plane) {
                emit(op, i);
                Op mi;
                mi.kind = Op::Kind::Mirror;
                mi.target = newIndex[i];
                mi.mirrorPlane = *plane;
                newIndex[i + 1] = int(out.size());
                taken[i + 1] = true;
                out.push_back(mi);
                continue;
            }
        }
        std::vector<size_t> copies;
        Vec3 step = Vec3::Zero();
        std::string axis;
        const ExtrudeTool a = toolOf(op);
        for (size_t j = i + 1; j < block.size(); ++j) {
            if (taken[j]) continue;
            bool copy = false;
            if (plainExtrude(block[j])) {
                const ExtrudeTool b = toolOf(block[j]);
                const auto at = [](const Curve3& c) { return c.kind == C2::Line || c.kind == C2::Spline ? c.a : c.c; };
                const Vec3 v = at(b.curves[0]) - at(a.curves[0]);
                std::string ax = axis;
                Vec3 st = step;
                if (copies.empty())
                    for (const auto& [name, d] : datumAxisDirections())
                        if (v.norm() > REC_LIN_TOL * 100 && parallel(v, d, REC_ANGLE_TOL * 100)) ax = name, st = v;
                auto f = [&](const Point3& p) { return Point3(p + v); };
                auto df = [](const Vec3& d) { return d; };
                copy = !ax.empty() && (v - double(copies.size() + 1) * st).norm() <= REC_LIN_TOL * 100 && sameToolMoved(op, block[j], f, df);
                if (copy) {
                    axis = ax;
                    step = st;
                    copies.push_back(j);
                }
            }
            if (!copy && !passable(j, op)) break;
        }
        emit(op, i);
        if (copies.empty()) continue;
        Op p;
        p.kind = Op::Kind::Pattern;
        p.target = newIndex[i];
        p.plane = op.plane;
        Vec3 dir = Vec3::UnitX();
        for (const auto& [name, d] : datumAxisDirections())
            if (name == axis) dir = d;
        p.linear = {{dir, int(copies.size() + 1), step.dot(dir)}};
        p.curves = op.curves;
        if (std::abs(step.normalized().dot(op.plane.normal)) < REC_ANGLE_TOL * 100)
            for (size_t q : copies)
                for (const auto& c : block[q].curves) p.curves.push_back(toLocal(toWorld(c, block[q].plane), op.plane, false));
        for (size_t q : copies) newIndex[q] = int(out.size()), taken[q] = true;
        out.push_back(p);
    }
    return out;
}

}

namespace construe::rec {

bool insideCurves(const std::vector<kernel::Curve2>& curves, const Point2& q) {
    using C2 = kernel::Curve2::Kind;
    const double chord = REC_LIN_TOL * 100;
    bool in = false;
    auto edge = [&](const Point2& a, const Point2& b) {
        if ((a.y() > q.y()) != (b.y() > q.y()) && q.x() < a.x() + (q.y() - a.y()) * (b.x() - a.x()) / (b.y() - a.y())) in = !in;
    };
    auto arc = [&](const Point2& c, double r, double a0, double th) {
        const double step = chord < r ? 2 * std::acos(1 - chord / r) : th;
        const int k = std::clamp(int(std::ceil(th / std::max(step, 1e-3))), 8, 4096);
        Point2 prev = c + r * Point2(std::cos(a0), std::sin(a0));
        for (int i = 1; i <= k; ++i) {
            const double t = a0 + th * i / k;
            const Point2 p = c + r * Point2(std::cos(t), std::sin(t));
            edge(prev, p);
            prev = p;
        }
    };
    for (const auto& c : curves) {
        if (c.kind == C2::Line) {
            edge(c.p1, c.p2);
        } else if (c.kind == C2::Circle) {
            arc(c.center, c.radius, 0, 2 * PI);
        } else if (c.kind == C2::Arc) {
            const Point2 s = c.start - c.center, e = c.end - c.center;
            const double a0 = std::atan2(s.y(), s.x());
            double th = std::atan2(e.y(), e.x()) - a0;
            while (th <= 0) th += 2 * PI;
            arc(c.center, s.norm(), a0, th);
        } else if (c.kind == C2::Spline) {
            const auto f = spline::expand(c.spline);
            const auto ts = spline::flattenParams(f, chord);
            for (size_t i = 1; i < ts.size(); ++i) edge(spline::eval(f, ts[i - 1]), spline::eval(f, ts[i]));
        }
    }
    return in;
}

}

namespace construe::rec::detail {

void mergeLevelOps(Plan& plan) {
    using K = Op::Kind;
    const size_t n = plan.ops.size();
    std::vector<char> targeted(n, 0);
    std::vector<int> spreadBy(n, -1);
    for (size_t j = 0; j < n; ++j) {
        const Op& o = plan.ops[j];
        if (o.target < 0) continue;
        const size_t t = size_t(o.target);
        const bool spreads = (o.kind == K::Pattern || o.kind == K::Mirror) && !o.points.empty() && plan.ops[t].kind == K::CircleCut && !targeted[t] && spreadBy[t] < 0;
        if (spreads) spreadBy[t] = int(j);
        else targeted[t] = 1, spreadBy[t] = -1;
    }
    const std::vector<Op> original = plan.ops;
    std::vector<char> merged(n, 0);
    for (size_t i = 0; i < n; ++i) {
        Op& o = plan.ops[i];
        if (o.kind != K::CircleCut || targeted[i]) continue;
        Op e;
        e.kind = K::Extrude;
        e.plane = o.plane;
        e.cut = true;
        e.reverse = true;
        e.through = o.through;
        e.both = o.both;
        e.depth = o.depth;
        for (const auto& p : spreadBy[i] >= 0 ? plan.ops[size_t(spreadBy[i])].points : o.points) {
            kernel::Curve2 c;
            c.kind = kernel::Curve2::Kind::Circle;
            c.center = o.plane.toLocal(p);
            c.radius = o.radius;
            e.curves.push_back(c);
        }
        o = e;
    }
    auto sameDepth = [](const Op& a, const Op& b) { return a.through || std::abs(a.depth - b.depth) <= REC_LIN_TOL * 100; };
    auto sameLevel = [](const Op& a, const Op& b) {
        if (a.kind != K::Extrude || b.kind != K::Extrude || a.text || b.text || a.cut != b.cut || a.through != b.through || a.both != b.both) return false;
        if (a.plane.normal.normalized().dot(b.plane.normal.normalized()) < 1 - REC_ANGLE_TOL && !(a.both && std::abs(a.plane.normal.normalized().dot(b.plane.normal.normalized())) > 1 - REC_ANGLE_TOL)) return false;
        if (a.reverse != b.reverse && !a.both) return false;
        return std::abs((b.plane.origin - a.plane.origin).dot(a.plane.normal.normalized())) <= REC_LIN_TOL * 100;
    };
    auto commutes = [&](const Op& a, bool cut) {
        if ((a.kind == K::Pattern || a.kind == K::Mirror) && a.target >= 0) return cut && (original[size_t(a.target)].kind == K::CircleCut || original[size_t(a.target)].kind == K::Hole);
        return (a.kind == K::Extrude && a.cut == cut && !a.text) || (cut && (a.kind == K::CircleCut || a.kind == K::Hole));
    };
    std::vector<char> gone(n, 0);
    std::vector<size_t> block(n);
    {
        size_t b = 0;
        for (size_t i = 0; i < n; ++i) {
            block[i] = b;
            if (plan.resume[i] == i + 1) ++b;
        }
    }
    auto curvesIn = [](const Op& a, const Op& b) {
        std::vector<kernel::Curve2> out;
        const bool flip = a.plane.normal.dot(b.plane.normal) < 0;
        auto m = [&](const Point2& q) { return a.plane.toLocal(b.plane.toWorld(q)); };
        for (auto c : b.curves) {
            c.p = m(c.p), c.p1 = m(c.p1), c.p2 = m(c.p2), c.center = m(c.center);
            const Point2 st = m(c.start), en = m(c.end);
            c.start = flip ? en : st, c.end = flip ? st : en;
            if (c.kind == kernel::Curve2::Kind::Spline)
                for (auto& q : c.spline.poles) q = m(q);
            out.push_back(c);
        }
        return out;
    };
    auto join = [&](size_t i, size_t j) {
        const auto cs = curvesIn(plan.ops[i], plan.ops[j]);
        plan.ops[i].curves.insert(plan.ops[i].curves.end(), cs.begin(), cs.end());
        gone[j] = 1;
        merged[i] = 1;
        for (size_t q = block[i] + 1; q <= block[j]; ++q)
            for (size_t x = 0; x < n; ++x)
                if (block[x] == q) block[x] = block[i];
    };
    std::vector<std::vector<size_t>> sharers(n);
    for (size_t i = 0; i < n; ++i) {
        if (gone[i] || plan.ops[i].kind != K::Extrude || targeted[i] || plan.ops[i].sketchOf >= 0) continue;
        for (size_t j = i + 1; j < n; ++j) {
            if (gone[j]) continue;
            if (!targeted[j] && plan.ops[j].sketchOf < 0 && sameLevel(plan.ops[i], plan.ops[j])) {
                if (sameDepth(plan.ops[i], plan.ops[j])) {
                    join(i, j);
                    continue;
                }
                auto s = std::find_if(sharers[i].begin(), sharers[i].end(), [&](size_t x) { return sameDepth(plan.ops[x], plan.ops[j]); });
                if (s != sharers[i].end()) {
                    join(*s, j);
                    continue;
                }
                Op& b = plan.ops[j];
                b.curves = curvesIn(plan.ops[i], b);
                b.plane = plan.ops[i].plane;
                b.sketchOf = int(i);
                sharers[i].push_back(j);
                merged[i] = merged[j] = 1;
                continue;
            }
            if (!commutes(plan.ops[j], plan.ops[i].cut)) break;
        }
    }
    for (size_t i = 0; i < n; ++i)
        for (size_t j : sharers[i]) plan.ops[i].shared.insert(plan.ops[i].shared.end(), plan.ops[j].curves.begin(), plan.ops[j].curves.end());
    for (size_t i = 0; i < n; ++i)
        if (!merged[i] && !gone[i]) plan.ops[i] = original[i];
        else if (spreadBy[i] >= 0) gone[size_t(spreadBy[i])] = 1;
    if (std::none_of(gone.begin(), gone.end(), [](char c) { return c != 0; })) return;
    std::vector<int> index(n, -1);
    std::vector<Op> ops;
    std::vector<kernel::Shape> after;
    std::vector<size_t> blockOf;
    size_t baseOps = 0;
    std::map<size_t, kernel::Shape> blockAfter;
    for (size_t i = 0; i < n; ++i) blockAfter[block[i]] = plan.after[i];
    for (size_t i = 0; i < n; ++i) {
        if (gone[i]) continue;
        index[i] = int(ops.size());
        if (i < plan.baseOps) ++baseOps;
        ops.push_back(plan.ops[i]);
        after.push_back(blockAfter[block[i]]);
        blockOf.push_back(block[i]);
    }
    std::vector<size_t> resume(ops.size(), ops.size());
    for (size_t i = ops.size(); i-- > 0;) resume[i] = i + 1 < ops.size() && blockOf[i + 1] == blockOf[i] ? resume[i + 1] : i + 1;
    for (auto& o : ops) {
        if (o.target >= 0) o.target = index[size_t(o.target)];
        if (o.sketchOf >= 0) o.sketchOf = index[size_t(o.sketchOf)];
    }
    plan.ops = std::move(ops);
    plan.after = std::move(after);
    plan.resume = std::move(resume);
    plan.baseOps = baseOps;
    if (plan.baseOps > 0) plan.core = plan.after[0];
}

}
