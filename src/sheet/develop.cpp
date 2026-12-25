// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "sheet/sheet.h"
#include "sheet/topo_internal.h"

#include "base_geom/geom2.h"
#include "kernel/algorithms.h"
#include "kernel/kernel_develop.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_tessellation.h"
#include "kernel/tessellation.h"

#include <Eigen/Dense>

#include <algorithm>
#include <functional>
#include <cmath>
#include <limits>

namespace construe::sheet {

namespace {

using detail::normalizeLoop;

struct EdgePoints {
    int edge = -1;
    std::vector<Point3> pts;
};

std::vector<Point3> joinPieces(std::vector<std::vector<Point3>> pieces) {
    pieces.erase(std::remove_if(pieces.begin(), pieces.end(), [](const auto& p) { return p.empty(); }), pieces.end());
    if (pieces.empty()) return {};
    std::vector<Point3> out = pieces.front();
    std::vector<bool> used(pieces.size(), false);
    used[0] = true;
    for (size_t round = 1; round < pieces.size(); ++round) {
        bool joined = false;
        for (size_t i = 0; i < pieces.size() && !joined; ++i) {
            if (used[i]) continue;
            const auto& p = pieces[i];
            auto near = [](const Point3& a, const Point3& b) { return (a - b).norm() <= SHEET_REC_TOL; };
            if (near(out.back(), p.front())) out.insert(out.end(), p.begin() + 1, p.end());
            else if (near(out.back(), p.back())) out.insert(out.end(), p.rbegin() + 1, p.rend());
            else if (near(out.front(), p.back())) out.insert(out.begin(), p.begin(), p.end() - 1);
            else if (near(out.front(), p.front())) out.insert(out.begin(), p.rbegin(), p.rend() - 1);
            else continue;
            used[i] = joined = true;
        }
        if (!joined) break;
    }
    for (size_t i = 0; i < pieces.size(); ++i)
        if (!used[i]) out.insert(out.end(), pieces[i].begin(), pieces[i].end());
    return out;
}

double wrapPi(double x) {
    while (x > PI) x -= 2 * PI;
    while (x <= -PI) x += 2 * PI;
    return x;
}

Seg edgeSeg(const std::vector<Point2>& p, const std::string& label) {
    Seg s;
    s.label = label;
    s.a = p.front(), s.b = p.back();
    bool straight = true;
    for (const auto& q : p)
        if (geom2::distToSegment(q, p.front(), p.back()) > SHEET_JOIN_TOL) straight = false;
    if (straight || p.size() < 3) return s;
    s.kind = Seg::Kind::Spline;
    s.curve = spline::interpolate(p);
    return s;
}

double lagrange(const double (&x)[4], const double (&y)[4], double at) {
    double r = 0;
    for (int i = 0; i < 4; ++i) {
        double l = 1;
        for (int j = 0; j < 4; ++j)
            if (j != i) l *= (at - x[j]) / (x[i] - x[j]);
        r += l * y[i];
    }
    return r;
}

void exactEdges(Region& region, const kernel::DevelopMap& map) {
    const bool cone = map.kind == kernel::DevelopMap::Kind::Cone;
    const Point2 A(0, cone ? -map.radius / std::sin(map.halfAngle) : 0);
    auto fix = [&](Seg& sg) {
        if (sg.kind != Seg::Kind::Spline) return;
        const spline::Flat f = spline::expand(sg.curve);
        constexpr int n = 16;
        std::vector<Point2> q;
        for (int i = 0; i <= n; ++i) q.push_back(spline::eval(f, f.a + (f.b - f.a) * i / n));
        const Point2 s = q.front(), e = q.back();
        const Vec2 d = e - s;
        bool line = d.norm() > SHEET_MIN_LENGTH;
        for (const auto& x : q) {
            const Vec2 v = x - s;
            if (line && std::abs(d.x() * v.y() - d.y() * v.x()) / d.norm() > SHEET_REC_TOL) line = false;
        }
        if (line) {
            const std::string lab = sg.label;
            const bool rev = sg.rev;
            sg = Seg{};
            sg.a = rev ? e : s, sg.b = rev ? s : e, sg.label = lab;
            return;
        }
        if (!cone) return;
        const double r = (s - A).norm();
        for (const auto& x : q)
            if (std::abs((x - A).norm() - r) > SHEET_REC_TOL) return;
        const Vec2 u = s - A, v = q[n / 2] - A;
        const bool ccw = u.x() * v.y() - u.y() * v.x() > 0;
        sg.kind = Seg::Kind::Arc, sg.c = A, sg.r = r, sg.curve = {};
        sg.a = ccw ? s : e, sg.b = ccw ? e : s;
        sg.rev = ccw ? sg.rev : !sg.rev;
    };
    for (auto& sg : region.outer) fix(sg);
    for (auto& h : region.holes)
        for (auto& sg : h) fix(sg);
}

}

Result<FaceDevelopment> developFace(const kernel::Kernel& k, const kernel::Shape& s, int face, double t, std::optional<double> seam,
                                    double span) {
    const double S = span > 0 ? span : 2 * PI;
    using MK = kernel::DevelopMap::Kind;
    auto dv = kernel::develop(k).faceDevelopability(s, face);
    if (!dv) return dv.error();
    auto fail = [&](const char* detail) { return Error("SHEET_DEVELOP_FACE").with("detail", std::string(detail)).with("face", double(face)); };
    kernel::DevelopMap m = dv->map;
    const Vec3 yRef = m.axis.cross(m.xRef);
    double sa = 1, ca = 0;
    if (m.kind == MK::Cylinder) {
        m.radius += t;
    } else if (m.kind == MK::Cone) {
        sa = std::sin(m.halfAngle), ca = std::cos(m.halfAngle);
        m.radius += t / ca;
    } else {
        m.origin += t * m.axis;
    }
    if (m.kind != MK::Plane && !(m.radius > 0)) return fail("radius");
    const Point3 apex = m.kind == MK::Cone ? Point3(m.origin - (m.radius / std::tan(m.halfAngle)) * m.axis) : m.origin;
    const double rho0 = m.kind == MK::Cone ? m.radius / sa : 0;
    auto angleOf = [&](const Point3& q) {
        const Vec3 d = q - m.origin;
        return std::atan2(d.dot(yRef), d.dot(m.xRef));
    };
    const kernel::CanonicalTopology topo = kernel::canonicalTopology(k, s);
    std::vector<EdgePoints> edges;
    for (size_t le = 0; le < topo.logicalEdges.size(); ++le) {
        const auto& L = topo.logicalEdges[le];
        if (L.faces.first != face && L.faces.second != face) continue;
        kernel::CurveSet q;
        q.edge = int(le);
        auto pts = kernel::geometry(k).curvePoints(s, q, SHEET_DEVELOP_DEFLECTION);
        if (!pts) return pts.error();
        EdgePoints e{int(le), joinPieces(std::move(*pts))};
        if (e.pts.size() >= 2) edges.push_back(std::move(e));
    }
    std::vector<bool> around(edges.size(), false);
    bool any = false;
    if (m.kind != MK::Plane)
        for (size_t i = 0; i < edges.size(); ++i) {
            double w = 0;
            for (size_t j = 1; j < edges[i].pts.size(); ++j) w += wrapPi(angleOf(edges[i].pts[j]) - angleOf(edges[i].pts[j - 1]));
            around[i] = std::abs(std::abs(w) - 2 * PI) <= 0.1;
            any = any || around[i];
        }
    double psiS = 0;
    if (seam) {
        psiS = *seam;
    } else if (m.kind != MK::Plane && !any) {
        std::vector<double> a;
        for (const auto& e : edges)
            for (const auto& q : e.pts) a.push_back(angleOf(q));
        std::sort(a.begin(), a.end());
        double gap = -1;
        for (size_t i = 0; i < a.size(); ++i) {
            const double next = i + 1 < a.size() ? a[i + 1] : a[0] + 2 * PI;
            if (next - a[i] > gap) gap = next - a[i], psiS = a[i] + gap / 2;
        }
    }
    auto rel = [&](const Point3& q) {
        double p = std::fmod(angleOf(q) - psiS, 2 * PI);
        if (p < 0) p += 2 * PI;
        return p;
    };
    auto value = [&](const Point3& q) {
        if (m.kind == MK::Cylinder) return (q - m.origin).dot(m.axis);
        const Vec3 d = q - apex;
        Vec3 radial = d - d.dot(m.axis) * m.axis;
        radial = radial.norm() > 0 ? Vec3(radial.normalized()) : m.xRef;
        const Point3 n = q + t * (ca * radial - sa * m.axis);
        return (n - apex).norm();
    };
    auto ab = [&](double psi, double v) {
        if (m.kind == MK::Cylinder) return Point2(m.radius * psi, v);
        const double phi = psi * sa;
        return Point2(v * std::sin(phi), v * std::cos(phi) - rho0);
    };
    auto planeAb = [&](const Point3& q) {
        const Vec3 d = q - m.origin;
        return Point2(d.dot(m.xRef), d.dot(yRef));
    };
    auto label = [](int le) { return "e" + std::to_string(le); };
    FaceDevelopment out;
    out.map = m;
    if (m.kind != MK::Plane) out.map.xRef = (std::cos(psiS) * m.xRef + std::sin(psiS) * yRef).normalized();
    struct Graph {
        std::vector<Point2> pts;
        double mean = 0;
        int edge = -1;
    };
    std::vector<Graph> graphs;
    for (size_t i = 0; i < edges.size(); ++i) {
        if (!around[i]) continue;
        std::vector<std::pair<double, double>> pv;
        for (const auto& q : edges[i].pts) pv.push_back({rel(q), value(q)});
        std::sort(pv.begin(), pv.end());
        std::vector<std::pair<double, double>> u;
        for (const auto& x : pv)
            if (x.first > 1e-12 && x.first < 2 * PI - 1e-12 && (u.empty() || x.first - u.back().first > 1e-12)) u.push_back(x);
        if (u.size() < 4) return fail("loops");
        const size_t n = u.size();
        const double xs[4] = {u[n - 2].first - 2 * PI, u[n - 1].first - 2 * PI, u[0].first, u[1].first};
        const double ys[4] = {u[n - 2].second, u[n - 1].second, u[0].second, u[1].second};
        const double v0 = lagrange(xs, ys, 0);
        Graph g;
        g.edge = edges[i].edge;
        std::vector<std::pair<double, double>> run = {{0, v0}};
        for (const auto& x : u) run.push_back(x);
        run.push_back({2 * PI, v0});
        for (const auto& x : u)
            if (x.first + 2 * PI < S + 2 * PI) run.push_back({x.first + 2 * PI, x.second});
        run.push_back({4 * PI, v0});
        g.pts.push_back(ab(0, v0));
        for (size_t j = 1; j < run.size(); ++j) {
            if (run[j].first < S - 1e-12) {
                g.pts.push_back(ab(run[j].first, run[j].second));
                continue;
            }
            const auto& p0 = run[j - 1];
            const double w = run[j].first > p0.first ? (S - p0.first) / (run[j].first - p0.first) : 0;
            g.pts.push_back(ab(S, p0.second + w * (run[j].second - p0.second)));
            break;
        }
        for (const auto& x : u) g.mean += x.second;
        g.mean /= double(n);
        graphs.push_back(std::move(g));
    }
    if (any && graphs.size() != 2) return fail("loops");
    std::vector<std::vector<Point2>> polys;
    std::vector<int> polyEdge;
    for (size_t i = 0; i < edges.size(); ++i) {
        if (around[i]) continue;
        std::vector<Point2> p;
        double prev = -1;
        int inside = 0, outside = 0;
        for (const auto& q : edges[i].pts) {
            if (m.kind == MK::Plane) {
                p.push_back(planeAb(q));
                continue;
            }
            const double r = rel(q);
            if (prev >= 0 && std::abs(r - prev) > PI) return fail("seam");
            prev = r;
            (r <= S + 1e-9 ? inside : outside)++;
            p.push_back(ab(r, value(q)));
        }
        if (any && S < 2 * PI && outside > 0) {
            if (inside > 0) return fail("seam");
            continue;
        }
        polys.push_back(std::move(p));
        polyEdge.push_back(edges[i].edge);
    }
    std::vector<Loop> loops;
    std::vector<bool> used(polys.size(), false);
    for (size_t i = 0; i < polys.size(); ++i) {
        if (used[i]) continue;
        used[i] = true;
        Loop l;
        if ((polys[i].front() - polys[i].back()).norm() <= SHEET_REC_TOL && polys[i].size() >= 7) {
            const auto& p = polys[i];
            const size_t n = p.size(), h1 = n / 3, h2 = 2 * n / 3;
            l.push_back(edgeSeg({p.begin(), p.begin() + long(h1) + 1}, label(polyEdge[i])));
            l.push_back(edgeSeg({p.begin() + long(h1), p.begin() + long(h2) + 1}, label(polyEdge[i])));
            std::vector<Point2> last(p.begin() + long(h2), p.end());
            last.back() = p.front();
            l.push_back(edgeSeg(last, label(polyEdge[i])));
            loops.push_back(std::move(l));
            continue;
        }
        l.push_back(edgeSeg(polys[i], label(polyEdge[i])));
        Point2 start = polys[i].front(), end = polys[i].back();
        bool grew = true;
        while ((end - start).norm() > SHEET_REC_TOL && grew) {
            grew = false;
            for (size_t j = 0; j < polys.size(); ++j) {
                if (used[j]) continue;
                std::vector<Point2> p = polys[j];
                if ((p.back() - end).norm() <= SHEET_REC_TOL) std::reverse(p.begin(), p.end());
                if ((p.front() - end).norm() > SHEET_REC_TOL) continue;
                p.front() = end;
                used[j] = true;
                l.push_back(edgeSeg(p, label(polyEdge[j])));
                end = p.back();
                grew = true;
                break;
            }
        }
        if ((end - start).norm() > SHEET_REC_TOL) return fail("loops");
        if (l.back().kind == Seg::Kind::Line) l.back().b = start;
        loops.push_back(std::move(l));
    }
    if (any) {
        const Graph& lo = graphs[0].mean <= graphs[1].mean ? graphs[0] : graphs[1];
        const Graph& hi = graphs[0].mean <= graphs[1].mean ? graphs[1] : graphs[0];
        Loop outer;
        outer.push_back(edgeSeg(lo.pts, label(lo.edge)));
        Seg s1;
        s1.a = lo.pts.back(), s1.b = hi.pts.back(), s1.label = "seam";
        outer.push_back(s1);
        std::vector<Point2> top(hi.pts.rbegin(), hi.pts.rend());
        outer.push_back(edgeSeg(top, label(hi.edge)));
        Seg s0;
        s0.a = hi.pts.front(), s0.b = lo.pts.front(), s0.label = "seam";
        outer.push_back(s0);
        normalizeLoop(outer);
        out.region.outer = std::move(outer);
        for (auto& l : loops) {
            normalizeLoop(l);
            out.region.holes.push_back(std::move(l));
        }
        exactEdges(out.region, out.map);
        return out;
    }
    if (loops.empty()) return fail("loops");
    size_t best = 0;
    for (size_t i = 1; i < loops.size(); ++i)
        if (std::abs(detail::signedArea(loops[i])) > std::abs(detail::signedArea(loops[best]))) best = i;
    for (size_t i = 0; i < loops.size(); ++i) {
        normalizeLoop(loops[i]);
        if (i == best) out.region.outer = std::move(loops[i]);
        else out.region.holes.push_back(std::move(loops[i]));
    }
    if (m.kind != MK::Plane) exactEdges(out.region, out.map);
    return out;
}

}

namespace construe::sheet {

namespace {

struct FreeSurface {
    const kernel::GeometryEvaluator& ev;
    double t;
    Point3 at(double u, double v) const {
        double prm[2] = {u, v};
        Point3 p;
        std::array<Vec3, 2> d1;
        std::array<Vec3, 3> d2;
        if (!ev.eval(prm, p, d1, d2)) return Point3(std::nan(""), 0, 0);
        if (t == 0) return p;
        Vec3 n = d1[0].cross(d1[1]);
        if (n.norm() <= 1e-12) {
            auto toward = [&](double x, int i) {
                const double mid = (ev.lo[i] + ev.hi[i]) / 2, step = 1e-6 * (ev.hi[i] - ev.lo[i]);
                return x < mid ? x + step : x > mid ? x - step : x;
            };
            double q[2] = {toward(u, 0), toward(v, 1)};
            Point3 pp;
            if (ev.eval(q, pp, d1, d2)) n = d1[0].cross(d1[1]);
        }
        if (n.norm() <= 1e-12) return p;
        return p + t * ev.orient * n.normalized();
    }
    Point3 at(int a, double x, double y) const { return a == 0 ? at(x, y) : at(y, x); }
};

struct Strip {
    std::vector<double> s, wl, wr;
    double deviation = 0, stretch = 0, area = 0;
    Region region;
};

double stripSag(const FreeSurface& f, int a, double a0, double a1, double b0, double b1, int M,
                double limit = std::numeric_limits<double>::infinity()) {
    const int K = SHEET_GORE_CROSS;
    double sag = 0;
    for (int j = 0; j <= M; ++j) {
        const double y = b0 + (b1 - b0) * j / M;
        const Point3 p = f.at(a, a0, y), q = f.at(a, a1, y);
        const Vec3 c = q - p;
        const double L = c.norm();
        for (int i = 1; i < K; ++i) {
            const Vec3 d = f.at(a, a0 + (a1 - a0) * i / K, y) - p;
            sag = std::max(sag, L > 1e-12 ? d.cross(c).norm() / L : d.norm());
            if (sag > limit) return sag;
        }
    }
    return sag;
}

double polyLength(const FreeSurface& f, int a, double x0, double x1, double y, int K) {
    double len = 0;
    Point3 prev = f.at(a, x0, y);
    for (int i = 1; i <= K; ++i) {
        const Point3 p = f.at(a, x0 + (x1 - x0) * i / K, y);
        len += (p - prev).norm();
        prev = p;
    }
    return len;
}

double alongLength(const FreeSurface& f, int a, double x, double y0, double y1) {
    double len = 0;
    Point3 prev = f.at(a, x, y0);
    for (int i = 1; i <= 8; ++i) {
        const Point3 p = f.at(a, x, y0 + (y1 - y0) * i / 8);
        len += (p - prev).norm();
        prev = p;
    }
    return len;
}

Strip makeStrip(const FreeSurface& f, int a, double a0, double a1, double b0, double b1, int M) {
    const int K = SHEET_GORE_CROSS;
    const double am = (a0 + a1) / 2;
    Strip st;
    const int MA = 4 * M;
    std::vector<double> sA(MA + 1, 0.0), wA(MA + 1, 0.0);
    for (int j = 0; j <= MA; ++j) {
        const double y = b0 + (b1 - b0) * j / MA;
        if (j > 0) sA[j] = sA[j - 1] + alongLength(f, a, am, b0 + (b1 - b0) * (j - 1) / MA, y);
        wA[j] = polyLength(f, a, am, a0, y, K / 2) + polyLength(f, a, am, a1, y, K / 2);
    }
    for (int j = 0; j < MA; ++j) st.area += (wA[j] + wA[j + 1]) / 2 * (sA[j + 1] - sA[j]);
    for (int j = 0; j <= M; ++j) {
        const double y = b0 + (b1 - b0) * j / M;
        st.s.push_back(sA[j * 4]);
        st.wl.push_back(polyLength(f, a, am, a0, y, K / 2));
        st.wr.push_back(polyLength(f, a, am, a1, y, K / 2));
    }
    for (int j = 0; j < M; ++j) {
        const double y0 = b0 + (b1 - b0) * j / M, y1 = b0 + (b1 - b0) * (j + 1) / M, ds = alongLength(f, a, am, y0, y1);
        const double real[2] = {alongLength(f, a, a0, y0, y1), alongLength(f, a, a1, y0, y1)};
        const double drawn[2] = {std::hypot(st.wl[j + 1] - st.wl[j], ds), std::hypot(st.wr[j + 1] - st.wr[j], ds)};
        for (int e = 0; e < 2; ++e)
            if (real[e] > SHEET_REC_TOL) st.stretch = std::max(st.stretch, std::abs(drawn[e] / real[e] - 1));
    }
    std::vector<Point2> left, right;
    for (int j = 0; j <= M; ++j) {
        right.push_back(Point2(st.wr[j], st.s[j]));
        left.push_back(Point2(-st.wl[j], st.s[j]));
    }
    std::reverse(left.begin(), left.end());
    auto edge = [](const std::vector<Point2>& p, const std::string& label) {
        Seg sg;
        sg.label = label;
        sg.a = p.front(), sg.b = p.back();
        sg.kind = Seg::Kind::Spline;
        sg.curve = spline::interpolate(p);
        return sg;
    };
    auto end = [](const Point2& p, const Point2& q, const std::string& label) {
        Seg sg;
        sg.label = label;
        sg.a = p, sg.b = q;
        return sg;
    };
    if ((right.front() - left.back()).norm() > SHEET_REC_TOL) st.region.outer.push_back(end(left.back(), right.front(), "s"));
    st.region.outer.push_back(edge(right, "r"));
    if ((right.back() - left.front()).norm() > SHEET_REC_TOL) st.region.outer.push_back(end(right.back(), left.front(), "e"));
    st.region.outer.push_back(edge(left, "l"));
    return st;
}

struct Split {
    int n = 0;
    double deviation = 0, stretch = 0;
    std::vector<Strip> strips;
};

Split splitBy(const FreeSurface& f, int a, double tol) {
    const int b = 1 - a, M = SHEET_GORE_SAMPLES;
    const double lo = f.ev.lo[a], hi = f.ev.hi[a], b0 = f.ev.lo[b], b1 = f.ev.hi[b];
    auto dev = [&](int n) {
        double d = 0;
        for (int i = 0; i < n && d <= tol; ++i)
            d = std::max(d, stripSag(f, a, lo + (hi - lo) * i / n, lo + (hi - lo) * (i + 1) / n, b0, b1, M, tol));
        return d;
    };
    Split sp;
    int bad = 0, good = 0;
    for (int n = 1; n <= SHEET_GORE_MAX; n *= 2) {
        if (dev(n) <= tol) {
            good = n;
            break;
        }
        bad = n;
    }
    if (good == 0 && bad < SHEET_GORE_MAX && dev(SHEET_GORE_MAX) <= tol) good = SHEET_GORE_MAX;
    if (good == 0) return sp;
    while (good - bad > 1) {
        const int mid = (good + bad) / 2;
        (dev(mid) <= tol ? good : bad) = mid;
    }
    sp.n = good;
    for (int i = 0; i < good; ++i) {
        Strip st = makeStrip(f, a, lo + (hi - lo) * i / good, lo + (hi - lo) * (i + 1) / good, b0, b1, M);
        st.deviation = stripSag(f, a, lo + (hi - lo) * i / good, lo + (hi - lo) * (i + 1) / good, b0, b1, M);
        sp.deviation = std::max(sp.deviation, st.deviation);
        sp.stretch = std::max(sp.stretch, st.stretch);
        sp.strips.push_back(std::move(st));
    }
    return sp;
}

Result<GoreDevelopment> freeGores(const kernel::Kernel& k, const kernel::Shape& s, int face, double t, double tol) {
    auto fail = [&](const char* detail) { return Error("SHEET_DEVELOP_FACE").with("detail", std::string(detail)).with("face", double(face)); };
    auto evr = kernel::geometry(k).faceEvaluator(s, face);
    if (!evr || !*evr) return fail("surface");
    const kernel::GeometryEvaluator& ev = **evr;
    if (ev.dim != 2 || !(ev.hi[0] > ev.lo[0]) || !(ev.hi[1] > ev.lo[1])) return fail("surface");
    static const double gx[16] = {-0.9894009349916499, -0.9445750230732326, -0.8656312023878318, -0.7554044083550030,
                                  -0.6178762444026438, -0.4580167776572274, -0.2816035507792589, -0.0950125098376374,
                                  0.0950125098376374,  0.2816035507792589,  0.4580167776572274,  0.6178762444026438,
                                  0.7554044083550030,  0.8656312023878318,  0.9445750230732326,  0.9894009349916499};
    static const double gw[16] = {0.0271524594117541, 0.0622535239386479, 0.0951585116824928, 0.1246289712555339,
                                  0.1495959888165767, 0.1691565193950025, 0.1826034150449236, 0.1894506104550685,
                                  0.1894506104550685, 0.1826034150449236, 0.1691565193950025, 0.1495959888165767,
                                  0.1246289712555339, 0.0951585116824928, 0.0622535239386479, 0.0271524594117541};
    const double du = (ev.hi[0] - ev.lo[0]) / 8, dv = (ev.hi[1] - ev.lo[1]) / 8;
    double boxArea = 0;
    for (int cu = 0; cu < 8; ++cu)
        for (int cv = 0; cv < 8; ++cv)
            for (int i = 0; i < 16; ++i)
                for (int j = 0; j < 16; ++j) {
                    double prm[2] = {ev.lo[0] + du * (cu + (gx[i] + 1) / 2), ev.lo[1] + dv * (cv + (gx[j] + 1) / 2)};
                    Point3 p;
                    std::array<Vec3, 2> d1;
                    std::array<Vec3, 3> d2;
                    if (!ev.eval(prm, p, d1, d2)) return fail("surface");
                    boxArea += d1[0].cross(d1[1]).norm() * gw[i] * gw[j] * du * dv / 4;
                }
    const double faceArea = kernel::measure(k).faceArea(s, face);
    if (!(faceArea > 0) || std::abs(boxArea - faceArea) > SHEET_GORE_TRIM * faceArea) return fail("trimmed");
    const FreeSurface f{ev, t};
    Split best;
    int bestA = -1;
    for (int a = 0; a < 2; ++a) {
        Split sp = splitBy(f, a, tol);
        if (sp.n == 0) continue;
        const bool better = bestA < 0 || sp.stretch < best.stretch - 1e-6 ||
                            (std::abs(sp.stretch - best.stretch) <= 1e-6 && sp.n < best.n);
        if (better) best = std::move(sp), bestA = a;
    }
    if (bestA < 0) return fail("tol");
    GoreDevelopment g;
    g.method = "isoparametric";
    g.split = bestA;
    g.count = best.n;
    g.deviation = best.deviation;
    g.stretch = best.stretch;
    for (auto& st : best.strips) {
        g.areas.push_back(st.area);
        g.gores.push_back(std::move(st.region));
    }
    g.gore = g.gores.front();
    g.area = g.areas.front();
    return g;
}

}

namespace {

double coverOf(std::vector<double> x, double& start) {
    std::sort(x.begin(), x.end());
    double gap = x.front() + 2 * PI - x.back();
    start = x.front();
    for (size_t i = 1; i < x.size(); ++i)
        if (x[i] - x[i - 1] > gap) gap = x[i] - x[i - 1], start = x[i];
    return gap <= SHEET_GORE_GAP ? 2 * PI : 2 * PI - gap;
}

bool meridianAngles(const kernel::Kernel& k, const kernel::Shape& s, int face, const Point3& C, const Vec3& a, double Rm,
                    bool sphere, std::vector<double>& psis, std::vector<double>& mus, Error& err, Vec3* xRefOut = nullptr) {
    auto mesh = kernel::tessellation(k).tessellate(s, kernel::TessParams(SHEET_GORE_CHORD, SHEET_GORE_ANGLE));
    if (!mesh) {
        err = mesh.error();
        return false;
    }
    std::vector<Point3> pts;
    for (const auto& fm : mesh->faces)
        if (fm.face == face)
            for (size_t i = 0; i + 2 < fm.positions.size(); i += 3) pts.push_back(Point3(fm.positions[i], fm.positions[i + 1], fm.positions[i + 2]));
    Vec3 xRef = Vec3::Zero();
    for (const auto& q : pts) {
        const Vec3 d = (q - C) - (q - C).dot(a) * a;
        if (d.norm() > SHEET_GORE_AXIS_TOL) {
            xRef = d.normalized();
            break;
        }
    }
    if (xRef.isZero()) return false;
    if (xRefOut) *xRefOut = xRef;
    const Vec3 yRef = a.cross(xRef);
    for (const auto& q : pts) {
        const Vec3 d = q - C;
        const double h = d.dot(a), rho = (d - h * a).norm();
        if (rho > SHEET_GORE_AXIS_TOL) psis.push_back(std::atan2(d.dot(yRef), d.dot(xRef)));
        mus.push_back(sphere ? std::atan2(h, rho) : std::atan2(h, rho - Rm));
    }
    return !psis.empty();
}

}

Result<GoreDevelopment> developGores(const kernel::Kernel& k, const kernel::Shape& s, int face, double t, double tol) {
    using SK = kernel::SurfaceInfo::Kind;
    auto fail = [&](const char* detail) { return Error("SHEET_DEVELOP_FACE").with("detail", std::string(detail)).with("face", double(face)); };
    const kernel::SurfaceInfo si = kernel::geometry(k).faceSurface(s, face);
    if (si.kind == SK::Plane || si.kind == SK::Cylinder || si.kind == SK::Cone) return fail("developable");
    if (si.kind != SK::Sphere && si.kind != SK::Torus) return freeGores(k, s, face, t, tol);
    const bool sphere = si.kind == SK::Sphere;
    const Point3 C = si.point;
    const Vec3 a = si.dir.normalized();
    const double Rm = sphere ? 0 : si.radius;
    const double rn = (sphere ? si.radius : si.minorRadius) + (si.convex ? t : -t);
    if (!(rn > 0)) return fail("radius");
    std::vector<double> psis, mus;
    Error merr("SHEET_DEVELOP_FACE");
    if (!meridianAngles(k, s, face, C, a, Rm, sphere, psis, mus, merr)) {
        if (merr.code != "SHEET_DEVELOP_FACE") return merr;
        return fail("surface");
    }
    auto cover = [](const std::vector<double>& x, double& start) { return coverOf(x, start); };
    double psi0 = 0, m0 = 0;
    const double dPsi = cover(psis, psi0);
    (void)psi0;
    double m1;
    if (sphere) {
        m0 = *std::min_element(mus.begin(), mus.end()), m1 = *std::max_element(mus.begin(), mus.end());
    } else {
        const double dm = cover(mus, m0);
        if (dm >= 2 * PI) return fail("closed");
        if (m0 > PI) m0 -= 2 * PI;
        m1 = m0 + dm;
    }
    if (!(dPsi > 0) || !(m1 > m0)) return fail("surface");
    const double s0 = rn * m0, s1 = rn * m1, L = s1 - s0;
    auto rhoAt = [&](double sv) { return sphere ? rn * std::cos(sv / rn) : Rm + rn * std::cos(sv / rn); };
    auto dRho = [&](double sv) { return -std::sin(sv / rn); };
    double rhoMax = 0;
    for (int i = 0; i <= 64; ++i) rhoMax = std::max(rhoMax, rhoAt(s0 + L * i / 64));
    if (s0 <= 0 && 0 <= s1) rhoMax = std::max(rhoMax, rhoAt(0));
    GoreDevelopment g;
    for (int n = 1; n <= SHEET_GORE_MAX && g.count == 0; ++n)
        if (rhoMax * (1 - std::cos(dPsi / (2 * n))) <= tol) g.count = n;
    if (g.count == 0) return fail("tol");
    const double share = dPsi / g.count;
    g.deviation = rhoMax * (1 - std::cos(share / 2));
    const int M = SHEET_GORE_SAMPLES;
    std::vector<Point2> left, right;
    for (int i = 0; i <= M; ++i) {
        const double sv = s0 + L * i / M, w = rhoAt(sv) * share;
        right.push_back(Point2(w / 2, sv - s0));
        left.push_back(Point2(-w / 2, sv - s0));
        g.stretch = std::max(g.stretch, std::sqrt(1 + std::pow(dRho(sv) * share / 2, 2)) - 1);
    }
    std::reverse(left.begin(), left.end());
    auto edge = [](const std::vector<Point2>& p, const std::string& label) {
        Seg sg;
        sg.label = label;
        sg.a = p.front(), sg.b = p.back();
        sg.kind = Seg::Kind::Spline;
        sg.curve = spline::interpolate(p);
        return sg;
    };
    auto end = [](const Point2& p, const Point2& q, const std::string& label) {
        Seg sg;
        sg.label = label;
        sg.a = p, sg.b = q;
        return sg;
    };
    if ((right.front() - left.back()).norm() > SHEET_REC_TOL) g.gore.outer.push_back(end(left.back(), right.front(), "s"));
    g.gore.outer.push_back(edge(right, "r"));
    if ((right.back() - left.front()).norm() > SHEET_REC_TOL) g.gore.outer.push_back(end(right.back(), left.front(), "e"));
    g.gore.outer.push_back(edge(left, "l"));
    const int n = 2000;
    double sum = 0;
    for (int i = 0; i <= n; ++i) sum += rhoAt(s0 + L * i / n) * (i == 0 || i == n ? 1 : i % 2 ? 4 : 2);
    g.area = share * sum * (L / n) / 3;
    g.gores.assign(g.count, g.gore);
    g.areas.assign(g.count, g.area);
    return g;
}

}

namespace construe::sheet {

Result<ElbowDevelopment> segmentedElbow(const kernel::Kernel& k, const kernel::Shape& s, int face, double t, int n, double tol,
                                        const PatternOptions& o) {
    using SK = kernel::SurfaceInfo::Kind;
    auto fail = [&](const char* detail) { return Error("SHEET_DEVELOP_FACE").with("detail", std::string(detail)).with("face", double(face)); };
    const kernel::SurfaceInfo si = kernel::geometry(k).faceSurface(s, face);
    if (si.kind != SK::Torus) return fail("surface");
    const double Rb = si.radius, rn = si.minorRadius + (si.convex ? t : -t);
    if (!(rn > 0)) return fail("radius");
    std::vector<double> psis, mus;
    Error merr("SHEET_DEVELOP_FACE");
    Vec3 xRef = Vec3::UnitX();
    const Vec3 ax = si.dir.normalized();
    if (!meridianAngles(k, s, face, si.point, ax, Rb, false, psis, mus, merr, &xRef)) {
        if (merr.code != "SHEET_DEVELOP_FACE") return merr;
        return fail("surface");
    }
    double start = 0;
    if (coverOf(mus, start) < 2 * PI) return fail("open");
    const double theta = coverOf(psis, start);
    if (theta >= 2 * PI) return fail("closed");
    auto deviation = [&](int m) { return (Rb + rn) * (1 / std::cos(theta / (m - 1) / 2) - 1); };
    if (n == 0) {
        for (int m = 2; m <= SHEET_GORE_MAX && n == 0; ++m)
            if (theta / (m - 1) < PI && deviation(m) <= tol) n = m;
        if (n == 0) return fail("tol");
    } else if (n < 2) {
        return fail("links");
    }
    const double phi = theta / (n - 1);
    if (!(phi < PI)) return fail("links");
    ElbowDevelopment e;
    e.links = n, e.pieces = 2 * n - 2, e.cutAngle = phi / 2, e.deviation = deviation(n), e.rb = Rb, e.rn = rn, e.theta = theta;
    const double W = 2 * PI * rn, tg = std::tan(phi / 2);
    const int M = SHEET_GORE_SAMPLES;
    const int parts = o.maxWidth > 0 ? std::max(1, int(std::ceil(W / o.maxWidth - 1e-12))) : 1;
    const double pw = W / parts;
    for (int i = 0; i < n; ++i) {
        const bool first = i == 0, last = i == n - 1;
        const double sigma = o.seamAngle + (o.alternate && i % 2 == 1 ? PI : 0);
        auto h = [&](double x) { return tg * (Rb - rn * std::cos(sigma + x / rn)); };
        auto H = [&](double x) { return tg * (Rb * x - rn * rn * std::sin(sigma + x / rn)); };
        const double aShift = first ? 0 : o.gap / 2, bShift = last ? 0 : o.overlap - o.gap / 2;
        auto ya = [&](double x) { return first ? 0.0 : -h(x) + aShift; };
        auto yb = [&](double x) { return last ? 0.0 : h(x) + bShift; };
        for (int p = 0; p < parts; ++p) {
            const double x0 = p * pw, x1 = x0 + pw + o.seam - o.gap;
            auto edge = [&](bool top) {
                std::vector<Point2> pts;
                for (int j = 0; j <= M; ++j) {
                    const double x = x0 + (x1 - x0) * j / M;
                    pts.push_back(Point2(x - x0, top ? yb(x) : ya(x)));
                }
                if (top) std::reverse(pts.begin(), pts.end());
                Seg sg;
                sg.label = top ? "b" : "a", sg.a = pts.front(), sg.b = pts.back();
                sg.kind = Seg::Kind::Spline, sg.curve = spline::interpolate(pts);
                if ((!top && first) || (top && last)) sg.kind = Seg::Kind::Line, sg.curve = {};
                return sg;
            };
            auto line = [](const Point2& a, const Point2& b) {
                Seg sg;
                sg.label = "seam", sg.a = a, sg.b = b;
                return sg;
            };
            Region r;
            const Seg bottom = edge(false), top = edge(true);
            r.outer.push_back(bottom);
            r.outer.push_back(line(bottom.b, top.a));
            r.outer.push_back(top);
            r.outer.push_back(line(top.b, bottom.a));
            e.patterns.push_back(std::move(r));
            {
                const double psiM = start + i * phi;
                const Vec3 yRef = ax.cross(xRef);
                const Vec3 u = std::cos(psiM) * xRef + std::sin(psiM) * yRef;
                kernel::DevelopMap lm;
                lm.kind = kernel::DevelopMap::Kind::Cylinder;
                lm.origin = si.point + Rb * u;
                lm.axis = ax.cross(u).normalized();
                const Vec3 inner = -u;
                const double turn = sigma + x0 / rn;
                lm.xRef = (std::cos(turn) * inner + std::sin(turn) * lm.axis.cross(inner)).normalized();
                lm.radius = rn;
                e.maps.push_back(lm);
            }
            const double hInt = H(x1) - H(x0);
            e.areas.push_back((first ? 0 : hInt) + (last ? 0 : hInt) + ((last ? 0 : bShift) - aShift) * (x1 - x0));
            e.patternLink.push_back(i);
            std::vector<PatternMark> mk;
            if (o.marks)
                for (int q = 0; q < 4; ++q) {
                    double x = rn * std::fmod(std::fmod(q * PI / 2 - sigma, 2 * PI) + 2 * PI, 2 * PI);
                    if (x > W - 1e-9) x = 0;
                    if (x < x0 - 1e-9 || x >= x0 + pw - 1e-9) continue;
                    if (!first) mk.push_back(PatternMark{Point2(x - x0, ya(x)), "a", q * 90});
                    if (!last) mk.push_back(PatternMark{Point2(x - x0, yb(x)), "b", q * 90});
                }
            e.marks.push_back(std::move(mk));
        }
    }
    return e;
}

}

namespace construe::sheet {

namespace {

double cross2d(const Point2& a, const Point2& b) { return a.x() * b.y() - a.y() * b.x(); }

struct Circle3 {
    Point3 c = Point3::Zero();
    Vec3 n = Vec3::UnitZ();
    double r = 0, err = HUGE_VAL;
};
Circle3 fitCircle(const std::vector<Point3>& pts) {
    Circle3 out;
    if (pts.size() < 6) return out;
    Point3 g = Point3::Zero();
    for (const auto& p : pts) g += p;
    g /= double(pts.size());
    Eigen::Matrix3d cov = Eigen::Matrix3d::Zero();
    for (const auto& p : pts) cov += (p - g) * (p - g).transpose();
    Eigen::SelfAdjointEigenSolver<Eigen::Matrix3d> es(cov);
    const Vec3 n = es.eigenvectors().col(0).normalized(), x = es.eigenvectors().col(2).normalized(), y = n.cross(x);
    Eigen::MatrixXd A(long(pts.size()), 3);
    Eigen::VectorXd b(long(pts.size()));
    for (size_t i = 0; i < pts.size(); ++i) {
        const double px = (pts[i] - g).dot(x), py = (pts[i] - g).dot(y);
        A(long(i), 0) = px, A(long(i), 1) = py, A(long(i), 2) = 1, b(long(i)) = -(px * px + py * py);
    }
    const Eigen::Vector3d s = A.colPivHouseholderQr().solve(b);
    const double cx = -s(0) / 2, cy = -s(1) / 2, r2 = cx * cx + cy * cy - s(2);
    if (!(r2 > 0)) return out;
    out.c = g + cx * x + cy * y, out.n = n, out.r = std::sqrt(r2), out.err = 0;
    for (const auto& p : pts) {
        const Vec3 d = p - out.c;
        const double h = d.dot(n);
        out.err = std::max(out.err, std::hypot(h, (d - h * n).norm() - out.r));
    }
    return out;
}

}

double ElbowSpine::radiusAt(double psi) const { return r0 + (r1 - r0) * psi / (theta > 0 ? theta : rb); }

Result<ElbowSpine> conicalElbowSpine(const kernel::Kernel& k, const kernel::Shape& s, int face) {
    auto fail = [&](const char* detail) { return Error("SHEET_DEVELOP_FACE").with("detail", std::string(detail)).with("face", double(face)); };
    const kernel::CanonicalTopology topo = kernel::canonicalTopology(k, s);
    std::vector<Circle3> ends;
    double scale = 0;
    for (size_t le = 0; le < topo.logicalEdges.size(); ++le) {
        const auto& L = topo.logicalEdges[le];
        if ((L.faces.first != face && L.faces.second != face) || L.faces.first == L.faces.second) continue;
        kernel::CurveSet q;
        q.edge = int(le);
        auto pts = kernel::geometry(k).curvePoints(s, q, SHEET_DEVELOP_DEFLECTION);
        if (!pts) return pts.error();
        const std::vector<Point3> p = joinPieces(std::move(*pts));
        if (p.size() < 6 || (p.front() - p.back()).norm() > SHEET_REC_TOL * 10) continue;
        const Circle3 c = fitCircle(p);
        if (c.r > 0) ends.push_back(c), scale = std::max(scale, c.r);
    }
    if (ends.size() != 2) return fail("surface");
    const double tolFit = std::max(SHEET_ELBOW_FIT_TOL, SHEET_ELBOW_FIT_REL * scale);
    for (const auto& c : ends)
        if (c.err > tolFit) return fail("surface");
    Vec3 a = ends[0].n.cross(ends[1].n);
    Point3 C;
    const Vec3 dc = ends[1].c - ends[0].c;
    if (a.norm() < 1e-6) {
        const Vec3 n0 = ends[0].n.normalized();
        if ((dc - dc.dot(n0) * n0).norm() <= tolFit) {
            if (!(dc.norm() > tolFit)) return fail("surface");
            ElbowSpine sp;
            sp.center = ends[0].c, sp.axis = dc.normalized(), sp.rb = dc.norm(), sp.theta = 0;
            sp.xRef = sp.axis.unitOrthogonal();
            sp.r0 = ends[0].r, sp.r1 = ends[1].r;
            auto mesh = kernel::tessellation(k).tessellate(s, kernel::TessParams(SHEET_GORE_CHORD, SHEET_GORE_ANGLE));
            if (!mesh) return mesh.error();
            for (const auto& fm : mesh->faces) {
                if (fm.face != face) continue;
                for (size_t i = 0; i + 2 < fm.positions.size(); i += 3) {
                    const Vec3 d = Point3(fm.positions[i], fm.positions[i + 1], fm.positions[i + 2]) - sp.center;
                    const double z = std::clamp(d.dot(sp.axis), 0.0, sp.rb);
                    if (std::abs((d - d.dot(sp.axis) * sp.axis).norm() - (sp.r0 + (sp.r1 - sp.r0) * z / sp.rb)) > tolFit) return fail("surface");
                }
            }
            return sp;
        }
        if (std::abs(dc.dot(n0)) > tolFit) return fail("surface");
        a = n0.cross(dc);
        C = ends[0].c + dc / 2;
    } else {
        a.normalize();
        const Vec3 d0 = a.cross(ends[0].n), d1 = a.cross(ends[1].n);
        Eigen::Matrix<double, 3, 2> M;
        M.col(0) = d0, M.col(1) = -d1;
        const Eigen::Vector2d st = M.colPivHouseholderQr().solve(dc);
        C = ends[0].c + st(0) * d0;
    }
    a.normalize();
    const double Rb0 = (ends[0].c - C).norm(), Rb1 = (ends[1].c - C).norm();
    if (std::abs((ends[1].c - ends[0].c).dot(a)) > tolFit || std::abs(Rb0 - Rb1) > tolFit || !(Rb0 > scale)) return fail("surface");
    ElbowSpine sp;
    sp.center = C, sp.axis = a, sp.rb = (Rb0 + Rb1) / 2;
    std::vector<double> psis, mus;
    Error merr("SHEET_DEVELOP_FACE");
    if (!meridianAngles(k, s, face, C, a, sp.rb, false, psis, mus, merr, &sp.xRef)) {
        if (merr.code != "SHEET_DEVELOP_FACE") return merr;
        return fail("surface");
    }
    double start = 0;
    if (coverOf(mus, start) < 2 * PI) return fail("open");
    sp.theta = coverOf(psis, sp.start);
    if (sp.theta >= 2 * PI) return fail("closed");
    const Vec3 yRef = a.cross(sp.xRef);
    auto psiOf = [&](const Point3& q) {
        const Vec3 d = q - C;
        double p = std::atan2(d.dot(yRef), d.dot(sp.xRef)) - sp.start;
        p = std::fmod(p, 2 * PI);
        return p < -1e-9 ? p + 2 * PI : p;
    };
    const bool firstAtStart = std::abs(psiOf(ends[0].c)) < std::abs(psiOf(ends[1].c));
    sp.r0 = firstAtStart ? ends[0].r : ends[1].r, sp.r1 = firstAtStart ? ends[1].r : ends[0].r;
    auto mesh = kernel::tessellation(k).tessellate(s, kernel::TessParams(SHEET_GORE_CHORD, SHEET_GORE_ANGLE));
    if (!mesh) return mesh.error();
    for (const auto& fm : mesh->faces) {
        if (fm.face != face) continue;
        for (size_t i = 0; i + 2 < fm.positions.size(); i += 3) {
            const Point3 q(fm.positions[i], fm.positions[i + 1], fm.positions[i + 2]);
            const double p = std::clamp(psiOf(q), 0.0, sp.theta);
            const Vec3 u = std::cos(sp.start + p) * sp.xRef + std::sin(sp.start + p) * yRef;
            if (std::abs((q - (C + sp.rb * u)).norm() - sp.radiusAt(p)) > tolFit) return fail("surface");
        }
    }
    return sp;
}

Result<ElbowDevelopment> conicalElbow(const kernel::Kernel& k, const kernel::Shape& s, int face, double t, int n, double tol,
                                      const PatternOptions& o) {
    auto fail = [&](const char* detail) { return Error("SHEET_DEVELOP_FACE").with("detail", std::string(detail)).with("face", double(face)); };
    auto spr = conicalElbowSpine(k, s, face);
    if (!spr) return spr.error();
    const ElbowSpine sp = *spr;
    const double Rb = sp.rb, theta = sp.theta, rMax = std::max(sp.r0, sp.r1) + t;
    if (!(std::min(sp.r0, sp.r1) + t > 0)) return fail("radius");
    const bool straight = theta == 0;
    auto deviation = [&](int m) { return (Rb + rMax) * (1 / std::cos(theta / (m - 1) / 2) - 1); };
    if (straight) {
        n = 1;
    } else if (n == 0) {
        for (int m = 2; m <= SHEET_GORE_MAX && n == 0; ++m)
            if (theta / (m - 1) < PI && deviation(m) <= tol) n = m;
        if (n == 0) return fail("tol");
    } else if (n < 2) {
        return fail("links");
    }
    const double phi = straight ? 0.0 : theta / (n - 1);
    if (!(phi < PI)) return fail("links");
    ElbowDevelopment e;
    e.links = n, e.pieces = straight ? 1 : 2 * n - 2, e.cutAngle = phi / 2, e.deviation = straight ? 0.0 : deviation(n), e.rb = Rb, e.theta = theta;
    e.rn = (sp.r0 + sp.r1) / 2 + t;
    const Vec3 a = sp.axis, yRef0 = a.cross(sp.xRef);
    auto uAt = [&](double psi) { return Vec3(std::cos(psi) * sp.xRef + std::sin(psi) * yRef0); };
    const double slope = straight ? (sp.r1 - sp.r0) / Rb : (sp.r1 - sp.r0) / theta * (phi / 2) / (Rb * std::tan(phi / 2));
    const bool cyl = std::abs(slope) < 1e-12;
    const double alpha = std::atan(std::abs(slope)), sa = std::sin(alpha), ca = std::cos(alpha);
    const int M = SHEET_GORE_SAMPLES * 4;
    for (int i = 0; i < n; ++i) {
        const bool first = i == 0, last = i == n - 1;
        const double psiM = sp.start + i * phi;
        const double psiLo = first ? sp.start : psiM - phi / 2, psiHi = last ? sp.start + theta : psiM + phi / 2;
        const Vec3 um = straight ? Vec3(-sp.xRef) : uAt(psiM), z = straight ? sp.axis : Vec3(a.cross(um).normalized());
        const Point3 T = straight ? Point3(sp.center + (Rb / 2) * z) : Point3(sp.center + Rb * um);
        const double rT = straight ? (sp.r0 + sp.r1) / 2 : sp.radiusAt(psiM - sp.start);
        const Vec3 planeLo = straight ? z : Vec3(a.cross(uAt(psiLo)).normalized()), planeHi = straight ? z : Vec3(a.cross(uAt(psiHi)).normalized());
        const Point3 pLo = sp.center, pHi = straight ? Point3(sp.center + Rb * z) : sp.center;
        kernel::DevelopMap lm;
        lm.origin = T;
        lm.axis = cyl ? z : (slope > 0 ? z : Vec3(-z));
        lm.radius = cyl ? rT + t : rT + t / ca;
        lm.kind = cyl ? kernel::DevelopMap::Kind::Cylinder : kernel::DevelopMap::Kind::Cone;
        lm.halfAngle = cyl ? 0 : alpha;
        const double sigma = o.seamAngle + (o.alternate && i % 2 == 1 ? PI : 0);
        const Vec3 inner = -um;
        const Vec3 x0Ref = (std::cos(sigma) * inner + std::sin(sigma) * z.cross(inner)).normalized();
        const double W = 2 * PI * (straight ? rMax : std::max(sp.radiusAt(psiLo - sp.start), sp.radiusAt(psiHi - sp.start)) + t);
        const int parts = o.maxWidth > 0 ? std::max(1, int(std::ceil(W / o.maxWidth - 1e-12))) : 1;
        for (int p = 0; p < parts; ++p) {
            const double turn0 = 2 * PI * p / parts, span = 2 * PI / parts;
            const Vec3 zx = z.cross(x0Ref);
            lm.xRef = (std::cos(turn0) * x0Ref + std::sin(turn0) * zx).normalized();
            const double sense = lm.axis.dot(z) > 0 ? 1 : -1;
            const Vec3 yR = lm.axis.cross(lm.xRef);
            auto at = [&](double w, const Vec3& m, double shift, double toward) {
                const Point3& pm = &m == &planeHi ? pHi : pLo;
                const double psiC = sense * w;
                const Vec3 dir = std::cos(psiC) * lm.xRef + std::sin(psiC) * yR;
                if (cyl) {
                    const Point3 P0 = lm.origin + lm.radius * dir;
                    const double b = -((P0 - pm).dot(m)) / lm.axis.dot(m);
                    return Point2(lm.radius * psiC, b + toward * shift);
                }
                const Point3 apex = lm.origin - (lm.radius / std::tan(alpha)) * lm.axis;
                const Vec3 g = sa * dir + ca * lm.axis;
                const double rho = -((apex - pm).dot(m)) / g.dot(m) + toward * shift, chi = psiC * sa, rho0 = lm.radius / sa;
                return Point2(rho * std::sin(chi), rho * std::cos(chi) - rho0);
            };
            const Vec2 apex2(0, cyl ? 0.0 : lm.radius / sa);
            auto toward = [&](double w) {
                const double ya = cyl ? at(w, planeLo, 0, 0).y() : (at(w, planeLo, 0, 0) + apex2).norm();
                const double yb = cyl ? at(w, planeHi, 0, 0).y() : (at(w, planeHi, 0, 0) + apex2).norm();
                return yb >= ya ? 1.0 : -1.0;
            };
            const double aShift = first ? 0 : o.gap / 2, bShift = last ? 0 : o.overlap - o.gap / 2;
            auto pa = [&](double w) { return at(w, planeLo, aShift, toward(w)); };
            auto pb = [&](double w) { return at(w, planeHi, bShift, toward(w)); };
            const double d = o.seam - o.gap;
            const Point2 seamEnd = at(span, planeLo, 0, 0), seamEnd2 = at(span, planeHi, 0, 0);
            const Vec2 sdir = (seamEnd2 - seamEnd).normalized();
            Vec2 snrm(sdir.y(), -sdir.x());
            if (snrm.dot(seamEnd - at(span / 2, planeLo, 0, 0)) < 0) snrm = -snrm;
            auto endOf = [&](const std::function<Point2(double)>& pt) {
                if (std::abs(d) < 1e-12) return span;
                auto f = [&](double w) { return (pt(w) - seamEnd).dot(snrm) - d; };
                double lo = span / 2, hi = 1.5 * span;
                for (int it = 0; it < 80; ++it) {
                    const double mid = (lo + hi) / 2;
                    (f(mid) < 0 ? lo : hi) = mid;
                }
                return (lo + hi) / 2;
            };
            const double wa = endOf(pa), wb = endOf(pb);
            auto samplesOf = [&](const std::function<Point2(double)>& pt, double w1) {
                std::vector<Point2> pts;
                for (int j = 0; j <= M; ++j) pts.push_back(pt(w1 * j / M));
                return pts;
            };
            const std::vector<Point2> A = samplesOf(pa, wa), B = samplesOf(pb, wb);
            auto spl = [&](std::vector<Point2> pts, const char* label) {
                Seg sg;
                sg.label = label, sg.a = pts.front(), sg.b = pts.back();
                if (straight && cyl) return sg;
                if (straight) {
                    const Point2 apex(0, -lm.radius / sa), mid = pts[pts.size() / 2];
                    sg.kind = Seg::Kind::Arc, sg.c = apex, sg.r = (pts.front() - apex).norm();
                    if (cross2d(Point2(mid - pts.front()), Point2(pts.back() - pts.front())) > 0) sg.a = pts.front(), sg.b = pts.back(), sg.rev = false;
                    else sg.a = pts.back(), sg.b = pts.front(), sg.rev = true;
                    return sg;
                }
                sg.kind = Seg::Kind::Spline, sg.curve = spline::interpolate(pts);
                return sg;
            };
            auto first0 = [](const Seg& sg) { return sg.rev ? sg.b : sg.a; };
            auto last0 = [](const Seg& sg) { return sg.rev ? sg.a : sg.b; };
            auto line = [](const Point2& x, const Point2& y) {
                Seg sg;
                sg.label = "seam", sg.a = x, sg.b = y;
                return sg;
            };
            std::vector<Point2> poly(A.begin(), A.end());
            poly.insert(poly.end(), B.rbegin(), B.rend());
            double area = 0;
            for (size_t j = 0; j < poly.size(); ++j) area += cross2d(poly[j], poly[(j + 1) % poly.size()]) / 2;
            Region r;
            if (area >= 0) {
                const Seg lo = spl(A, "a"), hi = spl(std::vector<Point2>(B.rbegin(), B.rend()), "b");
                r.outer = {lo, line(last0(lo), first0(hi)), hi, line(last0(hi), first0(lo))};
            } else {
                const Seg lo = spl(std::vector<Point2>(A.rbegin(), A.rend()), "a"), hi = spl(B, "b");
                r.outer = {hi, line(last0(hi), first0(lo)), lo, line(last0(lo), first0(hi))};
                area = -area;
            }
            e.patterns.push_back(std::move(r));
            e.maps.push_back(lm);
            e.areas.push_back(area);
            e.patternLink.push_back(i);
            std::vector<PatternMark> mk;
            if (o.marks)
                for (int q = 0; q < 4; ++q) {
                    const Vec3 dq = std::cos(q * PI / 2) * inner + std::sin(q * PI / 2) * z.cross(inner);
                    double w = std::atan2(dq.dot(zx), dq.dot(x0Ref)) - turn0;
                    w = std::fmod(std::fmod(w, 2 * PI) + 2 * PI, 2 * PI);
                    if (w > span - 1e-9) continue;
                    if (!first) mk.push_back(PatternMark{pa(w), "a", q * 90});
                    if (!last) mk.push_back(PatternMark{pb(w), "b", q * 90});
                }
            e.marks.push_back(std::move(mk));
        }
    }
    return e;
}

}
