// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drive/curve.h"
#include "drive/sprocket.h"

#include "base_geom/constants.h"

#include <algorithm>
#include <cmath>

namespace construe::drive {

namespace {

double cross(const Vec2& a, const Vec2& b) { return a.x() * b.y() - a.y() * b.x(); }
double round2(double x) { return std::round(x * 100) / 100; }
double round1(double x) { return std::round(x * 10) / 10; }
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

Seg reversed(Seg s) {
    std::swap(s.a, s.b);
    s.ccw = !s.ccw;
    return s;
}

double heightFactor(double lambda) {
    if (lambda <= 1.5) return 0.480;
    if (lambda <= 1.6) return 0.532;
    if (lambda <= 1.7) return 0.555;
    if (lambda <= 1.8) return 0.575;
    return 0.565;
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

struct Exact {
    double R = 0, De = 0, r = 0, r1 = 0, r2 = 0, alpha = 0, beta = 0, phi = 0, FG = 0, e = 0;
};

Exact exactOf(const Chain& c, int z, SprocketProfile profile) {
    Exact x;
    const double D = c.d, s = PI / z;
    x.R = c.t / std::sin(s) / 2;
    x.De = round1(c.t * (heightFactor(c.t / D) + 1 / std::tan(s)));
    x.r = 0.5025 * D + 0.05;
    x.r1 = 0.8 * D + x.r;
    x.alpha = deg(55 - 60.0 / z);
    x.beta = deg(18 - 56.0 / z);
    x.phi = deg(17 - 64.0 / z);
    x.r2 = D * (1.24 * std::cos(x.phi) + 0.8 * std::cos(x.beta) - 1.3025) - 0.05;
    x.FG = D * (1.24 * std::sin(x.phi) - 0.8 * std::sin(x.beta));
    x.e = profile == SprocketProfile::Shifted ? 0.03 * c.t : 0;
    return x;
}

Status check(const Chain& c, int z) {
    auto bad = [](const char* n, double v) { return Error("DRIVE_CHAIN").with("name", std::string(n)).with("actual", v); };
    if (!(c.t > 0)) return bad("t", c.t);
    if (!(c.d > 0) || c.d >= c.t) return bad("d", c.d);
    if (!(c.b3 > 0)) return bad("b3", c.b3);
    if (c.rows < 1) return bad("rows", c.rows);
    const double lambda = c.t / c.d;
    if (lambda < DRIVE_LAMBDA_MIN || lambda > DRIVE_LAMBDA_MAX) return Error("DRIVE_LAMBDA").with("actual", lambda);
    if (z < DRIVE_SPROCKET_MIN_TEETH || z > DRIVE_SPROCKET_MAX_TEETH) return Error("DRIVE_TEETH").with("actual", double(z));
    return okStatus();
}

std::vector<Seg> gapLocal(const Exact& x) {
    const Point2 S(0, -x.R);
    auto half = [&](double sx) {
        std::vector<Seg> h;
        const Point2 O(sx * x.e / 2, 0);
        auto P = [&](const Point2& c, double rad, double th) { return Point2(c.x() + sx * rad * std::sin(th), c.y() - rad * std::cos(th)); };
        const Point2 B = P(O, x.r, 0), C = P(O, x.r, x.alpha);
        const double k = x.r1 - x.r;
        const Point2 O1(O.x() - sx * k * std::sin(x.alpha), O.y() + k * std::cos(x.alpha));
        const double th = x.alpha + x.beta;
        const Point2 F = P(O1, x.r1, th);
        const Point2 G(F.x() + sx * x.FG * std::cos(th), F.y() + x.FG * std::sin(th));
        const Point2 O2 = P(G, x.r2, th);
        h.push_back(arc(O, x.r, B, C));
        h.push_back(arc(O1, x.r1, C, F));
        h.push_back(line(F, G));
        auto hits = circles(O2, x.r2, S, x.De / 2);
        Point2 T = G;
        if (!hits.empty()) T = (hits[0] - G).norm() < (hits[1] - G).norm() ? hits[0] : hits[1];
        h.push_back(arc(O2, x.r2, G, T));
        return h;
    };
    auto right = half(1), left = half(-1);
    std::vector<Seg> out;
    for (auto it = left.rbegin(); it != left.rend(); ++it) out.push_back(reversed(*it));
    if (x.e > 0) {
        out.push_back(line(left.front().a, right.front().a));
        out.insert(out.end(), right.begin(), right.end());
    } else {
        out.back().b = right.front().b;
        out.insert(out.end(), right.begin() + 1, right.end());
    }
    return out;
}

Point2 toWorld(const Point2& p, double gamma, double R) {
    const Vec2 X(std::sin(gamma), -std::cos(gamma)), Y(std::cos(gamma), std::sin(gamma));
    return Point2::Zero() + p.x() * X + (p.y() + R) * Y;
}

Seg segToWorld(Seg s, double gamma, double R) {
    s.a = toWorld(s.a, gamma, R), s.b = toWorld(s.b, gamma, R);
    if (s.kind == Seg::Kind::Arc) s.center = toWorld(s.center, gamma, R);
    return s;
}

}

double segLength(const Seg& s) { return s.kind == Seg::Kind::Line ? (s.b - s.a).norm() : s.radius * arcSweep(s); }

double arcSweep(const Seg& s) {
    const Vec2 u = s.a - s.center, v = s.b - s.center;
    double a = std::atan2(cross(u, v), u.dot(v));
    if (!s.ccw) a = -a;
    if (a < 0) a += 2 * PI;
    if (a == 0 && (s.a - s.b).norm() < 1e-15) a = 2 * PI;
    return a;
}

Point2 segPoint(const Seg& s, double u) {
    if (s.kind == Seg::Kind::Line) return s.a + u * (s.b - s.a);
    const Vec2 v = s.a - s.center;
    const double a0 = std::atan2(v.y(), v.x()), a = a0 + (s.ccw ? 1 : -1) * u * arcSweep(s);
    return s.center + s.radius * Vec2(std::cos(a), std::sin(a));
}

double loopArea(const Loop& l) {
    double A = 0;
    for (const Seg& s : l) {
        A += cross(s.a, s.b) / 2;
        if (s.kind == Seg::Kind::Arc) {
            const double th = arcSweep(s), seg = s.radius * s.radius * (th - std::sin(th)) / 2;
            A += s.ccw ? seg : -seg;
        }
    }
    return A;
}

bool loopClosed(const Loop& l, double tol) {
    for (size_t i = 0; i < l.size(); ++i)
        if ((l[i].b - l[(i + 1) % l.size()].a).norm() > tol) return false;
    return !l.empty();
}

Result<SprocketGeometry> sprocketGeometry(const Chain& c, int z, SprocketProfile profile) {
    if (auto s = check(c, z); !s) return s.error();
    const Exact x = exactOf(c, z, profile);
    SprocketGeometry g;
    g.z = z;
    g.lambda = c.t / c.d;
    g.K = heightFactor(g.lambda);
    g.dd = round2(2 * x.R);
    g.De = round1(x.De);
    g.Di = round2(2 * x.R - 2 * x.r);
    g.r = round2(x.r), g.r1 = round2(x.r1), g.r2 = round2(x.r2), g.FG = round2(x.FG), g.e = round2(x.e);
    g.alpha = x.alpha, g.beta = x.beta, g.phi = x.phi;
    const double half = (profile == SprocketProfile::Shifted ? 95.0 : 90.0) / z;
    g.Lx = z % 2 == 0 ? g.Di : round2(2 * x.R * std::cos(deg(half)) - 2 * x.r);
    const double b3 = c.b3;
    g.b = round1(c.rows == 1 ? 0.93 * b3 - 0.15 : c.rows <= 3 ? 0.90 * b3 - 0.15 : 0.86 * b3 - 0.30);
    g.B = round1((c.rows - 1) * c.A + g.b);
    g.r3 = round1(1.7 * c.d);
    g.h3 = round1(0.8 * c.d);
    g.r4 = c.t <= 35 ? 1.6 : 2.5;
    g.Dc = c.h > 0 ? std::round(c.t / std::tan(PI / z) - 1.3 * c.h) : 0;
    return g;
}

Result<Loop> sprocketOutline(const Chain& c, int z, SprocketProfile profile, double phase) {
    if (auto s = check(c, z); !s) return s.error();
    const Exact x = exactOf(c, z, profile);
    const auto gap = gapLocal(x);
    Loop cw;
    for (int k = 0; k < z; ++k) {
        const double gamma = phase - 2 * PI * k / z;
        for (const Seg& s : gap) cw.push_back(segToWorld(s, gamma, x.R));
        const double gn = phase - 2 * PI * (k + 1) / z;
        const Point2 a = cw.back().b, b = segToWorld(gap.front(), gn, x.R).a;
        if ((a - b).norm() > 1e-12) cw.push_back(arc(Point2::Zero(), x.De / 2, a, b));
    }
    Loop out;
    for (auto it = cw.rbegin(); it != cw.rend(); ++it) out.push_back(reversed(*it));
    return out;
}

}
