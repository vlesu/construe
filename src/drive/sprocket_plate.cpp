// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drive/sprocket.h"

#include "base_geom/constants.h"

#include <algorithm>
#include <cmath>
#include <optional>

namespace construe::drive {

namespace {

double cross(const Vec2& a, const Vec2& b) { return a.x() * b.y() - a.y() * b.x(); }
double deg(double d) { return d * PI / 180; }

Seg line(const Point2& a, const Point2& b) {
    Seg s;
    s.kind = Seg::Kind::Line;
    s.a = a, s.b = b;
    return s;
}

Seg arc(const Point2& c, double r, const Point2& a, const Point2& b) {
    Seg s;
    s.kind = Seg::Kind::Arc;
    s.center = c, s.radius = r, s.a = a, s.b = b;
    s.ccw = cross(a - c, b - c) > 0;
    return s;
}

std::vector<Point2> lineCircle(const Point2& q, const Vec2& d, double R) {
    const double b = q.dot(d), c = q.squaredNorm() - R * R, disc = b * b - c;
    if (disc < 0) return {};
    const double s = std::sqrt(disc);
    return {q + (-b - s) * d, q + (-b + s) * d};
}

std::vector<Point2> circles(const Point2& c1, double r1, const Point2& c2, double r2) {
    const Vec2 d = c2 - c1;
    const double L = d.norm();
    if (L < 1e-12 || L > r1 + r2 || L < std::abs(r1 - r2)) return {};
    const double a = (r1 * r1 - r2 * r2 + L * L) / (2 * L), h2 = r1 * r1 - a * a;
    const Point2 m = c1 + a / L * d;
    const Vec2 n(-d.y() / L, d.x() / L);
    const double h = std::sqrt(std::max(0.0, h2));
    return {m + h * n, m - h * n};
}

struct Half {
    std::vector<Seg> segs;
    Point2 root = Point2::Zero(), top = Point2::Zero();
    bool pointed = false;
};

Point2 mirror(const Point2& p) { return Point2(-p.x(), p.y()); }

Seg mirrored(const Seg& s) {
    Seg m = s;
    m.a = mirror(s.b), m.b = mirror(s.a), m.center = mirror(s.center);
    return m;
}

std::optional<Point2> lineTop(const Point2& q, const Vec2& d, double Re, double half, bool& pointed) {
    const auto on = lineCircle(q, d, Re);
    if (on.size() == 2 && std::atan2(on[1].x(), on[1].y()) <= half) {
        pointed = false;
        return on[1];
    }
    const Vec2 ax(std::sin(half), std::cos(half));
    const double den = cross(d, ax);
    if (std::abs(den) < 1e-15) return std::nullopt;
    const double s = -cross(Vec2(q.x(), q.y()), ax) / den;
    const Point2 p = q + s * d;
    pointed = true;
    return p;
}

Loop assemble(const Half& h, int n, double Re, double Ri, double phase) {
    auto world = [](const Point2& p, double th) {
        const Vec2 a(std::cos(th), std::sin(th)), b(-std::sin(th), std::cos(th));
        return Point2(p.y() * a + p.x() * b);
    };
    auto worldSeg = [&](const Seg& s, double th) {
        Seg w = s;
        w.a = world(s.a, th), w.b = world(s.b, th), w.center = world(s.center, th);
        if (s.kind == Seg::Kind::Arc) w = arc(w.center, w.radius, w.a, w.b);
        return w;
    };
    Loop out;
    for (int k = 0; k < n; ++k) {
        const double th = phase + 2 * PI * k / n;
        for (auto it = h.segs.rbegin(); it != h.segs.rend(); ++it) out.push_back(worldSeg(mirrored(*it), th));
        const Point2 r0 = world(mirror(h.root), th), r1 = world(h.root, th);
        if ((r0 - r1).norm() > 1e-12) out.push_back(arc(Point2::Zero(), Ri, r0, r1));
        for (const Seg& s : h.segs) out.push_back(worldSeg(s, th));
        const Point2 a = world(h.top, th), b = world(mirror(h.top), phase + 2 * PI * (k + 1) / n);
        if (!h.pointed && (a - b).norm() > 1e-12) out.push_back(arc(Point2::Zero(), Re, a, b));
    }
    return out;
}

Error teethError(int z) { return Error("DRIVE_TEETH").with("actual", double(z)); }
Error chainError(const char* n, double v) { return Error("DRIVE_CHAIN").with("name", std::string(n)).with("actual", v); }

double toothedFillet(double t) {
    static const double rows[][2] = {{12.7, 1.5}, {15.875, 2.0}, {19.05, 2.0}, {25.4, 2.5}, {31.75, 3.5}};
    for (const auto& r : rows)
        if (std::abs(t - r[0]) < 1e-6) return r[1];
    return 0.11 * t;
}

}

Result<ToothedSprocketGeometry> toothedSprocketGeometry(const ToothedChain& c, int z) {
    if (!(c.t > 0)) return chainError("t", c.t);
    if (!(c.u > 0) || 2 * c.u >= c.t) return chainError("u", c.u);
    if (!(c.h1 > 0)) return chainError("h1", c.h1);
    if (!(c.b > 0)) return chainError("b", c.b);
    if (!(c.s > 0)) return chainError("s", c.s);
    if (c.type != 1 && c.type != 2) return chainError("type", c.type);
    ToothedSprocketGeometry g;
    g.z = z;
    g.zTheory = c.type == 1 ? z : 2 * z;
    const int lo = c.type == 1 ? DRIVE_TOOTHED_MIN_TEETH : 22;
    if (g.zTheory < lo || g.zTheory > DRIVE_TOOTHED_MAX_TEETH) return teethError(z);
    const double s = PI / g.zTheory;
    g.K = c.type == 1 ? 1.0 : g.zTheory <= 40 ? 0.99 : 0.995;
    g.dd = g.K * c.t / std::sin(s);
    g.De = g.K * c.t / std::tan(s);
    g.e = 0.1 * c.t;
    g.h2 = c.h1 + g.e;
    g.Di = g.dd - 2 * g.h2 / std::cos(s);
    g.phi = 2 * s;
    g.beta = c.type == 1 ? deg(30) - g.phi / 2 : deg(30);
    g.gamma = deg(30) - g.phi;
    g.b3 = c.type == 1 ? c.b + 2 * c.s : 2.55 * c.s;
    g.b4 = c.type == 1 ? g.b3 : c.b + 1.58 * c.s;
    g.s1 = c.type == 1 ? 2 * c.s : 0;
    g.h3 = 0.75 * c.t;
    g.r1 = toothedFillet(c.t);
    g.y = c.u * std::sin(g.gamma) + 0.1 * c.t * std::cos(g.gamma);
    g.ty = c.t - 2 * (c.u * std::cos(g.gamma) - 0.1 * c.t * std::sin(g.gamma));
    g.T = c.t + (2 * c.u - g.h2) / 0.866;
    g.C = c.t / (2 * std::tan(deg(30))) + c.u / std::sin(deg(30));
    return g;
}

Result<Loop> toothedSprocketOutline(const ToothedChain& c, int z, double phase) {
    auto g = toothedSprocketGeometry(c, z);
    if (!g) return g.error();
    const double Rd = g->dd / 2, Re = g->De / 2, Ri = g->Di / 2, rf = g->r1, half = PI / z;
    const Point2 P = c.type == 1 ? Point2(0, Rd) : Point2(Rd * std::sin(g->phi / 2), Rd * std::cos(g->phi / 2));
    const Vec2 d(std::sin(g->beta), std::cos(g->beta)), nIn(-std::cos(g->beta), std::sin(g->beta));
    const Point2 q = P - c.u * nIn;
    const auto cs = lineCircle(q + rf * nIn, d, Ri + rf);
    if (cs.size() != 2) return teethError(z);
    const Point2 C = cs[1];
    const Point2 t1 = C - rf * nIn, t2 = C * (Ri / C.norm());
    if (t2.x() < 0) return teethError(z);
    Half h;
    h.root = t2;
    bool pointed = false;
    const auto top = lineTop(t1, d, Re, half, pointed);
    if (!top || (*top - t1).dot(d) <= 0) return teethError(z);
    h.top = *top, h.pointed = pointed;
    h.segs = {arc(C, rf, t2, t1), line(t1, *top)};
    return assemble(h, z, Re, Ri, phase);
}

Result<PlateSprocketGeometry> plateSprocketGeometry(const PlateChain& c, int z, double e, bool doublePitch) {
    if (!(c.t > 0)) return chainError("t", c.t);
    if (!(c.d > 0) || c.d >= c.t) return chainError("d", c.d);
    const int least = c.use == PlateChainUse::Drive ? 9 : c.use == PlateChainUse::Traction ? 6 : 5;
    if (z < least || z > DRIVE_PLATE_MAX_TEETH) return teethError(z);
    PlateSprocketGeometry g;
    g.z = z;
    g.lambda = c.t / c.d;
    if (doublePitch && g.lambda < 3.5) return Error("DRIVE_LAMBDA").with("actual", g.lambda);
    g.type = doublePitch ? 3 : g.lambda <= 2.2 ? 1 : 2;
    g.valleys = doublePitch ? 2 * z : z;
    const double s = PI / z;
    g.e = e < 0 ? 0.01 * c.t : e;
    if (g.e > 0.05 * c.t + 1e-12) return chainError("e", g.e);
    g.dd = c.t / std::sin(s);
    g.Kz = 1 / std::tan(s);
    const bool drive = c.use == PlateChainUse::Drive;
    if (drive)
        g.K = 0.7;
    else if (z <= 10)
        g.K = 0.56;
    else if (z <= 25)
        g.K = c.d <= 80 ? 0.46 : 0.35;
    else
        g.K = c.d <= 80 ? 0.65 : 0.50;
    g.De = c.t * (g.K + g.Kz - 0.31 / g.lambda);
    g.Di = drive ? g.dd - (c.d + 0.175 * std::sqrt(g.dd)) : g.dd - c.d;
    g.r = drive ? 0.5 * (c.d - 0.05 * c.t) : 0.5 * c.d;
    g.beta = deg(z <= 8 ? 86 : z <= 11 ? 68 : z <= 15 ? 60 : z <= 22 ? 52 : z <= 45 ? 48 : 42);
    g.gamma = g.beta / 2 - s;
    g.r1 = (c.t - 0.5 * c.d - 0.5 * g.e) * std::cos(g.gamma);
    g.hr = g.r1 * std::sin(g.gamma);
    g.Lx = z % 2 ? g.dd * std::cos(PI / 2 / z + std::asin(g.e / g.dd)) - 2 * g.r : g.Di;
    g.bf = c.b3 > 0 ? 0.9 * c.b3 - 1 : 0;
    g.b = 0.75 * g.bf;
    g.Dc = c.h > 0 && c.b3 > 0 ? c.t * g.Kz - 1.3 * c.h : 0;
    return g;
}

Result<Loop> plateSprocketOutline(const PlateChain& c, int z, double e, bool doublePitch, double phase) {
    auto g = plateSprocketGeometry(c, z, e, doublePitch);
    if (!g) return g.error();
    const double Re = g->De / 2, Ri = g->Di / 2, r = g->r, half = PI / g->valleys, b2 = g->beta / 2;
    const double rho = Ri + r;
    const Point2 Cp(g->e / 2, std::sqrt(std::max(0.0, rho * rho - g->e * g->e / 4)));
    const Point2 root = Cp * (Ri / rho);
    const Vec2 d(std::sin(b2), std::cos(b2)), nIn(-std::cos(b2), std::sin(b2));
    const Point2 T = Cp - r * nIn;
    Half h;
    h.root = root;
    h.segs.push_back(arc(Cp, r, root, T));
    bool pointed = false;
    if (g->type == 1) {
        const Point2 H = T + g->hr * d;
        h.segs.push_back(line(T, H));
        const Point2 Ch = H - g->r1 * nIn;
        Point2 top = Point2::Zero();
        bool found = false;
        for (const Point2& p : circles(Ch, g->r1, Point2::Zero(), Re)) {
            if ((p - H).dot(d) <= 0 || std::atan2(p.x(), p.y()) > half) continue;
            if (!found || (p - H).norm() < (top - H).norm()) top = p, found = true;
        }
        if (!found) {
            const Vec2 ax(std::sin(half), std::cos(half));
            const Vec2 n(ax.y(), -ax.x());
            const double dist = n.dot(Ch);
            if (std::abs(dist) > g->r1) return teethError(z);
            const Point2 foot = Ch - dist * n;
            const double along = std::sqrt(g->r1 * g->r1 - dist * dist);
            top = foot + along * ax;
            if ((top - H).dot(d) <= 0) top = foot - along * ax;
            pointed = true;
        }
        h.segs.push_back(arc(Ch, g->r1, H, top));
        h.top = top;
    } else {
        const auto top = lineTop(T, d, Re, half, pointed);
        if (!top || (*top - T).dot(d) <= 0) return teethError(z);
        h.segs.push_back(line(T, *top));
        h.top = *top;
    }
    h.pointed = pointed;
    return assemble(h, g->valleys, Re, Ri, phase);
}

}
