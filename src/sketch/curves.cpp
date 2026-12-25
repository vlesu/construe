// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "sketch/curves.h"

#include "base_geom/constants.h"
#include "base_geom/geom2.h"
#include "base_geom/spline.h"
#include "sketch/sketch.h"

#include <algorithm>
#include <cmath>

namespace construe::sketch {

const CurveKinds& curveKinds(SketchOp op) {
    using T = EntityType;
    using P = Projection::Kind;
    static const CurveKinds copy{{T::Point, T::Line, T::Circle, T::Arc, T::Ellipse, T::EllipseArc, T::Bezier, T::BSpline}, {}};
    static const CurveKinds offset{{T::Line, T::Arc, T::Circle, T::Bezier, T::BSpline}, {P::Line, P::Arc, P::Circle}};
    static const CurveKinds trimTarget{{T::Line, T::Circle, T::Arc, T::Ellipse, T::EllipseArc, T::Bezier, T::BSpline}, {}};
    static const CurveKinds trimCutter{{T::Line, T::Circle, T::Arc, T::Ellipse, T::EllipseArc, T::Bezier, T::BSpline},
                                       {P::Line, P::Circle, P::Arc, P::Ellipse, P::EllipseArc, P::Spline}};
    static const CurveKinds filletSide{{T::Line, T::Bezier, T::BSpline}, {}};
    switch (op) {
        case SketchOp::Mirror:
        case SketchOp::LinearPattern:
        case SketchOp::CircularPattern: return copy;
        case SketchOp::Offset: return offset;
        case SketchOp::TrimTarget: return trimTarget;
        case SketchOp::TrimCutter: return trimCutter;
        case SketchOp::FilletSide: return filletSide;
    }
    return copy;
}

bool acceptsElement(const SketchData& s, SketchOp op, const std::string& id) {
    const Entity* e = s.findEntity(id);
    if (!e) return false;
    const CurveKinds& k = curveKinds(op);
    if (isFormulaCurve(*e) && op != SketchOp::TrimCutter && op != SketchOp::Mirror && op != SketchOp::LinearPattern &&
        op != SketchOp::CircularPattern)
        return false;
    if (e->type != EntityType::Projected) return k.entities.count(e->type) > 0;
    const auto it = s.projections.find(id);
    return it != s.projections.end() && k.projections.count(it->second.kind) > 0;
}

std::optional<Point2> pointPos(const SketchData& s, const std::string& id, const SolvedState* st) {
    if (id == "origin") return Point2::Zero();
    if (st)
        if (const auto it = st->points.find(id); it != st->points.end()) return it->second;
    const Entity* e = s.findEntity(id);
    if (!e) return std::nullopt;
    if (e->type == EntityType::Point) return Point2(e->x, e->y);
    if (e->type != EntityType::Projected) return std::nullopt;
    const auto it = s.projections.find(id);
    if (it == s.projections.end() || it->second.kind != Projection::Kind::Point) return std::nullopt;
    return Point2(it->second.px, it->second.py);
}

std::optional<ElementGeometry> geometryOf(const SketchData& s, const std::string& id, const SolvedState* st) {
    using K = ElementGeometry::Kind;
    ElementGeometry g;
    if (id == "origin") {
        g.kind = K::Point;
        return g;
    }
    const Entity* e = s.findEntity(id);
    if (!e) return std::nullopt;
    auto P = [&](const std::string& p) { return pointPos(s, p, st); };
    switch (e->type) {
        case EntityType::Point: {
            g.kind = K::Point, g.p = *P(id);
            return g;
        }
        case EntityType::Line: {
            const auto a = P(e->p1), b = P(e->p2);
            if (!a || !b) return std::nullopt;
            g.kind = K::Line, g.a = *a, g.b = *b, g.pa = e->p1, g.pb = e->p2;
            return g;
        }
        case EntityType::Circle: {
            const auto c = P(e->center);
            if (!c) return std::nullopt;
            g.kind = K::Circle, g.c = *c, g.center = e->center, g.r = e->r;
            if (st)
                if (const auto it = st->radii.find(id); it != st->radii.end()) g.r = it->second;
            return g;
        }
        case EntityType::Arc: {
            const auto c = P(e->center), a = P(e->start), b = P(e->end);
            if (!c || !a || !b) return std::nullopt;
            g.kind = K::Arc, g.c = *c, g.a = *a, g.b = *b, g.r = (*a - *c).norm();
            g.center = e->center, g.pa = e->start, g.pb = e->end;
            return g;
        }
        case EntityType::Projected: {
            const auto it = s.projections.find(id);
            if (it == s.projections.end()) return std::nullopt;
            const Projection& p = it->second;
            g.projected = true;
            switch (p.kind) {
                case Projection::Kind::Point: g.kind = K::Point, g.p = Point2(p.px, p.py); return g;
                case Projection::Kind::Line: g.kind = K::Line, g.a = Point2(p.x1, p.y1), g.b = Point2(p.x2, p.y2); return g;
                case Projection::Kind::Circle: g.kind = K::Circle, g.c = Point2(p.cx, p.cy), g.r = p.r; return g;
                case Projection::Kind::Arc:
                    g.kind = K::Arc, g.c = Point2(p.cx, p.cy), g.a = Point2(p.sx, p.sy), g.b = Point2(p.ex, p.ey), g.r = p.r;
                    return g;
                case Projection::Kind::Ellipse:
                case Projection::Kind::EllipseArc:
                case Projection::Kind::Spline: return std::nullopt;
            }
            return std::nullopt;
        }
        default: return std::nullopt;
    }
}

std::vector<Point2> projectionPoints(const Projection& p, int steps) {
    steps = std::max(steps, 1);
    using K = Projection::Kind;
    std::vector<Point2> out;
    switch (p.kind) {
        case K::Point: return {Point2(p.px, p.py)};
        case K::Line: return {Point2(p.x1, p.y1), Point2(p.x2, p.y2)};
        case K::Circle:
        case K::Arc: {
            const Point2 c(p.cx, p.cy);
            double a0 = 0, sweep = 2 * PI;
            if (p.kind == K::Arc) {
                a0 = std::atan2(p.sy - p.cy, p.sx - p.cx);
                sweep = geom2::normalizeAngle0To2Pi(std::atan2(p.ey - p.cy, p.ex - p.cx) - a0);
                if (sweep == 0) sweep = 2 * PI;
            }
            for (int i = 0; i <= steps; ++i) {
                const double a = a0 + sweep * i / steps;
                out.push_back(c + p.r * Point2(std::cos(a), std::sin(a)));
            }
            return out;
        }
        case K::Ellipse:
        case K::EllipseArc: {
            const Point2 c(p.cx, p.cy), u(std::cos(p.angle), std::sin(p.angle)), v(-u.y(), u.x());
            if (!(p.rx > 0 && p.ry > 0)) return {};
            auto param = [&](double x, double y) {
                const Point2 d = Point2(x, y) - c;
                return std::atan2(d.dot(v) / p.ry, d.dot(u) / p.rx);
            };
            double t0 = 0, sweep = 2 * PI;
            if (p.kind == K::EllipseArc) {
                t0 = param(p.sx, p.sy);
                sweep = geom2::normalizeAngle0To2Pi(param(p.ex, p.ey) - t0);
                if (sweep == 0) sweep = 2 * PI;
            }
            for (int i = 0; i <= steps; ++i) {
                const double t = t0 + sweep * i / steps;
                out.push_back(c + p.rx * std::cos(t) * u + p.ry * std::sin(t) * v);
            }
            return out;
        }
        case K::Spline: {
            if (!spline::validate(p.spline).empty()) return {};
            const spline::Flat f = spline::expand(p.spline);
            for (int i = 0; i <= steps; ++i) out.push_back(spline::eval(f, f.a + (f.b - f.a) * i / steps));
            return out;
        }
    }
    return out;
}

CoincidenceClusters::CoincidenceClusters(const SketchData& s) {
    for (const auto& c : s.constraints)
        if (c.type == "coincident" && c.refs.size() == 2) unite(c.refs[0], c.refs[1]);
}

std::string CoincidenceClusters::root(const std::string& id) const {
    auto it = parent_.find(id);
    if (it == parent_.end()) return id;
    std::string r = id;
    while (true) {
        const auto p = parent_.find(r);
        if (p == parent_.end() || p->second == r) break;
        r = p->second;
    }
    for (std::string x = id; x != r;) {
        std::string& px = parent_[x];
        const std::string next = px;
        px = r;
        x = next;
    }
    return r;
}

void CoincidenceClusters::unite(const std::string& a, const std::string& b) {
    parent_.emplace(a, a);
    parent_.emplace(b, b);
    const std::string ra = root(a), rb = root(b);
    if (ra == rb) return;
    if (rb < ra) parent_[ra] = rb;
    else parent_[rb] = ra;
}

void CoincidenceClusters::mergeByPosition(const std::map<std::string, Point2>& positions, double tol) {
    if (!(tol > 0)) return;
    std::vector<std::pair<std::string, Point2>> v(positions.begin(), positions.end());
    for (size_t i = 0; i < v.size(); ++i)
        for (size_t j = i + 1; j < v.size(); ++j)
            if ((v[i].second - v[j].second).norm() <= tol) unite(v[i].first, v[j].first);
}

std::vector<std::string> CoincidenceClusters::members(const std::string& id) const {
    const std::string r = root(id);
    std::vector<std::string> out;
    bool self = false;
    for (const auto& [x, p] : parent_) {
        (void)p;
        if (root(x) == r) out.push_back(x), self = self || x == id;
    }
    if (!self) out.insert(std::lower_bound(out.begin(), out.end(), id), id);
    return out;
}

std::vector<std::string> curveEnds(const Entity& e) {
    switch (e.type) {
        case EntityType::Line: return {e.p1, e.p2};
        case EntityType::Arc:
        case EntityType::EllipseArc: return {e.start, e.end};
        case EntityType::Bezier:
        case EntityType::BSpline:
            if (e.periodic || e.poles.size() < 2) return {};
            return {e.poles.front(), e.poles.back()};
        default: return {};
    }
}

std::optional<Point2> tangentAtEnd(const SketchData& s, const Entity& e, const std::string& end, const SolvedState* st) {
    const auto ends = curveEnds(e);
    if (end.empty() || std::find(ends.begin(), ends.end(), end) == ends.end()) return std::nullopt;
    auto P = [&](const std::string& p) { return pointPos(s, p, st); };
    Point2 t = Point2::Zero();
    switch (e.type) {
        case EntityType::Line: {
            const auto a = P(e.p1), b = P(e.p2);
            if (!a || !b) return std::nullopt;
            t = *b - *a;
            break;
        }
        case EntityType::Arc: {
            const auto c = P(e.center), q = P(end);
            if (!c || !q) return std::nullopt;
            const Point2 r = *q - *c;
            t = Point2(-r.y(), r.x());
            break;
        }
        case EntityType::EllipseArc: {
            const auto c = P(e.center), q = P(end);
            if (!c || !q) return std::nullopt;
            double rx = e.rx, ry = e.ry, ang = e.angle;
            if (st)
                if (const auto it = st->ellipses.find(e.id); it != st->ellipses.end()) rx = it->second.rx, ry = it->second.ry, ang = it->second.angle;
            if (!(rx > 0 && ry > 0)) return std::nullopt;
            const Point2 u(std::cos(ang), std::sin(ang)), v(-u.y(), u.x()), w = *q - *c;
            const double th = std::atan2(w.dot(v) / ry, w.dot(u) / rx);
            t = u * (-rx * std::sin(th)) + v * (ry * std::cos(th));
            break;
        }
        case EntityType::Bezier:
        case EntityType::BSpline: {
            const bool first = end == e.poles.front();
            const auto a = P(first ? e.poles[0] : e.poles[e.poles.size() - 2]);
            const auto b = P(first ? e.poles[1] : e.poles.back());
            if (!a || !b) return std::nullopt;
            t = *b - *a;
            break;
        }
        default: return std::nullopt;
    }
    if (!(t.norm() > 0)) return std::nullopt;
    return Point2(t.normalized());
}

}
