// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "sheet/sheet.h"

#include "base_geom/constants.h"
#include "base_geom/spline.h"
#include "kernel/kernel_build.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_topology.h"

#include <algorithm>
#include <optional>
#include <cmath>

namespace construe::sheet {

namespace {

Result<Model> ruledModel(const LoftSection& a, const LoftSection& b, const Vec3& n, const Params& params) {
    const int N = SHEET_LOFT_RULINGS;
    Vec3 u = a.xRef - a.xRef.dot(n) * n;
    u = u.norm() > 0 ? Vec3(u.normalized()) : Vec3(n.unitOrthogonal());
    const Vec3 v = n.cross(u);
    const double tn = params.kFactor * params.thickness;
    std::vector<Point3> P, Q;
    Vec3 n0 = Vec3::Zero();
    for (int k = 0; k <= N; ++k) {
        const double t = 2 * PI * (k % N) / N;
        const Vec3 dir = std::cos(t) * u + std::sin(t) * v, tan = -std::sin(t) * u + std::cos(t) * v;
        const Point3 p = a.center + a.radius * dir, q = b.center + b.radius * dir;
        Vec3 nk = (a.radius * tan).cross(q - p);
        if (nk.norm() <= 0) return Error("SHEET_LOFT").with("detail", std::string("radius"));
        nk.normalize();
        if (nk.dot(dir) < 0) nk = -nk;
        if (k == 0) n0 = nk;
        P.push_back(p + tn * nk), Q.push_back(q + tn * nk);
    }
    auto place = [](const Point2& o1, double r1, const Point2& o2, double r2, const Point2& ref, const Point2& from) {
        const Vec2 d = o2 - o1;
        const double L = d.norm(), x = (r1 * r1 - r2 * r2 + L * L) / (2 * L), y = std::sqrt(std::max(0.0, r1 * r1 - x * x));
        const Vec2 e = d / L, f(-e.y(), e.x());
        const Point2 c1 = o1 + x * e + y * f, c2 = o1 + x * e - y * f;
        auto right = [&](const Point2& c) { const Vec2 s = ref - from, w = c - from; return s.x() * w.y() - s.y() * w.x() < 0; };
        return right(c1) ? c1 : c2;
    };
    std::vector<Point2> p2 = {Point2(0, 0)}, q2 = {Point2(0, (Q[0] - P[0]).norm())};
    for (int k = 0; k < N; ++k) {
        const Point2 pn = place(p2[size_t(k)], (P[size_t(k) + 1] - P[size_t(k)]).norm(), q2[size_t(k)], (P[size_t(k) + 1] - Q[size_t(k)]).norm(),
                                q2[size_t(k)], p2[size_t(k)]);
        const Point2 qn = place(q2[size_t(k)], (Q[size_t(k) + 1] - Q[size_t(k)]).norm(), pn, (Q[size_t(k) + 1] - P[size_t(k) + 1]).norm(),
                                q2[size_t(k)], pn);
        p2.push_back(pn), q2.push_back(qn);
    }
    auto spl = [](std::vector<Point2> pts, const char* label) {
        Seg s;
        s.kind = Seg::Kind::Spline, s.a = pts.front(), s.b = pts.back(), s.label = label, s.curve = spline::interpolate(pts);
        return s;
    };
    auto line = [](const Point2& x, const Point2& y) {
        Seg s;
        s.a = x, s.b = y, s.label = "seam";
        return s;
    };
    Region region;
    region.outer.push_back(spl(p2, "s0"));
    region.outer.push_back(line(p2.back(), q2.back()));
    region.outer.push_back(spl(std::vector<Point2>(q2.rbegin(), q2.rend()), "s1"));
    region.outer.push_back(line(q2.front(), p2.front()));
    Model m;
    m.params = params;
    const Point3 o = a.center + a.radius * u;
    const Vec3 y = (Q[0] - P[0]).normalized(), z = n0, x = y.cross(z).normalized();
    Transform3 F = Transform3::Identity();
    F.linear().col(0) = x, F.linear().col(1) = y, F.linear().col(2) = x.cross(y).normalized();
    F.translation() = o;
    m.root = F;
    const Transform3 inv = F.inverse();
    Piece pc;
    pc.kind = Piece::Kind::Ruled;
    pc.parent = -1;
    pc.region = region;
    pc.faceA = "a", pc.faceB = "b";
    pc.ruled.ca = inv * a.center, pc.ruled.cb = inv * b.center;
    pc.ruled.normal = (inv.linear() * n).normalized(), pc.ruled.xRef = (inv.linear() * u).normalized();
    pc.ruled.ra = a.radius, pc.ruled.rb = b.radius;
    m.pieces.push_back(std::move(pc));
    return m;
}

struct Edge2 {
    bool arc = false, cw = false;
    Point2 a = Point2::Zero(), b = Point2::Zero(), c = Point2::Zero();
    double r = 0, t0 = 0, span = 0;
};
struct Section2 {
    Point3 origin = Point3::Zero();
    std::vector<Edge2> edges;
    bool open = false;
};

double wrap2pi(double t) {
    t = std::fmod(t, 2 * PI);
    return t < 0 ? t + 2 * PI : t;
}
double angDiff(double a, double b) {
    double d = std::fmod(a - b, 2 * PI);
    if (d > PI) d -= 2 * PI;
    if (d <= -PI) d += 2 * PI;
    return d;
}

double cross2(const Vec2& a, const Vec2& b) { return a.x() * b.y() - a.y() * b.x(); }

double tangentAt(const Edge2& e, double s) {
    if (!e.arc) return std::atan2((e.b - e.a).y(), (e.b - e.a).x());
    const double phi = e.t0 + (e.cw ? -1 : 1) * e.span * s;
    return phi + (e.cw ? -PI / 2 : PI / 2);
}
Point2 pointAt(const Edge2& e, double s) {
    if (!e.arc) return e.a + s * (e.b - e.a);
    const double phi = e.t0 + (e.cw ? -1 : 1) * e.span * s;
    return e.c + e.r * Vec2(std::cos(phi), std::sin(phi));
}
void reverseEdge(Edge2& e) {
    if (e.arc) e.t0 = wrap2pi(e.t0 + (e.cw ? -1 : 1) * e.span), e.cw = !e.cw;
    std::swap(e.a, e.b);
}

Section2 section2(const LoftSection& s, const Vec3& u, const Vec3& v, const Vec3& n) {
    Section2 out;
    out.origin = s.center;
    auto to2 = [&](const Point3& X) { const Vec3 d = X - s.center; return Point2(d.dot(u), d.dot(v)); };
    const bool flip = s.normal.dot(n) < 0;
    if (s.edges.empty()) {
        Edge2 e;
        e.arc = true, e.c = Point2::Zero(), e.r = s.radius;
        const Vec3 x = s.xRef - s.xRef.dot(n) * n;
        double t0 = std::atan2(x.dot(v), x.dot(u));
        e.span = std::min(s.angle, 2 * PI);
        if (flip) t0 -= e.span;
        e.t0 = wrap2pi(t0);
        e.a = pointAt(e, 0), e.b = pointAt(e, 1);
        out.open = s.angle < 2 * PI - SHEET_ANGLE_TOL;
        out.edges.push_back(e);
        return out;
    }
    out.open = s.open;
    for (const auto& le : s.edges) {
        Edge2 e;
        e.a = to2(le.a), e.b = to2(le.b);
        if (le.arc) {
            e.arc = true, e.c = to2(le.c), e.r = (e.a - e.c).norm(), e.cw = le.ccw == flip;
            const double ta = std::atan2((e.a - e.c).y(), (e.a - e.c).x()), tb = std::atan2((e.b - e.c).y(), (e.b - e.c).x());
            double sp = e.cw ? ta - tb : tb - ta;
            if (sp <= 1e-12) sp += 2 * PI;
            e.span = sp, e.t0 = wrap2pi(ta);
        }
        out.edges.push_back(e);
    }
    if (!out.open) {
        double area = 0;
        for (const auto& e : out.edges) {
            area += cross2(e.a, e.b) / 2;
            if (e.arc) area += (e.cw ? -1 : 1) * e.r * e.r * (e.span - std::sin(e.span)) / 2;
        }
        if (area < 0) {
            std::reverse(out.edges.begin(), out.edges.end());
            for (auto& e : out.edges) reverseEdge(e);
        }
    }
    return out;
}

bool convex(const Section2& s) {
    double turn = 0;
    for (size_t i = 0; i < s.edges.size(); ++i) {
        const auto& e = s.edges[i];
        if (e.arc) {
            if (e.cw) return false;
            turn += e.span;
        }
        const double ang = angDiff(tangentAt(s.edges[(i + 1) % s.edges.size()], 0), tangentAt(e, 1));
        if (ang < -SHEET_ANGLE_TOL) return false;
        turn += ang;
    }
    return std::abs(turn - 2 * PI) <= 1e-6;
}

Point2 support(const Section2& s, double th, int* line = nullptr) {
    const Vec2 w(std::cos(th), std::sin(th));
    Point2 best = s.edges.front().a;
    double bd = -HUGE_VAL;
    auto take = [&](const Point2& q) {
        if (const double d = q.dot(w); d > bd) bd = d, best = q;
    };
    if (line) *line = -1;
    for (size_t i = 0; i < s.edges.size(); ++i) {
        const auto& e = s.edges[i];
        take(e.a), take(e.b);
        if (e.arc && wrap2pi(th - e.t0) <= e.span) take(e.c + e.r * w);
        if (!e.arc && line) {
            const Vec2 d = e.b - e.a;
            if (d.norm() > 0 && std::abs(wrap2pi(std::atan2(-d.x(), d.y()) - th + 1e-9) - 1e-9) < 1e-9) *line = int(i);
        }
    }
    return best;
}

std::vector<double> lineNormals(const Section2& s) {
    std::vector<double> t;
    for (const auto& e : s.edges)
        if (!e.arc && (e.b - e.a).norm() > 0) t.push_back(wrap2pi(std::atan2(-(e.b - e.a).x(), (e.b - e.a).y())));
    return t;
}

struct Rul {
    Point2 p, q;
    double th;
    bool lineA, lineB;
    double th2 = NAN;
};

std::vector<Rul> segmentRulings(const Section2& a, const Section2& b) {
    const size_t n = a.edges.size();
    if (b.edges.size() != n) return {};
    auto matches = [&](const std::vector<Edge2>& eb) {
        for (size_t i = 0; i < n; ++i) {
            const auto &x = a.edges[i], &y = eb[i];
            if (x.arc != y.arc) return false;
            if (std::abs(angDiff(tangentAt(x, 0), tangentAt(y, 0))) > SHEET_ANGLE_TOL) return false;
            if (x.arc && (x.cw != y.cw || std::abs(x.span - y.span) > SHEET_ANGLE_TOL)) return false;
            if (i + 1 < n || !a.open) {
                const auto &x2 = a.edges[(i + 1) % n], &y2 = eb[(i + 1) % n];
                const double ta = angDiff(tangentAt(x2, 0), tangentAt(x, 1)), tb = angDiff(tangentAt(y2, 0), tangentAt(y, 1));
                if (std::abs(ta - tb) > SHEET_ANGLE_TOL) return false;
            }
        }
        return true;
    };
    std::vector<Edge2> eb;
    bool found = false;
    if (a.open) {
        eb = b.edges;
        found = matches(eb);
        if (!found) {
            std::reverse(eb.begin(), eb.end());
            for (auto& e : eb) reverseEdge(e);
            found = matches(eb);
        }
    } else {
        for (size_t k = 0; k < n && !found; ++k) {
            eb.assign(b.edges.begin() + long(k), b.edges.end());
            eb.insert(eb.end(), b.edges.begin(), b.edges.begin() + long(k));
            found = matches(eb);
        }
    }
    if (!found) return {};
    auto turnAfter = [&](size_t i) { return angDiff(tangentAt(a.edges[(i + 1) % n], 0), tangentAt(a.edges[i], 1)); };
    std::vector<Edge2> ea = a.edges;
    if (!a.open) {
        size_t k = 0;
        while (k < n && turnAfter((k + n - 1) % n) < -SHEET_ANGLE_TOL) ++k;
        std::rotate(ea.begin(), ea.begin() + long(k % n), ea.end());
        std::rotate(eb.begin(), eb.begin() + long(k % n), eb.end());
    }
    const int N = SHEET_LOFT_RULINGS;
    std::vector<Rul> L;
    auto push = [&](const Point2& p, const Point2& q, double tau, bool line) { L.push_back({p, q, tau - PI / 2, line, line}); };
    bool skipStart = false;
    for (size_t i = 0; i < n; ++i) {
        const auto &x = ea[i], &y = eb[i];
        if (!x.arc) {
            if (!skipStart) push(x.a, y.a, tangentAt(x, 0), false);
            push(x.b, y.b, tangentAt(x, 1), true);
        } else {
            const int m = std::max(2, int(std::ceil(N * x.span / (2 * PI))));
            for (int k = skipStart ? 1 : 0; k <= m; ++k)
                push(pointAt(x, double(k) / m), pointAt(y, double(k) / m), tangentAt(x, double(k) / m), false);
        }
        skipStart = false;
        if (i + 1 < n || !a.open) {
            const double t1 = tangentAt(x, 1), t2 = tangentAt(ea[(i + 1) % n], 0), turn = angDiff(t2, t1);
            if (turn < -SHEET_ANGLE_TOL) {
                L.back().th2 = t2 - PI / 2;
                skipStart = true;
            } else {
                const int m = int(std::ceil(N * turn / (2 * PI)));
                for (int k = 1; k < m; ++k) push(x.b, y.b, t1 + turn * k / m, false);
            }
        }
    }
    return L;
}

std::vector<Rul> lengthRulings(const Section2& a, const Section2& b) {
    const int N = SHEET_LOFT_RULINGS;
    struct At {
        double s;
        size_t e;
        double t;
    };
    auto lengthOf = [](const Edge2& e) { return e.arc ? e.r * e.span : (e.b - e.a).norm(); };
    auto marks = [&](const std::vector<Edge2>& es) {
        double L = 0;
        for (const auto& e : es) L += lengthOf(e);
        std::vector<double> out;
        double acc = 0;
        for (const auto& e : es) {
            const int m = e.arc ? std::max(2, int(std::ceil(N * e.span / (2 * PI)))) : std::max(1, int(std::ceil(N * lengthOf(e) / L)));
            for (int k = 0; k < m; ++k) out.push_back((acc + lengthOf(e) * k / m) / L);
            acc += lengthOf(e);
        }
        out.push_back(1);
        return std::make_pair(out, L);
    };
    auto at = [&](const std::vector<Edge2>& es, double L, double s) {
        double acc = 0;
        for (size_t i = 0; i < es.size(); ++i) {
            const double l = lengthOf(es[i]);
            if (s * L <= acc + l + 1e-12 || i + 1 == es.size()) return At{s, i, l > 0 ? std::clamp((s * L - acc) / l, 0.0, 1.0) : 0.0};
            acc += l;
        }
        return At{s, es.size() - 1, 1.0};
    };
    auto build = [&](const std::vector<Edge2>& eb) {
        const auto [ma, La] = marks(a.edges);
        const auto [mb, Lb] = marks(eb);
        std::vector<double> ss(ma);
        ss.insert(ss.end(), mb.begin(), mb.end());
        std::sort(ss.begin(), ss.end());
        ss.erase(std::unique(ss.begin(), ss.end(), [](double x, double y) { return y - x < 1e-9; }), ss.end());
        std::vector<Rul> L;
        std::optional<At> pa, pb;
        for (double s : ss) {
            const At xa = at(a.edges, La, s), xb = at(eb, Lb, s);
            const Edge2 &ea = a.edges[xa.e], &e2 = eb[xb.e];
            double tau = tangentAt(ea, xa.t);
            if ((xa.t >= 1 - 1e-12 && (xa.e + 1 < a.edges.size() || !a.open)) || (xa.t <= 1e-12 && (xa.e > 0 || !a.open))) {
                const size_t i0 = xa.t >= 1 - 1e-12 ? xa.e : (xa.e + a.edges.size() - 1) % a.edges.size();
                const size_t i1 = (i0 + 1) % a.edges.size();
                const double t0 = tangentAt(a.edges[i0], 1), t1 = tangentAt(a.edges[i1], 0);
                tau = t0 + angDiff(t1, t0) / 2;
            }
            const bool lineA = pa && !ea.arc && pa->e == xa.e, lineB = pb && !e2.arc && pb->e == xb.e;
            L.push_back({pointAt(ea, xa.t), pointAt(e2, xb.t), tau - PI / 2, lineA, lineB});
            pa = xa, pb = xb;
        }
        return L;
    };
    if (a.open) return build(b.edges);
    std::vector<Rul> best;
    double bestSum = HUGE_VAL;
    for (size_t k = 0; k < b.edges.size(); ++k) {
        std::vector<Edge2> eb(b.edges.begin() + long(k), b.edges.end());
        eb.insert(eb.end(), b.edges.begin(), b.edges.begin() + long(k));
        auto L = build(eb);
        double sum = 0;
        for (const auto& r : L) sum += (r.q - r.p).norm();
        if (sum < bestSum - 1e-9) bestSum = sum, best = std::move(L);
    }
    return best;
}

Result<Model> transitionModel(const LoftSection& a, const LoftSection& b, const Vec3& n, const Params& params) {
    auto fail = [](const char* d) { return Error("SHEET_LOFT").with("detail", std::string(d)); };
    Vec3 u = a.xRef - a.xRef.dot(n) * n;
    u = u.norm() > 0 ? Vec3(u.normalized()) : Vec3(n.unitOrthogonal());
    const Vec3 v = n.cross(u);
    const Section2 A = section2(a, u, v, n), B = section2(b, u, v, n);
    const Section2* sa = &A;
    const Section2* sb = &B;
    if (sa->open != sb->open) return fail("arcs");
    std::vector<Rul> L = segmentRulings(A, B);
    if (L.empty() && sa->open && sa->edges.size() == 1 && sb->edges.size() == 1) return fail("arcs");
    const bool byLength = L.empty() && (sa->open || !convex(A) || !convex(B));
    if (byLength) L = lengthRulings(A, B);
    if (L.empty()) {
        const int N = SHEET_LOFT_RULINGS;
        std::vector<double> ths;
        for (int k = 0; k < N; ++k) ths.push_back(2 * PI * k / N);
        for (const auto* s : {sa, sb})
            for (double t : lineNormals(*s)) ths.push_back(t);
        std::sort(ths.begin(), ths.end());
        ths.erase(std::unique(ths.begin(), ths.end(), [](double x, double y) { return y - x < 1e-7; }), ths.end());
        for (double th : ths) {
            int la = -1, lb = -1;
            const Point2 pa = support(*sa, th, &la), pb = support(*sb, th, &lb);
            const Point2 a0 = la >= 0 ? sa->edges[size_t(la)].a : pa, a1 = la >= 0 ? sa->edges[size_t(la)].b : pa;
            const Point2 b0 = lb >= 0 ? sb->edges[size_t(lb)].a : pb, b1 = lb >= 0 ? sb->edges[size_t(lb)].b : pb;
            L.push_back({a0, b0, th, false, false});
            if (la >= 0 || lb >= 0) L.push_back({a1, b1, th, la >= 0, lb >= 0});
        }
    }
    auto same = [](const Rul& x, const Rul& y) {
        return (x.p - y.p).norm() <= 1e-9 && (x.q - y.q).norm() <= 1e-9 && std::abs(angDiff(x.th, y.th)) <= 1e-9;
    };
    std::vector<Rul> R;
    for (const auto& r : L)
        if (R.empty() || !same(r, R.back())) R.push_back(r);
        else R.back().lineA |= r.lineA, R.back().lineB |= r.lineB;
    if (!sa->open && R.size() > 1 && same(R.back(), R.front())) R.pop_back();
    if (!sa->open) R.push_back(R.front()), R.back().lineA = R.back().lineB = false;
    const size_t M = R.size();
    const double tn = params.kFactor * params.thickness;
    auto w3 = [&](const Section2& s, const Point2& x) { return Point3(s.origin + x.x() * u + x.y() * v); };
    std::vector<Point3> PA, PB, P, Q;
    std::vector<Vec3> NK;
    for (const auto& r : R) {
        const Point3 p = w3(*sa, r.p), q = w3(*sb, r.q);
        const Vec3 tan = -std::sin(r.th) * u + std::cos(r.th) * v, out = std::cos(r.th) * u + std::sin(r.th) * v;
        Vec3 nk = tan.cross(q - p);
        if (nk.norm() <= 1e-12) return fail("radius");
        nk.normalize();
        if (nk.dot(out) < 0) nk = -nk;
        if (!std::isnan(r.th2)) {
            const Vec3 tan2 = -std::sin(r.th2) * u + std::cos(r.th2) * v, out2 = std::cos(r.th2) * u + std::sin(r.th2) * v;
            Vec3 n2 = tan2.cross(q - p).normalized();
            if (n2.dot(out2) < 0) n2 = -n2;
            nk = (nk + n2) / (1 + nk.dot(n2));
        }
        PA.push_back(p), PB.push_back(q), NK.push_back(nk);
    }
    if (byLength) {
        std::vector<Vec3> nk2 = NK;
        auto quad = [&](size_t k) { return Vec3((PB[k + 1] - PA[k]).cross(PB[k] - PA[k + 1])); };
        for (size_t k = 0; k < M; ++k) {
            Vec3 s = Vec3::Zero();
            if (k > 0) s += quad(k - 1).normalized();
            if (k + 1 < M) s += quad(k).normalized();
            if (!sa->open && (k == 0 || k + 1 == M) && M > 2) s += quad(k == 0 ? M - 2 : 0).normalized();
            if (s.norm() <= 1e-12) continue;
            s.normalize();
            nk2[k] = s.dot(NK[k]) < 0 ? Vec3(-s) : s;
        }
        NK = nk2;
    }
    for (size_t k = 0; k < M; ++k) P.push_back(PA[k] + tn * NK[k]), Q.push_back(PB[k] + tn * NK[k]);
    auto place = [](const Point2& o1, double r1, const Point2& o2, double r2, const Point2& ref, const Point2& from) {
        const Vec2 d = o2 - o1;
        const double Ld = d.norm(), x = (r1 * r1 - r2 * r2 + Ld * Ld) / (2 * Ld), y = std::sqrt(std::max(0.0, r1 * r1 - x * x));
        const Vec2 e = d / Ld, f(-e.y(), e.x());
        const Point2 c1 = o1 + x * e + y * f, c2 = o1 + x * e - y * f;
        auto right = [&](const Point2& c) { const Vec2 s = ref - from, w = c - from; return cross2(s, w) < 0; };
        return right(c1) ? c1 : c2;
    };
    std::vector<Point2> p2 = {Point2(0, 0)}, q2 = {Point2(0, (Q[0] - P[0]).norm())};
    for (size_t k = 0; k + 1 < M; ++k) {
        const Point2 pn = place(p2[k], (P[k + 1] - P[k]).norm(), q2[k], (P[k + 1] - Q[k]).norm(), q2[k], p2[k]);
        const Point2 qn = place(q2[k], (Q[k + 1] - Q[k]).norm(), pn, (Q[k + 1] - P[k + 1]).norm(), q2[k], pn);
        p2.push_back(pn), q2.push_back(qn);
    }
    auto edgeSegs = [&](const std::vector<Point2>& pts, const std::vector<bool>& isLine, const char* label) {
        std::vector<Seg> out;
        std::vector<Point2> run = {pts.front()};
        auto flush = [&]() {
            if (run.size() >= 3) {
                Seg s;
                s.kind = Seg::Kind::Spline, s.a = run.front(), s.b = run.back(), s.label = label, s.curve = spline::interpolate(run);
                out.push_back(s);
            } else if (run.size() == 2) {
                Seg s;
                s.a = run.front(), s.b = run.back(), s.label = label;
                out.push_back(s);
            }
        };
        for (size_t k = 1; k < pts.size(); ++k) {
            if ((pts[k] - run.back()).norm() <= 1e-9) continue;
            if (isLine[k]) {
                flush();
                run = {run.back(), pts[k]};
                flush();
                run = {pts[k]};
            } else {
                run.push_back(pts[k]);
            }
        }
        flush();
        return out;
    };
    std::vector<bool> lineA, lineB;
    for (const auto& r : R) lineA.push_back(r.lineA), lineB.push_back(r.lineB);
    Region region;
    for (auto& s : edgeSegs(p2, lineA, "s0")) region.outer.push_back(s);
    auto line = [](const Point2& x, const Point2& y, const char* label) {
        Seg s;
        s.a = x, s.b = y, s.label = label;
        return s;
    };
    region.outer.push_back(line(p2.back(), q2.back(), sa->open ? "e1" : "seam"));
    std::vector<Point2> qr(q2.rbegin(), q2.rend());
    std::vector<bool> lbr(M, false);
    for (size_t k = 1; k < M; ++k) lbr[k] = lineB[M - k];
    for (auto& s : edgeSegs(qr, lbr, "s1")) {
        region.outer.push_back(s);
    }
    region.outer.push_back(line(q2.front(), p2.front(), sa->open ? "e0" : "seam"));
    for (auto& sg : region.outer)
        if (sg.kind == Seg::Kind::Line && (sg.b - sg.a).norm() <= 1e-9) return fail("radius");
    Model m;
    m.params = params;
    const Vec3 y = (Q[0] - P[0]).normalized(), z = NK[0].normalized(), x = y.cross(z).normalized();
    Transform3 F = Transform3::Identity();
    F.linear().col(0) = x, F.linear().col(1) = y, F.linear().col(2) = x.cross(y).normalized();
    F.translation() = PA[0];
    m.root = F;
    const Transform3 inv = F.inverse();
    Piece pc;
    pc.kind = Piece::Kind::Ruled;
    pc.parent = -1;
    pc.region = region;
    pc.faceA = "a", pc.faceB = "b";
    pc.ruled.ca = inv * sa->origin, pc.ruled.cb = inv * sb->origin;
    pc.ruled.normal = (inv.linear() * n).normalized(), pc.ruled.xRef = (inv.linear() * u).normalized();
    for (size_t k = 0; k < M; ++k) {
        pc.ruled.pa.push_back(inv * PA[k]), pc.ruled.pb.push_back(inv * PB[k]), pc.ruled.nk.push_back(inv.linear() * NK[k]);
    }
    pc.ruled.open = sa->open;
    m.pieces.push_back(std::move(pc));
    return m;
}

}

Result<Model> loftModel(const kernel::Kernel& k, const LoftSection& a0, const LoftSection& b0, const Params& params) {
    auto fail = [](const char* detail) { return Error("SHEET_LOFT").with("detail", std::string(detail)); };
    const bool swap = b0.radius < a0.radius;
    const LoftSection& a = swap ? b0 : a0;
    const LoftSection& b = swap ? a0 : b0;
    const Vec3 n = a.normal.normalized();
    if (std::abs(std::abs(n.dot(b.normal.normalized())) - 1) > SHEET_PARALLEL_TOL) return fail("parallel");
    const Vec3 d = b.center - a.center;
    const double h = d.dot(n);
    if (std::abs(h) < SHEET_MIN_LENGTH) return fail("height");
    if (!a0.edges.empty() || !b0.edges.empty()) return transitionModel(a0, b0, a0.normal.normalized(), params);
    if (!(a.radius > SHEET_MIN_LENGTH) || !(b.radius > SHEET_MIN_LENGTH)) return fail("radius");
    const bool fullA = a.angle >= TWO_PI - SHEET_ANGLE_TOL, fullB = b.angle >= TWO_PI - SHEET_ANGLE_TOL;
    if (fullA != fullB) return fail("arcs");
    if ((d - h * n).norm() > SHEET_REC_TOL) {
        if (!fullA) return transitionModel(a0, b0, a0.normal.normalized(), params);
        return ruledModel(a0, b0, a0.normal.normalized(), params);
    }
    Vec3 u = a.xRef - a.xRef.dot(n) * n;
    if (!fullA) {
        Vec3 ub = b.xRef - b.xRef.dot(n) * n;
        double angB = b.angle;
        if (b.normal.dot(n) < 0) {
            const double c = std::cos(b.angle), s = std::sin(b.angle);
            ub = c * ub - s * n.cross(ub);
        }
        if (std::abs(a.angle - angB) > SHEET_ANGLE_TOL || (u.normalized() - ub.normalized()).norm() > 1e-6) return fail("arcs");
    }
    u = u.norm() > 0 ? Vec3(u.normalized()) : Vec3(n.unitOrthogonal());
    const Vec3 ax = h > 0 ? n : Vec3(-n);
    if (h < 0 && !fullA) u = std::cos(a.angle) * u + std::sin(a.angle) * n.cross(u);
    const Point3 A = a.center, B = a.center + std::abs(h) * ax;
    kernel::Profile prof;
    prof.plane.origin = A, prof.plane.x = u, prof.plane.y = ax, prof.plane.normal = u.cross(ax);
    const Point3 P[4] = {A, A + a.radius * u, B + b.radius * u, B};
    for (int i = 0; i < 4; ++i) {
        kernel::Segment3 s;
        s.id = "l" + std::to_string(i);
        s.p1 = P[i], s.p2 = P[(i + 1) % 4];
        prof.outer.segments.push_back(s);
    }
    kernel::Axis axis{A, ax};
    kernel::RevolveExtent ext;
    if (!fullA) ext.kind = kernel::RevolveExtent::Kind::Angle, ext.value = a.angle;
    auto rv = kernel::build(k).revolve(prof, axis, ext);
    if (!rv) return rv.error();
    const kernel::Shape& S = rv->shape;
    int face = -1;
    const int faces = kernel::topology(k).counts(S).faces;
    for (int f = 0; f < faces && face < 0; ++f) {
        const auto si = kernel::geometry(k).faceSurface(S, f);
        if (si.kind == kernel::SurfaceInfo::Kind::Cylinder || si.kind == kernel::SurfaceInfo::Kind::Cone) face = f;
    }
    if (face < 0) return fail("radius");
    auto fd = developFace(k, S, face, params.kFactor * params.thickness);
    if (!fd) return fd.error();
    return developedModel(fd->map, fd->region, params);
}

}
