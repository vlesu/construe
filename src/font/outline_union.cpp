// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "font/outline_union.h"

#include "base_geom/geom2.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <tuple>

namespace construe::font {

namespace {

using geom2::cross2;
using geom2::perp;

constexpr double OUTLINE_SNAP_REL = 1e-9;
constexpr double OUTLINE_OFFSET_REL = 1e-6;
constexpr double OUTLINE_VERTEX_REL = 1e-6;
constexpr double OUTLINE_PINCH_REL = 1e-4;

struct DC {
    Curve2::Kind kind = Curve2::Kind::Line;
    Point2 s = Point2::Zero(), e = Point2::Zero();
    Point2 c = Point2::Zero();
    double r = 0, th0 = 0, sw = 0;
    std::vector<Point2> poles;
};

Point2 bez(const std::vector<Point2>& p, double t) {
    std::vector<Point2> q = p;
    for (size_t k = q.size(); k > 1; --k)
        for (size_t i = 0; i + 1 < k; ++i) q[i] = (1 - t) * q[i] + t * q[i + 1];
    return q[0];
}

std::vector<Point2> bezPiece(const std::vector<Point2>& p, double t0, double t1) {
    auto split = [](const std::vector<Point2>& q, double t, std::vector<Point2>& left, std::vector<Point2>& rightPart) {
        std::vector<Point2> w = q;
        const size_t n = q.size();
        left.assign(n, Point2::Zero());
        rightPart.assign(n, Point2::Zero());
        for (size_t k = 0; k < n; ++k) {
            left[k] = w[0];
            rightPart[n - 1 - k] = w[n - 1 - k];
            for (size_t i = 0; i + 1 < n - k; ++i) w[i] = (1 - t) * w[i] + t * w[i + 1];
        }
    };
    std::vector<Point2> l, rr, l2, r2;
    split(p, t1, l, rr);
    if (t1 <= 0) return std::vector<Point2>(p.size(), p.front());
    split(l, t0 / t1, l2, r2);
    return r2;
}

Point2 at(const DC& d, double t) {
    switch (d.kind) {
        case Curve2::Kind::Line: return d.s + t * (d.e - d.s);
        case Curve2::Kind::Arc: {
            const double a = d.th0 + d.sw * t;
            return d.c + d.r * Vec2(std::cos(a), std::sin(a));
        }
        case Curve2::Kind::Bezier: return bez(d.poles, t);
    }
    return d.s;
}

Vec2 der(const DC& d, double t) {
    switch (d.kind) {
        case Curve2::Kind::Line: return d.e - d.s;
        case Curve2::Kind::Arc: {
            const double a = d.th0 + d.sw * t;
            return d.sw * d.r * Vec2(-std::sin(a), std::cos(a));
        }
        case Curve2::Kind::Bezier: {
            const size_t n = d.poles.size() - 1;
            std::vector<Point2> q(n);
            for (size_t i = 0; i < n; ++i) q[i] = Point2(double(n) * (d.poles[i + 1] - d.poles[i]));
            return bez(q, t);
        }
    }
    return Vec2::Zero();
}

struct Box {
    double x0 = std::numeric_limits<double>::infinity(), y0 = x0, x1 = -x0, y1 = -x0;
    void add(const Point2& p) { x0 = std::min(x0, p.x()), y0 = std::min(y0, p.y()), x1 = std::max(x1, p.x()), y1 = std::max(y1, p.y()); }
    void add(const Box& b) { x0 = std::min(x0, b.x0), y0 = std::min(y0, b.y0), x1 = std::max(x1, b.x1), y1 = std::max(y1, b.y1); }
    bool meets(const Box& b, double tol) const { return x0 <= b.x1 + tol && b.x0 <= x1 + tol && y0 <= b.y1 + tol && b.y0 <= y1 + tol; }
    double size() const { return std::max(x1 - x0, y1 - y0); }
};

Box box(const DC& d, double t0 = 0, double t1 = 1) {
    Box b;
    b.add(at(d, t0));
    b.add(at(d, t1));
    if (d.kind == Curve2::Kind::Bezier) {
        for (const auto& p : bezPiece(d.poles, t0, t1)) b.add(p);
    } else if (d.kind == Curve2::Kind::Arc) {
        const double a0 = d.th0 + d.sw * t0, a1 = d.th0 + d.sw * t1;
        const double lo = std::min(a0, a1), hi = std::max(a0, a1);
        for (double k = std::ceil(lo / (PI / 2)); k * (PI / 2) <= hi; k += 1) b.add(d.c + d.r * Vec2(std::cos(k * PI / 2), std::sin(k * PI / 2)));
    }
    return b;
}

double polesArea2(const std::vector<Point2>& p) {
    const double g[3] = {0.5 - std::sqrt(0.15), 0.5, 0.5 + std::sqrt(0.15)}, w[3] = {5.0 / 18, 8.0 / 18, 5.0 / 18};
    DC d;
    d.kind = Curve2::Kind::Bezier;
    d.poles = p;
    double s = 0;
    for (int i = 0; i < 3; ++i) {
        const Point2 q = at(d, g[i]);
        const Vec2 v = der(d, g[i]);
        s += w[i] * (q.x() * v.y() - q.y() * v.x());
    }
    return s;
}

std::vector<DC> directed(const Contour& c) {
    std::vector<DC> out;
    out.reserve(c.size());
    for (size_t i = 0; i < c.size(); ++i) {
        const Curve2& k = c[i];
        DC d;
        d.kind = k.kind;
        d.s = k.a, d.e = k.b;
        if (k.kind == Curve2::Kind::Bezier) d.poles = k.poles;
        if (k.kind == Curve2::Kind::Arc) {
            d.c = k.center;
            d.r = (k.a - k.center).norm();
            const double sweep = geom2::arcSweep(k.center, k.a, k.b);
            bool reverse = false;
            if (i > 0) {
                const Point2 prev = out.back().e;
                reverse = (k.b - prev).norm() < (k.a - prev).norm();
            } else if (c.size() > 1) {
                const Curve2& n = c[1];
                auto dist = [&](const Point2& p) { return std::min((n.a - p).norm(), (n.b - p).norm()); };
                reverse = dist(k.a) < dist(k.b);
            }
            if (reverse) {
                d.s = k.b, d.e = k.a;
                d.th0 = geom2::angleOf(k.center, k.b);
                d.sw = -sweep;
            } else {
                d.th0 = geom2::angleOf(k.center, k.a);
                d.sw = sweep;
            }
        }
        out.push_back(std::move(d));
    }
    return out;
}

Curve2 toCurve(const DC& d) {
    Curve2 k;
    k.kind = d.kind;
    k.a = d.s, k.b = d.e;
    if (d.kind == Curve2::Kind::Bezier) k.poles = d.poles;
    if (d.kind == Curve2::Kind::Arc) {
        k.center = d.c;
        if (d.sw < 0) k.a = d.e, k.b = d.s;
    }
    return k;
}

DC reverse(const DC& d) {
    DC r = d;
    r.s = d.e, r.e = d.s;
    if (d.kind == Curve2::Kind::Arc) r.th0 = d.th0 + d.sw, r.sw = -d.sw;
    if (d.kind == Curve2::Kind::Bezier) std::reverse(r.poles.begin(), r.poles.end());
    return r;
}

DC piece(const DC& d, double t0, double t1, const Point2& s, const Point2& e) {
    DC p = d;
    p.s = s, p.e = e;
    if (d.kind == Curve2::Kind::Arc) p.th0 = d.th0 + d.sw * t0, p.sw = d.sw * (t1 - t0);
    if (d.kind == Curve2::Kind::Bezier) {
        p.poles = bezPiece(d.poles, t0, t1);
        p.poles.front() = s, p.poles.back() = e;
    }
    return p;
}

double paramOf(const DC& d, const Point2& X) {
    switch (d.kind) {
        case Curve2::Kind::Line: {
            const Vec2 v = d.e - d.s;
            const double l2 = v.squaredNorm();
            return l2 > 0 ? std::clamp((X - d.s).dot(v) / l2, 0.0, 1.0) : 0.0;
        }
        case Curve2::Kind::Arc: {
            const double a = geom2::angleOf(d.c, X);
            double rel = d.sw > 0 ? geom2::normalizeAngle0To2Pi(a - d.th0) : geom2::normalizeAngle0To2Pi(d.th0 - a);
            const double span = std::abs(d.sw);
            if (rel > span) rel = (rel - span < 2 * PI - rel) ? span : 0.0;
            return span > 0 ? rel / span : 0.0;
        }
        case Curve2::Kind::Bezier: {
            double best = 0, bd = std::numeric_limits<double>::infinity();
            for (int i = 0; i <= 64; ++i) {
                const double t = i / 64.0, dd = (at(d, t) - X).squaredNorm();
                if (dd < bd) bd = dd, best = t;
            }
            double lo = std::max(0.0, best - 1.0 / 64), hi = std::min(1.0, best + 1.0 / 64);
            for (int it = 0; it < 80; ++it) {
                const double m1 = lo + (hi - lo) * 0.381966, m2 = lo + (hi - lo) * 0.618034;
                if ((at(d, m1) - X).squaredNorm() < (at(d, m2) - X).squaredNorm()) hi = m2;
                else lo = m1;
            }
            return (lo + hi) / 2;
        }
    }
    return 0;
}

struct Hit {
    double ta = 0, tb = 0;
    Point2 x = Point2::Zero();
};

std::vector<Hit> hits(const DC& A, const DC& B, double tol, const Point2* shared) {
    std::vector<Hit> out;
    auto add = [&](const Point2& X) {
        const double ta = paramOf(A, X), tb = paramOf(B, X);
        if ((at(A, ta) - X).norm() > 4 * tol || (at(B, tb) - X).norm() > 4 * tol) return;
        out.push_back({ta, tb, X});
    };
    const bool bezier = A.kind == Curve2::Kind::Bezier || B.kind == Curve2::Kind::Bezier;
    if (!bezier) {
        auto circle = [](const DC& d) { return d.kind == Curve2::Kind::Arc; };
        if (!circle(A) && !circle(B)) {
            const Vec2 d1 = A.e - A.s, d2 = B.e - B.s;
            const double den = cross2(d1, d2);
            if (std::abs(den) > 1e-12 * d1.norm() * d2.norm()) {
                const double u = cross2(B.s - A.s, d2) / den, v = cross2(B.s - A.s, d1) / den;
                if (u >= -1e-9 && u <= 1 + 1e-9 && v >= -1e-9 && v <= 1 + 1e-9) add(A.s + u * d1);
            }
        } else if (circle(A) != circle(B)) {
            const DC& L = circle(A) ? B : A;
            const DC& C = circle(A) ? A : B;
            const Vec2 d = L.e - L.s;
            if (d.norm() > 0)
                for (const Point2& X : geom2::lineCircle(L.s, d.normalized(), C.c, C.r, tol)) add(X);
        } else {
            for (const Point2& X : geom2::circleCircle(A.c, A.r, B.c, B.r, tol)) add(X);
        }
    } else {
        const double near = shared ? OUTLINE_VERTEX_REL / OUTLINE_SNAP_REL * tol : 0;
        std::vector<Hit> raw;
        std::function<void(double, double, double, double, int)> rec = [&](double a0, double a1, double b0, double b1, int depth) {
            if (raw.size() > 64) return;
            const Box ba = box(A, a0, a1), bb = box(B, b0, b1);
            if (!ba.meets(bb, tol)) return;
            if (shared) {
                Box near2;
                near2.add(*shared - Vec2(near, near));
                near2.add(*shared + Vec2(near, near));
                if (near2.meets(ba, 0) && near2.meets(bb, 0) && ba.size() < near && bb.size() < near) return;
            }
            if (depth > 60 || (ba.size() < tol && bb.size() < tol)) {
                const double ta = (a0 + a1) / 2, tb = (b0 + b1) / 2;
                raw.push_back({ta, tb, Point2((at(A, ta) + at(B, tb)) / 2)});
                return;
            }
            if (ba.size() >= bb.size()) {
                rec(a0, (a0 + a1) / 2, b0, b1, depth + 1), rec((a0 + a1) / 2, a1, b0, b1, depth + 1);
            } else {
                rec(a0, a1, b0, (b0 + b1) / 2, depth + 1), rec(a0, a1, (b0 + b1) / 2, b1, depth + 1);
            }
        };
        rec(0, 1, 0, 1, 0);
        if (raw.size() <= 64)
            for (const auto& h : raw) {
                bool dup = false;
                for (const auto& o : out) dup = dup || (o.x - h.x).norm() < 16 * tol;
                if (!dup) out.push_back(h);
            }
    }
    for (const auto& [P, onA, t] : {std::tuple{A.s, true, 0.0}, std::tuple{A.e, true, 1.0}, std::tuple{B.s, false, 0.0}, std::tuple{B.e, false, 1.0}}) {
        const DC& other = onA ? B : A;
        const double u = paramOf(other, P);
        if ((at(other, u) - P).norm() > tol) continue;
        out.push_back(onA ? Hit{t, u, P} : Hit{u, t, P});
    }
    for (auto& h : out) {
        for (const auto& [P, isA, t] : {std::tuple{A.s, true, 0.0}, std::tuple{A.e, true, 1.0}, std::tuple{B.s, false, 0.0}, std::tuple{B.e, false, 1.0}}) {
            if ((h.x - P).norm() > tol) continue;
            h.x = P;
            (isA ? h.ta : h.tb) = t;
        }
    }
    return out;
}

int winding(const std::vector<DC>& curves, const Point2& P) {
    int w = 0;
    auto edge = [&](const Point2& a, const Point2& b, const std::function<double()>& xAt) {
        if ((a.y() <= P.y()) == (b.y() <= P.y())) return;
        if (xAt() > P.x()) w += b.y() > a.y() ? 1 : -1;
    };
    for (const DC& d : curves) {
        switch (d.kind) {
            case Curve2::Kind::Line:
                edge(d.s, d.e, [&] { return d.s.x() + (P.y() - d.s.y()) * (d.e.x() - d.s.x()) / (d.e.y() - d.s.y()); });
                break;
            case Curve2::Kind::Arc: {
                std::vector<double> ts{0.0};
                const double a0 = d.th0, a1 = d.th0 + d.sw;
                const double lo = std::min(a0, a1), hi = std::max(a0, a1);
                for (double k = std::ceil((lo - PI / 2) / PI); PI / 2 + k * PI < hi; k += 1) {
                    const double a = PI / 2 + k * PI;
                    if (a > lo) ts.push_back((a - a0) / d.sw);
                }
                ts.push_back(1.0);
                std::sort(ts.begin(), ts.end());
                for (size_t i = 0; i + 1 < ts.size(); ++i) {
                    const Point2 p = ts[i] == 0 ? d.s : at(d, ts[i]), q = ts[i + 1] == 1 ? d.e : at(d, ts[i + 1]);
                    const double side = at(d, (ts[i] + ts[i + 1]) / 2).x() >= d.c.x() ? 1.0 : -1.0;
                    edge(p, q, [&] {
                        const double dy = P.y() - d.c.y();
                        return d.c.x() + side * std::sqrt(std::max(0.0, d.r * d.r - dy * dy));
                    });
                }
                break;
            }
            case Curve2::Kind::Bezier: {
                const size_t n = d.poles.size() - 1;
                std::vector<double> ys;
                for (size_t i = 0; i < n; ++i) ys.push_back(double(n) * (d.poles[i + 1].y() - d.poles[i].y()));
                std::vector<double> ts{0.0, 1.0};
                if (ys.size() == 2) {
                    const double den = ys[0] - ys[1];
                    if (std::abs(den) > 0) ts.push_back(ys[0] / den);
                } else if (ys.size() == 3) {
                    const double a = ys[0] - 2 * ys[1] + ys[2], b = 2 * (ys[1] - ys[0]), c = ys[0];
                    if (std::abs(a) > 1e-300) {
                        const double disc = b * b - 4 * a * c;
                        if (disc >= 0) ts.push_back((-b + std::sqrt(disc)) / (2 * a)), ts.push_back((-b - std::sqrt(disc)) / (2 * a));
                    } else if (std::abs(b) > 0) {
                        ts.push_back(-c / b);
                    }
                }
                ts.erase(std::remove_if(ts.begin(), ts.end(), [](double t) { return !(t >= 0 && t <= 1); }), ts.end());
                std::sort(ts.begin(), ts.end());
                for (size_t i = 0; i + 1 < ts.size(); ++i) {
                    const double t0 = ts[i], t1 = ts[i + 1];
                    if (!(t1 > t0)) continue;
                    const Point2 p = t0 == 0 ? d.s : at(d, t0), q = t1 == 1 ? d.e : at(d, t1);
                    edge(p, q, [&] {
                        double lo = t0, hi = t1;
                        const bool up = q.y() > p.y();
                        for (int it = 0; it < 80; ++it) {
                            const double m = (lo + hi) / 2;
                            if ((at(d, m).y() < P.y()) == up) lo = m;
                            else hi = m;
                        }
                        return at(d, (lo + hi) / 2).x();
                    });
                }
                break;
            }
        }
    }
    return w;
}

double extent(const std::vector<std::vector<DC>>& cs) {
    Box b;
    for (const auto& c : cs)
        for (const auto& d : c) b.add(box(d));
    return std::max(b.size(), 1e-9);
}

struct Indexed {
    DC d;
    size_t contour = 0, index = 0;
    Box b;
};

std::vector<Indexed> flatten(const std::vector<std::vector<DC>>& cs) {
    std::vector<Indexed> out;
    for (size_t i = 0; i < cs.size(); ++i)
        for (size_t j = 0; j < cs[i].size(); ++j) out.push_back({cs[i][j], i, j, box(cs[i][j])});
    return out;
}

const Point2* sharedEnd(const Indexed& a, const Indexed& b, size_t n) {
    if (a.contour != b.contour || n < 2) return nullptr;
    if ((a.index + 1) % n == b.index) return &a.d.e;
    if ((b.index + 1) % n == a.index) return &b.d.e;
    return nullptr;
}

bool crosses(const std::vector<Hit>& hs, const Point2* shared, double tol) {
    for (const auto& h : hs)
        if (!shared || (h.x - *shared).norm() > tol) return true;
    return false;
}

}

Contour reversed(const Contour& c) {
    auto ds = directed(c);
    Contour out;
    for (auto it = ds.rbegin(); it != ds.rend(); ++it) out.push_back(toCurve(reverse(*it)));
    return out;
}

double signedArea(const std::vector<Contour>& contours) {
    double s = 0;
    for (const auto& c : contours)
        for (const DC& d : directed(c)) {
            if (d.kind == Curve2::Kind::Bezier) {
                s += polesArea2(d.poles) / 2;
                continue;
            }
            s += (d.s.x() * d.e.y() - d.e.x() * d.s.y()) / 2;
            if (d.kind == Curve2::Kind::Arc) s += (d.sw > 0 ? 1 : -1) * geom2::circularSegmentArea(d.r, std::abs(d.sw));
        }
    return s;
}

bool contoursIntersect(const std::vector<Contour>& contours) {
    std::vector<std::vector<DC>> cs;
    for (const auto& c : contours) cs.push_back(directed(c));
    const double tol = OUTLINE_SNAP_REL * extent(cs);
    const auto all = flatten(cs);
    for (size_t i = 0; i < all.size(); ++i)
        for (size_t j = i + 1; j < all.size(); ++j) {
            if (!all[i].b.meets(all[j].b, tol)) continue;
            const Point2* shared = sharedEnd(all[i], all[j], cs[all[i].contour].size());
            if (crosses(hits(all[i].d, all[j].d, tol, shared), shared, tol)) return true;
        }
    return false;
}

bool contoursIntersect(const std::vector<Contour>& a, const std::vector<Contour>& b) {
    std::vector<std::vector<DC>> ca, cb, both;
    for (const auto& c : a) ca.push_back(directed(c)), both.push_back(ca.back());
    for (const auto& c : b) cb.push_back(directed(c)), both.push_back(cb.back());
    const double tol = OUTLINE_SNAP_REL * extent(both);
    const auto fa = flatten(ca), fb = flatten(cb);
    Box ba, bb;
    for (const auto& x : fa) ba.add(x.b);
    for (const auto& x : fb) bb.add(x.b);
    if (!ba.meets(bb, tol)) return false;
    for (const auto& x : fa)
        for (const auto& y : fb)
            if (x.b.meets(y.b, tol) && !hits(x.d, y.d, tol, nullptr).empty()) return true;
    return false;
}

std::optional<std::vector<Contour>> unionNonzero(const std::vector<Contour>& contours) {
    std::vector<std::vector<DC>> cs;
    for (const auto& c : contours) cs.push_back(directed(c));
    const double ext = extent(cs);
    const double tol = OUTLINE_SNAP_REL * ext;
    const auto all = flatten(cs);
    std::vector<DC> curves;
    for (const auto& x : all) curves.push_back(x.d);
    std::vector<std::vector<std::pair<double, Point2>>> cuts(all.size());
    for (size_t i = 0; i < all.size(); ++i)
        for (size_t j = i + 1; j < all.size(); ++j) {
            if (!all[i].b.meets(all[j].b, tol)) continue;
            const Point2* shared = sharedEnd(all[i], all[j], cs[all[i].contour].size());
            for (const auto& h : hits(all[i].d, all[j].d, tol, shared)) {
                if (shared && (h.x - *shared).norm() <= tol) continue;
                if (h.ta > 0 && h.ta < 1) cuts[i].push_back({h.ta, h.x});
                if (h.tb > 0 && h.tb < 1) cuts[j].push_back({h.tb, h.x});
            }
        }
    if (std::all_of(cuts.begin(), cuts.end(), [](const auto& c) { return c.empty(); })) {
        bool common = false;
        for (size_t i = 0; i < all.size() && !common; ++i)
            for (size_t j = i + 1; j < all.size() && !common; ++j)
                if (all[i].b.meets(all[j].b, tol) && !sharedEnd(all[i], all[j], cs[all[i].contour].size()))
                    common = !hits(all[i].d, all[j].d, tol, nullptr).empty();
        if (!common) return std::nullopt;
    }
    std::vector<DC> pieces;
    for (size_t i = 0; i < all.size(); ++i) {
        auto& cu = cuts[i];
        std::sort(cu.begin(), cu.end(), [](const auto& x, const auto& y) { return x.first < y.first; });
        double t0 = 0;
        Point2 p0 = all[i].d.s;
        for (const auto& [t, X] : cu) {
            if ((X - p0).norm() <= tol) continue;
            pieces.push_back(piece(all[i].d, t0, t, p0, X));
            t0 = t, p0 = X;
        }
        if ((all[i].d.e - p0).norm() > tol) pieces.push_back(piece(all[i].d, t0, 1, p0, all[i].d.e));
    }
    std::vector<DC> kept;
    bool dropped = false;
    for (const DC& p : pieces) {
        const double len = (p.e - p.s).norm();
        if (len <= tol) continue;
        Vec2 t = der(p, 0.5);
        if (t.norm() <= 0) continue;
        t.normalize();
        const Point2 m = at(p, 0.5);
        const double off = std::min(OUTLINE_OFFSET_REL * ext, 0.05 * len);
        const bool inL = winding(curves, m + off * perp(t)) != 0, inR = winding(curves, m - off * perp(t)) != 0;
        if (inL == inR) {
            dropped = true;
            continue;
        }
        const DC q = inL ? p : reverse(p);
        const Point2 qm = at(q, 0.5);
        bool dup = false;
        for (const DC& k : kept) dup = dup || ((k.s - q.s).norm() <= tol && (k.e - q.e).norm() <= tol && (at(k, 0.5) - qm).norm() <= 16 * tol);
        if (!dup) kept.push_back(q);
        dropped = dropped || dup;
    }
    if (!dropped) return std::nullopt;
    std::vector<bool> used(kept.size(), false);
    std::vector<std::vector<DC>> loops;
    for (size_t s = 0; s < kept.size(); ++s) {
        if (used[s]) continue;
        std::vector<size_t> loop{s};
        used[s] = true;
        bool closed = false;
        for (size_t guard = 0; guard <= kept.size(); ++guard) {
            const DC& cur = kept[loop.back()];
            const Vec2 tin = der(cur, 1);
            double best = std::numeric_limits<double>::infinity();
            long pick = -1;
            auto consider = [&](size_t k) {
                const Vec2 tout = der(kept[k], 0);
                const double turn = std::atan2(cross2(tin, tout), tin.dot(tout));
                if (turn < best) best = turn, pick = long(k);
            };
            if ((kept[s].s - cur.e).norm() <= tol) consider(s);
            for (size_t k = 0; k < kept.size(); ++k)
                if (!used[k] && (kept[k].s - cur.e).norm() <= tol) consider(k);
            if (pick < 0) break;
            if (size_t(pick) == s) {
                closed = true;
                break;
            }
            used[size_t(pick)] = true;
            loop.push_back(size_t(pick));
        }
        if (!closed || loop.size() < 2) continue;
        std::vector<DC> c;
        for (size_t k = 0; k < loop.size(); ++k) {
            DC d = kept[loop[k]];
            d.s = kept[loop[(k + loop.size() - 1) % loop.size()]].e;
            if (d.kind == Curve2::Kind::Bezier) d.poles.front() = d.s;
            c.push_back(std::move(d));
        }
        loops.push_back(std::move(c));
    }
    const double cut = OUTLINE_PINCH_REL * ext;
    std::vector<Point2> seen;
    for (auto& c : loops) {
        std::vector<DC> next;
        for (size_t k = 0; k < c.size(); ++k) next.push_back(c[k]);
        for (size_t k = 0; k < next.size(); ++k) {
            const Point2 P = next[k].s;
            bool again = false;
            for (const auto& q : seen) again = again || (q - P).norm() <= 16 * tol;
            if (!again) {
                seen.push_back(P);
                continue;
            }
            DC& in = next[(k + next.size() - 1) % next.size()];
            DC& outc = next[k];
            if ((in.e - in.s).norm() <= 2 * cut || (outc.e - outc.s).norm() <= 2 * cut) continue;
            auto paramAt = [&](const DC& d, bool fromEnd) {
                double lo = 0, hi = 1;
                for (int it = 0; it < 80; ++it) {
                    const double m = (lo + hi) / 2, dist = (at(d, fromEnd ? 1 - m : m) - P).norm();
                    if (dist < cut) lo = m;
                    else hi = m;
                }
                return fromEnd ? 1 - (lo + hi) / 2 : (lo + hi) / 2;
            };
            const double tIn = paramAt(in, true), tOut = paramAt(outc, false);
            const Point2 A = at(in, tIn), B = at(outc, tOut);
            in = piece(in, 0, tIn, in.s, A);
            outc = piece(outc, tOut, 1, B, outc.e);
            DC chord;
            chord.kind = Curve2::Kind::Line;
            chord.s = A, chord.e = B;
            next.insert(next.begin() + long(k), chord);
            ++k;
        }
        c = std::move(next);
    }
    std::vector<Contour> out;
    for (const auto& c : loops) {
        Contour k;
        for (const auto& d : c) k.push_back(toCurve(d));
        if (std::abs(signedArea(std::vector<Contour>{k})) > 0) out.push_back(std::move(k));
    }
    return out;
}

}
