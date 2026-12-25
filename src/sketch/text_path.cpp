// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "sketch/sketch.h"
#include "sketch/data.h"
#include "sketch/result.h"

#include "base_geom/constants.h"
#include "base_geom/geom2.h"
#include "base_geom/spline.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>

namespace construe::sketch {

namespace {

struct ParamCurve {
    double t0 = 0, t1 = 1;
    bool closed = false;
    std::function<std::pair<Point2, Point2>(double)> eval;
};

struct Table {
    std::vector<double> t, u;
};

Table lengths(const ParamCurve& c) {
    Table tb;
    const int n = TEXT_PATH_SAMPLES;
    Point2 prev = Point2::Zero();
    for (int i = 0; i <= n; ++i) {
        const double t = c.t0 + (c.t1 - c.t0) * i / n;
        const Point2 p = c.eval(t).first;
        tb.t.push_back(t);
        tb.u.push_back(i == 0 ? 0.0 : tb.u.back() + (p - prev).norm());
        prev = p;
    }
    return tb;
}

double paramAt(const Table& tb, double u) {
    const size_t i = size_t(std::lower_bound(tb.u.begin(), tb.u.end(), u) - tb.u.begin());
    const size_t k = std::clamp<size_t>(i, 1, tb.u.size() - 1);
    const double du = tb.u[k] - tb.u[k - 1];
    const double w = du > 0 ? std::clamp((u - tb.u[k - 1]) / du, 0.0, 1.0) : 0.0;
    return tb.t[k - 1] + w * (tb.t[k] - tb.t[k - 1]);
}
double lengthAt(const Table& tb, double t) {
    const size_t i = size_t(std::lower_bound(tb.t.begin(), tb.t.end(), t) - tb.t.begin());
    const size_t k = std::clamp<size_t>(i, 1, tb.t.size() - 1);
    const double dt = tb.t[k] - tb.t[k - 1];
    const double w = dt > 0 ? std::clamp((t - tb.t[k - 1]) / dt, 0.0, 1.0) : 0.0;
    return tb.u[k - 1] + w * (tb.u[k] - tb.u[k - 1]);
}

font::TextPath tabulated(const ParamCurve& c, const Point2& anchor) {
    auto tb = std::make_shared<Table>(lengths(c));
    font::TextPath p;
    p.length = tb->u.back();
    p.closed = c.closed;
    auto eval = c.eval;
    p.at = [tb, eval](double u) {
        const auto [pt, d] = eval(paramAt(*tb, u));
        font::PathPoint q;
        q.point = pt;
        if (d.norm() > 0) q.tangent = d.normalized();
        return q;
    };
    size_t best = 0;
    double bd = 1e300;
    for (size_t i = 0; i < tb->t.size(); ++i)
        if (const double d = (c.eval(tb->t[i]).first - anchor).squaredNorm(); d < bd) bd = d, best = i;
    double a = tb->t[best == 0 ? 0 : best - 1], b = tb->t[std::min(best + 1, tb->t.size() - 1)];
    const double g = (std::sqrt(5.0) - 1) / 2;
    auto dist = [&](double t) { return (c.eval(t).first - anchor).squaredNorm(); };
    for (int k = 0; k < 60; ++k) {
        const double x1 = b - g * (b - a), x2 = a + g * (b - a);
        if (dist(x1) < dist(x2)) b = x2;
        else a = x1;
    }
    p.start = lengthAt(*tb, (a + b) / 2);
    return p;
}

}

std::optional<font::TextPath> textPathOf(const SketchData& s, const Entity& text, const SolvedState& state) {
    if (text.type != EntityType::Text || text.path.empty()) return std::nullopt;
    const Entity* e = s.findEntity(text.path);
    if (!e) return std::nullopt;
    auto P = [&](const std::string& id) {
        auto it = state.points.find(id);
        if (it != state.points.end()) return it->second;
        const Entity* q = s.findEntity(id);
        return q ? Point2(q->x, q->y) : Point2::Zero();
    };
    const Point2 anchor = P(text.center);
    font::TextPath p;
    switch (e->type) {
        case EntityType::Line: {
            const Point2 a = P(e->p1), b = P(e->p2);
            const double L = (b - a).norm();
            if (!(L > 0)) return std::nullopt;
            const Point2 T = (b - a) / L;
            p.length = L;
            p.at = [a, T](double u) { return font::PathPoint{a + u * T, T}; };
            p.start = std::clamp((anchor - a).dot(T), 0.0, L);
            return p;
        }
        case EntityType::Circle:
        case EntityType::Arc: {
            const Point2 c = P(e->center);
            double r = 0, a0 = 0, sweep = 2 * PI;
            if (e->type == EntityType::Circle) {
                auto it = state.radii.find(e->id);
                r = it != state.radii.end() ? it->second : e->r;
            } else {
                const Point2 sa = P(e->start), ea = P(e->end);
                r = (sa - c).norm();
                a0 = std::atan2(sa.y() - c.y(), sa.x() - c.x());
                sweep = geom2::arcSweep(c, sa, ea);
            }
            if (!(r > 0) || !(sweep > 0)) return std::nullopt;
            p.length = r * sweep;
            p.closed = e->type == EntityType::Circle;
            p.at = [c, r, a0](double u) {
                const double a = a0 + u / r;
                return font::PathPoint{c + r * Point2(std::cos(a), std::sin(a)), Point2(-std::sin(a), std::cos(a))};
            };
            double da = std::atan2(anchor.y() - c.y(), anchor.x() - c.x()) - a0;
            da = std::fmod(da, 2 * PI);
            if (da < 0) da += 2 * PI;
            if (da > sweep) da = da - sweep < 2 * PI - da ? sweep : 0.0;
            p.start = r * da;
            return p;
        }
        case EntityType::Ellipse:
        case EntityType::EllipseArc: {
            auto it = state.ellipses.find(e->id);
            const SolvedState::EllipseShape sh = it != state.ellipses.end() ? it->second : SolvedState::EllipseShape{e->rx, e->ry, e->angle};
            if (!(sh.rx > 0 && sh.ry > 0)) return std::nullopt;
            const Point2 c = P(e->center), uu(std::cos(sh.angle), std::sin(sh.angle)), vv(-uu.y(), uu.x());
            const double rx = sh.rx, ry = sh.ry;
            auto param = [&](const Point2& q) { return std::atan2((q - c).dot(vv) / ry, (q - c).dot(uu) / rx); };
            ParamCurve pc;
            if (e->type == EntityType::Ellipse) {
                pc.t0 = 0, pc.t1 = 2 * PI, pc.closed = true;
            } else {
                pc.t0 = param(P(e->start));
                pc.t1 = param(P(e->end));
                while (pc.t1 <= pc.t0) pc.t1 += 2 * PI;
            }
            pc.eval = [c, uu, vv, rx, ry](double t) {
                return std::pair{Point2(c + rx * std::cos(t) * uu + ry * std::sin(t) * vv), Point2(-rx * std::sin(t) * uu + ry * std::cos(t) * vv)};
            };
            return tabulated(pc, anchor);
        }
        case EntityType::Bezier:
        case EntityType::BSpline: {
            const spline::Curve sc = splineCurve(*e, state, &s);
            if (!spline::validate(sc).empty()) return std::nullopt;
            auto f = std::make_shared<spline::Flat>(spline::expand(sc));
            ParamCurve pc;
            pc.t0 = f->a, pc.t1 = f->b, pc.closed = sc.periodic;
            pc.eval = [f](double t) {
                Point2 d[3];
                spline::derivs(*f, t, d);
                return std::pair{d[0], d[1]};
            };
            return tabulated(pc, anchor);
        }
        default:
            return std::nullopt;
    }
}

font::Layout textLayout(const SketchData& s, const Entity& text, const font::Font& f, const SolvedState& state, bool* badPath) {
    if (badPath) *badPath = false;
    if (!text.path.empty()) {
        auto p = textPathOf(s, text, state);
        if (!p) {
            if (badPath) *badPath = true;
            return {};
        }
        return font::layoutTextOnPath(f, text.text, text.height, *p, text.styles, textFallbackFonts(text), textLayoutOptions(text));
    }
    auto it = state.points.find(text.center);
    const Entity* a = s.findEntity(text.center);
    const Point2 anchor = it != state.points.end() ? it->second : a ? Point2(a->x, a->y) : Point2::Zero();
    return font::layoutText(f, text.text, text.height, anchor, text.angle, text.styles, textFallbackFonts(text), textLayoutOptions(text));
}

}
