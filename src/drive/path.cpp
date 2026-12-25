// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drive/path.h"

#include "base_geom/constants.h"

#include <algorithm>
#include <cmath>
#include <optional>

namespace construe::drive {

namespace {

double cross(const Vec2& a, const Vec2& b) { return a.x() * b.y() - a.y() * b.x(); }
Vec2 left(const Vec2& d) { return Vec2(-d.y(), d.x()); }
double signedR(const Wheel& w) { return w.side == Side::Outer ? w.r : -w.r; }

bool tangent(const Wheel& a, const Wheel& b, Point2& pa, Point2& pb) {
    const Vec2 D = b.c - a.c;
    const double L = D.norm(), delta = signedR(b) - signedR(a);
    if (L < 1e-12 || std::abs(delta) >= L) return false;
    const Vec2 u = D / L, v = left(u);
    const double s = -delta / L, c = std::sqrt(1 - s * s);
    const Vec2 d = c * u + s * v, n = left(d);
    pa = a.c - signedR(a) * n;
    pb = b.c - signedR(b) * n;
    return true;
}

}

Loop DrivePath::loop() const {
    Loop out;
    for (size_t i = 0; i < arcs.size(); ++i) {
        if (wrap[i] > 0) out.push_back(arcs[i]);
        out.push_back(tangents[i]);
    }
    return out;
}

Result<DrivePath> drivePath(const std::vector<Wheel>& wheels) {
    const size_t n = wheels.size();
    if (n < 2) return Error("DRIVE_WHEELS").with("actual", double(n));
    for (size_t i = 0; i < n; ++i) {
        if (!(wheels[i].r > 0)) return Error("DRIVE_RADIUS").with("index", double(i));
        const Wheel& p = wheels[(i + n - 1) % n];
        if ((p.c - wheels[i].c).norm() < 1e-9 && std::abs(p.r - wheels[i].r) < 1e-9 && p.side == wheels[i].side && n > 2)
            return Error("DRIVE_WHEEL_TWICE").with("index", double(i));
    }
    DrivePath out;
    std::vector<Point2> dep(n), arr(n);
    for (size_t i = 0; i < n; ++i) {
        const size_t j = (i + 1) % n;
        Point2 a, b;
        if (!tangent(wheels[i], wheels[j], a, b)) return Error("DRIVE_WHEELS_TOUCH").with("index", double(i)).with("next", double(j));
        dep[i] = a, arr[j] = b;
        Seg t;
        t.kind = Seg::Kind::Line;
        t.a = a, t.b = b;
        out.tangents.push_back(t);
    }
    double turn = 0;
    out.arcs.resize(n);
    out.wrap.resize(n);
    for (size_t i = 0; i < n; ++i) {
        const Wheel& w = wheels[i];
        Seg s;
        s.kind = Seg::Kind::Arc;
        s.center = w.c, s.radius = w.r, s.a = arr[i], s.b = dep[i];
        s.ccw = w.side == Side::Outer;
        const Vec2 u = arr[i] - w.c, v = dep[i] - w.c;
        double a = std::atan2(cross(u, v), u.dot(v));
        if (!s.ccw) a = -a;
        if (a < 0) a += 2 * PI;
        if (a > 2 * PI - 1e-12) a = 0;
        out.arcs[i] = s;
        out.wrap[i] = a;
        turn += s.ccw ? a : -a;
        out.length += w.r * a;
    }
    for (size_t i = 0; i < n; ++i) out.length += (out.tangents[i].b - out.tangents[i].a).norm();
    const double k = std::round(turn / (2 * PI));
    if (std::abs(k) > 1) {
        size_t worst = 0;
        for (size_t i = 1; i < n; ++i)
            if (out.wrap[i] > out.wrap[worst]) worst = i;
        return Error("DRIVE_WRAP_INVALID").with("index", double(worst));
    }
    return out;
}

double openLength(double a, double d1, double d2) {
    const double g = std::asin((d2 - d1) / (2 * a));
    return 2 * a * std::cos(g) + PI * (d1 + d2) / 2 + g * (d2 - d1);
}

double beltLength(double a, double d1, double d2) { return 2 * a + PI * (d1 + d2) / 2 + (d2 - d1) * (d2 - d1) / (4 * a); }

Result<double> beltCentreDistance(double Lp, double d1, double d2) {
    const double w = 2 * Lp - PI * (d1 + d2), disc = w * w - 8 * (d2 - d1) * (d2 - d1);
    if (!(w > 0) || disc < 0) return Error("DRIVE_LENGTH").with("actual", Lp);
    return (w + std::sqrt(disc)) / 8;
}

double chainLinks(double a, double t, int z1, int z2) {
    const double q = (z2 - z1) / (2 * PI);
    return 2 * a / t + (z1 + z2) / 2.0 + q * q * t / a;
}

Result<double> chainCentreDistance(double links, double t, int z1, int z2) {
    const double q = (z2 - z1) / (2 * PI), w = links - (z1 + z2) / 2.0, disc = w * w - 8 * q * q;
    if (!(w > 0) || disc < 0) return Error("DRIVE_LENGTH").with("actual", links);
    return t / 4 * (w + std::sqrt(disc));
}

int linksFor(double length, double t, bool even) {
    int n = int(std::ceil(length / t - 1e-9));
    if (even && n % 2) ++n;
    return n;
}

Result<double> solveLength(const std::function<std::vector<Wheel>(double)>& wheels, double lo, double hi, double length) {
    auto L = [&](double s) -> Result<double> {
        auto p = drivePath(wheels(s));
        if (!p) return p.error();
        return p->length;
    };
    auto a = L(lo), b = L(hi);
    if (!a) return a.error();
    if (!b) return b.error();
    double fa = *a - length, fb = *b - length;
    if (fa == 0) return lo;
    if (fb == 0) return hi;
    if ((fa > 0) == (fb > 0))
        return Error("DRIVE_LENGTH_UNREACHED").with("actual", std::abs(fa) < std::abs(fb) ? *a : *b).with("expected", length);
    for (int it = 0; it < 200 && hi - lo > 1e-14 * std::max(1.0, std::abs(hi)); ++it) {
        const double m = (lo + hi) / 2;
        auto c = L(m);
        if (!c) return c.error();
        const double fm = *c - length;
        if (std::abs(fm) <= DRIVE_LENGTH_TOL) return m;
        if ((fm > 0) == (fa > 0)) lo = m, fa = fm;
        else hi = m;
    }
    return (lo + hi) / 2;
}

std::vector<Point2> rollersAlong(const DrivePath& path, double t, int count) {
    const Loop loop = path.loop();
    std::vector<double> starts;
    double total = 0;
    for (const Seg& s : loop) starts.push_back(total), total += segLength(s);
    auto at = [&](double s) {
        s = std::fmod(s, total);
        if (s < 0) s += total;
        size_t k = size_t(std::upper_bound(starts.begin(), starts.end(), s) - starts.begin()) - 1;
        const double len = segLength(loop[k]);
        return segPoint(loop[k], len > 0 ? (s - starts[k]) / len : 0);
    };
    std::vector<Point2> out{at(0)};
    double s = 0;
    const int limit = count > 0 ? count : int(total / t * 1.5) + 2;
    while (int(out.size()) < limit) {
        double lo = s, hi = s + t;
        const Point2 p = out.back();
        while ((at(hi) - p).norm() < t && hi - s < 4 * t) hi += t / 8;
        for (int it = 0; it < 100; ++it) {
            const double m = (lo + hi) / 2;
            ((at(m) - p).norm() < t ? lo : hi) = m;
        }
        s = (lo + hi) / 2;
        if (count == 0 && s > total - 1e-9) break;
        out.push_back(at(s));
    }
    return out;
}

Sag catenarySag(double span, double length) {
    Sag out;
    out.length = length;
    if (!(length > span) || !(span > 0)) {
        out.length = span;
        return out;
    }
    double lo = 1e-9 * span, hi = 1e9 * span;
    for (int it = 0; it < 400; ++it) {
        const double m = std::sqrt(lo * hi), Lm = 2 * m * std::sinh(span / (2 * m));
        (Lm > length ? lo : hi) = m;
    }
    out.a = std::sqrt(lo * hi);
    out.f = out.a * (std::cosh(span / (2 * out.a)) - 1);
    out.length = 2 * out.a * std::sinh(span / (2 * out.a));
    return out;
}

Result<VariatorSetting> variatorSetting(double a, double Lp, double i, double d1min, double d1max) {
    if (!(i > 0)) return Error("DRIVE_RATIO").with("actual", i);
    auto f = [&](double d1) { return beltLength(a, d1, i * d1) - Lp; };
    double lo = d1min, hi = d1max, flo = f(lo), fhi = f(hi);
    if ((flo > 0) == (fhi > 0)) return Error("DRIVE_LENGTH_UNREACHED").with("actual", std::abs(flo) < std::abs(fhi) ? flo + Lp : fhi + Lp).with("expected", Lp);
    for (int it = 0; it < 200; ++it) {
        const double m = (lo + hi) / 2, fm = f(m);
        if ((fm > 0) == (flo > 0)) lo = m, flo = fm;
        else hi = m;
    }
    const double d1 = (lo + hi) / 2;
    return VariatorSetting{d1, i * d1};
}

}

namespace construe::drive {

namespace {

double crossR(const Vec2& a, const Vec2& b) { return a.x() * b.y() - a.y() * b.x(); }
Vec2 rot90(const Vec2& v) { return Vec2(-v.y(), v.x()); }

std::optional<Vec2> tangentNormal(const Point2& c1, double rho1, const Point2& c2, double rho2) {
    const Vec2 d = c2 - c1;
    const double L = d.norm();
    if (L < 1e-12) return std::nullopt;
    const double k = (rho1 - rho2) / L;
    if (std::abs(k) > 1 - 1e-12) return std::nullopt;
    const Vec2 dh = d / L;
    return Vec2(k * dh - std::sqrt(1 - k * k) * rot90(dh));
}

}

Loop RopePath::segments() const {
    Loop out;
    for (size_t i = 0; i < arcs.size(); ++i) {
        out.push_back(tangents[i]);
        out.push_back(arcs[i]);
    }
    if (!tangents.empty()) out.push_back(tangents.back());
    return out;
}

Result<RopePath> ropePath(const Point2& start, const std::vector<Wheel>& wheels, const Point2& end) {
    if (wheels.empty()) return Error("DRIVE_WHEELS").with("actual", 0.0);
    for (size_t i = 0; i < wheels.size(); ++i)
        if (!(wheels[i].r > 0)) return Error("DRIVE_RADIUS").with("index", double(i));
    const int n = int(wheels.size());
    auto center = [&](int i) { return i < 0 ? start : i >= n ? end : wheels[size_t(i)].c; };
    auto rho = [&](int i) { return i < 0 || i >= n ? 0.0 : wheels[size_t(i)].side == Side::Outer ? wheels[size_t(i)].r : -wheels[size_t(i)].r; };
    RopePath p;
    std::vector<Vec2> ms;
    for (int i = -1; i < n; ++i) {
        const auto m = tangentNormal(center(i), rho(i), center(i + 1), rho(i + 1));
        if (!m) return Error("DRIVE_WHEELS_TOUCH").with("index", double(i)).with("next", double(i + 1));
        ms.push_back(*m);
        Seg t;
        t.kind = Seg::Kind::Line;
        t.a = center(i) + rho(i) * *m, t.b = center(i + 1) + rho(i + 1) * *m;
        p.tangents.push_back(t);
        p.length += (t.b - t.a).norm();
    }
    for (int i = 0; i < n; ++i) {
        const Wheel& w = wheels[size_t(i)];
        const double r = rho(i);
        const Vec2 vin = r * ms[size_t(i)], vout = r * ms[size_t(i + 1)];
        double sweep = w.side == Side::Outer ? std::atan2(crossR(vin, vout), vin.dot(vout)) : std::atan2(crossR(vout, vin), vin.dot(vout));
        if (sweep < 0) sweep += 2 * PI;
        Seg a;
        a.kind = Seg::Kind::Arc;
        a.center = w.c, a.radius = w.r, a.a = w.c + vin, a.b = w.c + vout, a.ccw = w.side == Side::Outer;
        p.arcs.push_back(a);
        p.wrap.push_back(sweep);
        p.length += w.r * sweep;
    }
    return p;
}

int ropeMultiplicity(const std::vector<bool>& moving, bool startMoves, bool endMoves) {
    const int n = int(moving.size());
    auto moves = [&](int i) { return i < 0 ? startMoves : i >= n ? endMoves : bool(moving[size_t(i)]); };
    int k = 0;
    for (int i = -1; i < n; ++i)
        if (moves(i) != moves(i + 1)) ++k;
    return k;
}

}
