// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "sketch/trim.h"
#include "sketch/curves.h"

#include "base_geom/geom2.h"
#include "base_ids/ids.h"
#include "sketch/region_internal.h"
#include "sketch/transfer.h"

#include <memory>

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>

namespace construe::sketch {

namespace {

using geom2::cross2;
using geom2::ccwAngle;
using geom2::perp;
double angle2pi(const Point2& v) {
    double a = geom2::angleOf(v);
    return a < 0 ? a + 2 * PI : a;
}

struct Geo {
    EntityType type = EntityType::Line;
    Point2 a = Point2::Zero(), b = Point2::Zero();
    Point2 c = Point2::Zero();
    double r = 0, alpha = 0;
    std::string pa, pb;
    double rx = 0, ry = 0, ang = 0, t0 = 0;
    std::shared_ptr<const spline::Flat> sp;
    double len = 0;
    bool ellipse() const { return type == EntityType::Ellipse || type == EntityType::EllipseArc; }
    bool isSpline() const { return isSplineType(type); }
    bool closed() const { return type == EntityType::Circle || type == EntityType::Ellipse || (sp && sp->periodic); }
    double splParam(const Point2& X) const { return (spline::closestParam(*sp, X) - sp->a) / (sp->b - sp->a); }
    double splDistance(const Point2& X) const { return (spline::eval(*sp, spline::closestParam(*sp, X)) - X).norm(); }
    Point2 u() const { return {std::cos(ang), std::sin(ang)}; }
    double param(const Point2& X) const {
        const Point2 w = X - c;
        return std::atan2(w.dot(perp(u())) / ry, w.dot(u()) / rx);
    }
    Point2 at(double t) const { return c + rx * std::cos(t) * u() + ry * std::sin(t) * perp(u()); }
    double sampson(const Point2& X) const {
        const Point2 w = X - c;
        const double s = w.dot(u()), t = w.dot(perp(u()));
        const double F = s * s / (rx * rx) + t * t / (ry * ry) - 1;
        return F / std::max(2 * std::hypot(s / (rx * rx), t / (ry * ry)), 1e-300);
    }
};

Point2 pointOf(const SketchData& s, const std::string& id) {
    if (const Entity* e = s.findEntity(id)) return {e->x, e->y};
    return Point2::Zero();
}

std::optional<Geo> geoOf(const SketchData& s, const Entity& e) {
    Geo g;
    g.type = e.type;
    switch (e.type) {
        case EntityType::Line:
            g.a = pointOf(s, e.p1), g.b = pointOf(s, e.p2), g.pa = e.p1, g.pb = e.p2;
            return g;
        case EntityType::Circle:
            g.c = pointOf(s, e.center), g.r = e.r;
            return g;
        case EntityType::Arc:
            g.c = pointOf(s, e.center), g.a = pointOf(s, e.start), g.b = pointOf(s, e.end), g.pa = e.start, g.pb = e.end;
            g.r = (g.a - g.c).norm();
            g.alpha = ccwAngle(g.a - g.c, g.b - g.c);
            if (g.alpha == 0) g.alpha = 2 * PI;
            return g;
        case EntityType::Ellipse:
        case EntityType::EllipseArc:
            g.c = pointOf(s, e.center), g.rx = e.rx, g.ry = e.ry, g.ang = e.angle;
            if (!(g.rx > 0 && g.ry > 0)) return std::nullopt;
            if (e.type == EntityType::EllipseArc) {
                g.a = pointOf(s, e.start), g.b = pointOf(s, e.end), g.pa = e.start, g.pb = e.end;
                g.t0 = g.param(g.a);
                g.alpha = geom2::normalizeAngle0To2Pi(g.param(g.b) - g.t0);
                if (g.alpha == 0) g.alpha = 2 * PI;
            }
            return g;
        case EntityType::Bezier:
        case EntityType::BSpline: {
            const spline::Curve c = splineCurve(e, {}, &s);
            if (!spline::validate(c).empty()) return std::nullopt;
            g.sp = std::make_shared<const spline::Flat>(spline::expand(c));
            g.len = spline::length(*g.sp, g.sp->a, g.sp->b);
            if (!c.periodic) g.a = c.poles.front(), g.b = c.poles.back(), g.pa = e.poles.front(), g.pb = e.poles.back();
            return g;
        }
        default: return std::nullopt;
    }
}

std::optional<Geo> projectedGeo(const SketchData& s, const Entity& e) {
    if (e.type != EntityType::Projected || !acceptsElement(s, SketchOp::TrimCutter, e.id)) return std::nullopt;
    if (const auto it = s.projections.find(e.id); it != s.projections.end() && (isEllipseProjection(it->second.kind) || it->second.kind == Projection::Kind::Spline)) {
        const Projection& q = it->second;
        Geo g;
        if (q.kind == Projection::Kind::Spline) {
            if (!spline::validate(q.spline).empty()) return std::nullopt;
            g.type = EntityType::BSpline;
            g.sp = std::make_shared<const spline::Flat>(spline::expand(q.spline));
            g.len = spline::length(*g.sp, g.sp->a, g.sp->b);
            if (!q.spline.periodic) g.a = q.spline.poles.front(), g.b = q.spline.poles.back();
            return g;
        }
        g.type = q.kind == Projection::Kind::Ellipse ? EntityType::Ellipse : EntityType::EllipseArc;
        g.c = Point2(q.cx, q.cy), g.rx = q.rx, g.ry = q.ry, g.ang = q.angle;
        if (!(g.rx > 0 && g.ry > 0)) return std::nullopt;
        if (q.kind == Projection::Kind::EllipseArc) {
            g.a = Point2(q.sx, q.sy), g.b = Point2(q.ex, q.ey);
            g.t0 = g.param(g.a);
            g.alpha = geom2::normalizeAngle0To2Pi(g.param(g.b) - g.t0);
            if (g.alpha == 0) g.alpha = 2 * PI;
        }
        return g;
    }
    const auto p = geometryOf(s, e.id);
    if (!p) return std::nullopt;
    Geo g;
    switch (p->kind) {
        case ElementGeometry::Kind::Line:
            g.type = EntityType::Line, g.a = p->a, g.b = p->b;
            return g;
        case ElementGeometry::Kind::Circle:
            g.type = EntityType::Circle, g.c = p->c, g.r = p->r;
            return g;
        case ElementGeometry::Kind::Arc:
            g.type = EntityType::Arc, g.c = p->c, g.a = p->a, g.b = p->b;
            g.r = (g.a - g.c).norm();
            g.alpha = ccwAngle(g.a - g.c, g.b - g.c);
            if (g.alpha == 0) g.alpha = 2 * PI;
            return g;
        default: return std::nullopt;
    }
}

double rawParam(const Geo& g, const Point2& X) {
    switch (g.type) {
        case EntityType::Line: {
            const Point2 d = g.b - g.a;
            const double l2 = d.squaredNorm();
            return l2 > 0 ? (X - g.a).dot(d) / l2 : 0.0;
        }
        case EntityType::Arc: return ccwAngle(g.a - g.c, X - g.c);
        case EntityType::Ellipse: return geom2::normalizeAngle0To2Pi(g.param(X));
        case EntityType::EllipseArc: return geom2::normalizeAngle0To2Pi(g.param(X) - g.t0);
        case EntityType::Bezier:
        case EntityType::BSpline: return g.splParam(X);
        default: return angle2pi(X - g.c);
    }
}

double scale(const Geo& g) {
    if (g.ellipse()) return (g.rx + g.ry) / 2;
    if (g.isSpline()) return g.len;
    return g.type == EntityType::Line ? (g.b - g.a).norm() : g.r;
}

bool onExtent(const Geo& g, const Point2& X) {
    if (g.isSpline()) return g.splDistance(X) <= 10 * TRIM_TOL;
    if (g.closed()) return true;
    const double k = scale(g);
    if (k <= 0) return false;
    const double u = rawParam(g, X), eps = TRIM_TOL / k;
    if (g.type == EntityType::Line) return u >= -eps && u <= 1 + eps;
    return u <= g.alpha + eps || u >= 2 * PI - eps;
}

double carrierDistance(const Geo& g, const Point2& Q) {
    if (g.isSpline()) return g.splDistance(Q);
    if (g.type == EntityType::Line) {
        return geom2::distToLine(Q, g.a, g.b);
    }
    if (g.ellipse()) return std::abs(g.sampson(Q));
    return std::abs((Q - g.c).norm() - g.r);
}

double curvatureRadius(const Geo& g) {
    if (g.type == EntityType::Line) return 0.0;
    if (g.isSpline()) return g.len;
    if (g.ellipse()) return std::max(g.rx, g.ry) * std::max(g.rx, g.ry) / std::min(g.rx, g.ry);
    return g.r;
}

std::vector<Point2> lineEllipse(const Geo& l, const Geo& e) {
    const Point2 dv = l.b - l.a;
    if (dv.norm() == 0) return {};
    const Point2 u = e.u(), v = perp(u), w = l.a - e.c;
    const double ps = w.dot(u) / e.rx, pt = w.dot(v) / e.ry, ds = dv.dot(u) / e.rx, dt = dv.dot(v) / e.ry;
    const double A = ds * ds + dt * dt, B = 2 * (ps * ds + pt * dt), C = ps * ps + pt * pt - 1;
    const double disc = B * B - 4 * A * C;
    if (disc <= 0) {
        const Point2 X = l.a + (-B / (2 * A)) * dv;
        if (std::abs(e.sampson(X)) <= TRIM_TOL) return {X};
        return {};
    }
    const double q = std::sqrt(disc);
    const Point2 X1 = l.a + ((-B - q) / (2 * A)) * dv, X2 = l.a + ((-B + q) / (2 * A)) * dv;
    if ((X1 - X2).norm() <= TRIM_TOL) return {(X1 + X2) / 2};
    return {X1, X2};
}

std::vector<Point2> conicEllipse(const Geo& k, const Geo& e) {
    auto at = [&](double tau) {
        const double t = 2 * PI * tau;
        return k.ellipse() ? k.at(t) : Point2(k.c + k.r * Point2(std::cos(t), std::sin(t)));
    };
    std::vector<Point2> out;
    for (double tau : contactTaus([&](double tau) { return e.sampson(at(tau)); }, TRIM_TOL)) {
        const Point2 X = at(tau);
        if (std::none_of(out.begin(), out.end(), [&](const Point2& o) { return (o - X).norm() <= TRIM_TOL; })) out.push_back(X);
    }
    return out;
}

std::vector<Point2> lineLine(const Geo& k, const Geo& m) {
    const auto X = geom2::lineLine(k.a, k.b - k.a, m.a, m.b - m.a, 0.0);
    return X ? std::vector<Point2>{*X} : std::vector<Point2>{};
}

std::vector<Point2> lineCircle(const Geo& l, const Point2& c, double R) {
    const Point2 dv = l.b - l.a;
    if (dv.norm() == 0) return {};
    return geom2::lineCircle(l.a, dv.normalized(), c, R, TRIM_TOL);
}

std::function<double(const Point2&)> implicitOf(const Geo& g) {
    if (g.type == EntityType::Line) {
        const Point2 d = (g.b - g.a).normalized();
        return [d, a = g.a](const Point2& X) { return cross2(d, X - a); };
    }
    if (g.ellipse()) return [g](const Point2& X) { return g.sampson(X); };
    return [c = g.c, r = g.r](const Point2& X) { return (X - c).norm() - r; };
}

std::vector<Point2> carrierIntersections(const Geo& k, const Geo& m) {
    if (k.isSpline() || m.isSpline()) {
        std::vector<Point2> out;
        if (k.isSpline() && m.isSpline()) {
            for (const auto& st : spline::intersections(*k.sp, *m.sp, TRIM_TOL)) out.push_back(spline::eval(*k.sp, st.first));
            return out;
        }
        const Geo& S = k.isSpline() ? k : m;
        const Geo& K = k.isSpline() ? m : k;
        for (double t : spline::roots(*S.sp, implicitOf(K), TRIM_TOL)) out.push_back(spline::eval(*S.sp, t));
        return out;
    }
    const bool kl = k.type == EntityType::Line, ml = m.type == EntityType::Line;
    if (m.ellipse()) return kl ? lineEllipse(k, m) : conicEllipse(k, m);
    if (k.ellipse()) return ml ? lineEllipse(m, k) : conicEllipse(m, k);
    if (kl && ml) return lineLine(k, m);
    if (kl) return lineCircle(k, m.c, m.r);
    if (ml) return lineCircle(m, k.c, k.r);
    return geom2::circleCircle(k.c, k.r, m.c, m.r, TRIM_TOL);
}

double paramDistance(const Geo& g, double u, double v) {
    double d = std::abs(u - v);
    if (g.closed()) d = std::min(d, (g.isSpline() ? 1.0 : 2 * PI) - d);
    return d * scale(g);
}

std::vector<Cut> cutsOf(const SketchData& s, const Entity& ce, const Geo& g) {
    std::vector<const Entity*> others;
    for (const auto& e : s.entities)
        if (e.id != ce.id && (curveKinds(SketchOp::TrimCutter).entities.count(e.type) || e.type == EntityType::Projected))
            others.push_back(&e);
    std::sort(others.begin(), others.end(), [](const Entity* a, const Entity* b) { return compareIds(a->id, b->id) < 0; });
    const double k = scale(g);
    std::vector<Cut> cuts;
    for (const Entity* ke : others) {
        const auto kg = ke->type == EntityType::Projected ? projectedGeo(s, *ke) : geoOf(s, *ke);
        if (!kg) continue;
        std::vector<Point2> cand = carrierIntersections(g, *kg);
        for (const Point2& q : {kg->a, kg->b})
            if (!kg->closed() && carrierDistance(g, q) <= TRIM_TOL) {
                const double r = std::max(curvatureRadius(g), curvatureRadius(*kg));
                const double tol = r > 0 ? 2 * std::sqrt(2 * r * TRIM_TOL) : TRIM_TOL;
                std::erase_if(cand, [&](const Point2& x) { return (x - q).norm() <= tol; });
                cand.push_back(q);
            }
        for (const Point2& X : cand) {
            if (!onExtent(g, X) || !onExtent(*kg, X)) continue;
            Cut c;
            c.point = X;
            c.cutter = ke->id;
            std::optional<std::string> best;
            if (!kg->closed())
                for (const auto& [pid, pos] : {std::pair{kg->pa, kg->a}, std::pair{kg->pb, kg->b}})
                    if (!pid.empty() && (pos - X).norm() <= TRIM_TOL && (!best || compareIds(pid, *best) < 0)) best = pid;
            c.cutterPoint = best;
            double u = rawParam(g, X);
            if (g.type == EntityType::Line || (g.isSpline() && !g.closed())) {
                u = std::clamp(u, 0.0, 1.0);
            } else if ((g.type == EntityType::Arc || g.type == EntityType::EllipseArc) && u > g.alpha) {
                u = (u >= 2 * PI - TRIM_TOL / std::max(k, TRIM_TOL)) ? 0.0 : g.alpha;
            }
            c.param = u;
            if (!g.closed()) {
                const double end = g.type == EntityType::Line || g.isSpline() ? 1.0 : g.alpha;
                if (u * k <= TRIM_TOL || (end - u) * k <= TRIM_TOL) continue;
            }
            auto same = std::find_if(cuts.begin(), cuts.end(), [&](const Cut& o) { return paramDistance(g, o.param, c.param) <= TRIM_TOL; });
            if (same == cuts.end()) cuts.push_back(c);
            else if (!same->cutterPoint && c.cutterPoint) *same = c;
        }
    }
    std::sort(cuts.begin(), cuts.end(), [](const Cut& a, const Cut& b) { return a.param < b.param; });
    return cuts;
}

}

std::vector<Point2> curveIntersections(const SketchData& s, const std::string& a, const std::string& b) {
    if (a == b) return {};
    auto geo = [&](const std::string& id) -> std::optional<Geo> {
        const Entity* e = s.findEntity(id);
        if (!e) return std::nullopt;
        if (e->type == EntityType::Projected) return projectedGeo(s, *e);
        if (!curveKinds(SketchOp::TrimCutter).entities.count(e->type)) return std::nullopt;
        return geoOf(s, *e);
    };
    const auto ga = geo(a), gb = geo(b);
    if (!ga || !gb) return {};
    std::vector<Point2> out;
    for (const Point2& X : carrierIntersections(*ga, *gb))
        if (onExtent(*ga, X) && onExtent(*gb, X) &&
            std::none_of(out.begin(), out.end(), [&](const Point2& o) { return (o - X).norm() <= TRIM_TOL; }))
            out.push_back(X);
    return out;
}

const char* trimActionName(TrimPlan::Action a) {
    switch (a) {
        case TrimPlan::Action::Delete: return "delete";
        case TrimPlan::Action::TrimStart: return "trimStart";
        case TrimPlan::Action::TrimEnd: return "trimEnd";
        case TrimPlan::Action::Split: return "split";
        case TrimPlan::Action::CircleToArc: return "circleToArc";
        case TrimPlan::Action::EllipseToArc: return "ellipseToArc";
        case TrimPlan::Action::PeriodicToOpen: return "periodicToOpen";
    }
    return "";
}

Result<TrimPlan> trimPlan(const SketchData& s, const std::string& curve, const Point2& pick) {
    const Entity* ce = s.findEntity(curve);
    if (ce && isFormulaCurve(*ce)) return Error("SKETCH_FORMULA_CURVE").withObject(curve);
    const auto g = ce ? geoOf(s, *ce) : std::nullopt;
    if (!g) return Error("SKETCH_BAD_REFS").withObject(curve).with("detail", std::string("trim"));
    const std::vector<Cut> cuts = cutsOf(s, *ce, *g);
    TrimPlan plan;
    plan.curve = curve;
    double u = rawParam(*g, pick);
    if (g->type == EntityType::Line || g->isSpline()) u = std::clamp(u, 0.0, 1.0);
    else if ((g->type == EntityType::Arc || g->type == EntityType::EllipseArc) && u > g->alpha)
        u = (u - g->alpha < 2 * PI - u) ? g->alpha : 0.0;
    auto ellipsePiece = [&](TrimPiece::Kind kind) {
        plan.removed.kind = kind;
        plan.removed.center = g->c;
        plan.removed.rx = g->rx, plan.removed.ry = g->ry, plan.removed.angle = g->ang;
    };
    auto splinePiece = [&](double u0, double u1) {
        const spline::Flat& f = *g->sp;
        if (f.periodic && u1 <= u0) u1 += 1.0;
        plan.removed.kind = TrimPiece::Kind::Spline;
        plan.removed.curve = spline::compress(spline::segment(f, f.a + u0 * f.period(), f.a + u1 * f.period()));
    };
    if (g->isSpline() && g->closed()) {
        if (cuts.size() < 2) {
            plan.action = TrimPlan::Action::Delete;
            plan.removed.kind = TrimPiece::Kind::Spline;
            plan.removed.curve = splineCurve(*ce, {}, &s);
            return plan;
        }
        const Cut* lo = nullptr;
        const Cut* hi = nullptr;
        for (const auto& c : cuts) {
            if (c.param <= u) lo = &c;
            if (c.param > u && !hi) hi = &c;
        }
        if (!lo) lo = &cuts.back();
        if (!hi) hi = &cuts.front();
        plan.action = TrimPlan::Action::PeriodicToOpen;
        plan.lo = *lo;
        plan.hi = *hi;
        splinePiece(lo->param, hi->param);
        return plan;
    }
    if (g->closed()) {
        const bool el = g->type == EntityType::Ellipse;
        if (cuts.size() < 2) {
            plan.action = TrimPlan::Action::Delete;
            if (el) {
                ellipsePiece(TrimPiece::Kind::Ellipse);
                return plan;
            }
            plan.removed.kind = TrimPiece::Kind::Circle;
            plan.removed.center = g->c;
            plan.removed.r = g->r;
            return plan;
        }
        const Cut* lo = nullptr;
        const Cut* hi = nullptr;
        for (const auto& c : cuts) {
            if (c.param <= u) lo = &c;
            if (c.param > u && !hi) hi = &c;
        }
        if (!lo) lo = &cuts.back();
        if (!hi) hi = &cuts.front();
        plan.action = el ? TrimPlan::Action::EllipseToArc : TrimPlan::Action::CircleToArc;
        plan.lo = *lo;
        plan.hi = *hi;
        if (el) ellipsePiece(TrimPiece::Kind::EllipseArc);
        else plan.removed.kind = TrimPiece::Kind::Arc;
        plan.removed.center = g->c;
        plan.removed.start = lo->point;
        plan.removed.end = hi->point;
        return plan;
    }
    for (const auto& c : cuts) {
        if (c.param <= u) plan.lo = c;
        if (c.param > u && !plan.hi) plan.hi = c;
    }
    if (!plan.lo && !plan.hi) plan.action = TrimPlan::Action::Delete;
    else if (!plan.lo) plan.action = TrimPlan::Action::TrimStart;
    else if (!plan.hi) plan.action = TrimPlan::Action::TrimEnd;
    else plan.action = TrimPlan::Action::Split;
    const Point2 from = plan.lo ? plan.lo->point : g->a, to = plan.hi ? plan.hi->point : g->b;
    if (g->type == EntityType::Line) {
        plan.removed.kind = TrimPiece::Kind::Line;
        plan.removed.a = from;
        plan.removed.b = to;
    } else if (g->isSpline()) {
        splinePiece(plan.lo ? plan.lo->param : 0.0, plan.hi ? plan.hi->param : 1.0);
    } else {
        if (g->type == EntityType::EllipseArc) ellipsePiece(TrimPiece::Kind::EllipseArc);
        else plan.removed.kind = TrimPiece::Kind::Arc;
        plan.removed.center = g->c;
        plan.removed.start = from;
        plan.removed.end = to;
    }
    return plan;
}

Result<TrimOutcome> trim(const SketchData& s, const std::string& curve, const Point2& pick,
                         const std::function<std::string(bool entity)>& allocate) {
    auto planR = trimPlan(s, curve, pick);
    if (!planR) return planR.error();
    const TrimPlan& plan = *planR;
    TrimOutcome out;
    out.sketch = s;
    SketchData& d = out.sketch;
    std::set<std::string> removed;
    auto removeIf = [&](const auto& pred) {
        std::erase_if(d.constraints, [&](const Constraint& c) {
            const bool r = pred(c);
            if (r) removed.insert(c.id);
            return r;
        });
    };
    auto entity = [&](const std::string& id) -> Entity* {
        for (auto& e : d.entities)
            if (e.id == id) return &e;
        return nullptr;
    };
    const Entity orig = *s.findEntity(curve);
    const bool isLine = orig.type == EntityType::Line;
    ConstraintTransfer transfer;
    auto movedPoint = [&](const std::string& y) { transfer.points[y] = ""; };
    auto changedExtent = [&] {
        ExtentChange ch;
        ch.type = orig.type;
        ch.closedToArc = orig.type == EntityType::Circle || orig.type == EntityType::Ellipse;
        transfer.curves[curve] = ch;
    };
    auto applyTransfer = [&] {
        for (const auto& id : transferConstraints(d, transfer)) removed.insert(id);
    };
    std::vector<Constraint> added;
    auto constraint = [&](const std::string& type, std::vector<std::string> refs) {
        Constraint c;
        c.type = type;
        c.refs = std::move(refs);
        added.push_back(std::move(c));
    };
    auto attach = [&](const std::string& y, const Cut& cut) {
        if (cut.cutterPoint) {
            constraint("coincident", {y, *cut.cutterPoint});
            const std::string p = *cut.cutterPoint;
            removeIf([&](const Constraint& c) { return c.type == "pointOnObject" && c.refs.size() == 2 && c.refs[0] == p && c.refs[1] == curve; });
        } else {
            constraint("pointOnObject", {y, cut.cutter});
        }
    };
    auto newPoint = [&](const Point2& p) {
        Entity e;
        e.id = allocate(true);
        e.type = EntityType::Point;
        e.x = p.x(), e.y = p.y();
        out.created.push_back(e.id);
        return e;
    };
    auto finish = [&]() -> TrimOutcome {
        applyTransfer();
        for (auto& c : added) {
            c.id = allocate(false);
            out.created.push_back(c.id);
            d.constraints.push_back(std::move(c));
        }
        out.removedConstraints.assign(removed.begin(), removed.end());
        std::sort(out.removedConstraints.begin(), out.removedConstraints.end(),
                  [](const std::string& a, const std::string& b) { return compareIds(a, b) < 0; });
        return out;
    };
    if (isSplineType(orig.type) && plan.action != TrimPlan::Action::Delete) {
        const spline::Flat F = spline::expand(splineCurve(orig, {}, &s));
        auto T = [&](double u) { return F.a + u * (F.b - F.a); };
        changedExtent();
        std::vector<std::string> reuse;
        size_t next = 0;
        std::vector<Entity> created;
        auto assign = [&](const spline::Flat& piece, const std::string* first, const std::string* last) {
            std::vector<std::string> ids;
            const size_t m = piece.P.size();
            for (size_t i = 0; i < m; ++i) {
                const Point2& q = piece.P[i];
                const std::string* keep = i == 0 ? first : i + 1 == m ? last : nullptr;
                std::string id;
                if (keep) {
                    id = *keep;
                } else if (next < reuse.size()) {
                    id = reuse[next++];
                    movedPoint(id);
                } else {
                    Entity e = newPoint(q);
                    id = e.id;
                    created.push_back(e);
                }
                if (Entity* pe = entity(id)) pe->x = q.x(), pe->y = q.y();
                ids.push_back(id);
            }
            return ids;
        };
        auto shape = [&](Entity& e, const spline::Flat& piece, const std::vector<std::string>& ids) {
            const spline::Curve c = spline::compress(piece);
            e.poles = ids;
            e.weights = c.weights;
            e.periodic = false;
            if (e.type == EntityType::BSpline) e.degree = c.degree, e.knots = c.knots, e.mults = c.mults;
        };
        const auto& P = orig.poles;
        std::vector<std::pair<std::string, const Cut*>> attachments;
        std::optional<Entity> C2;
        switch (plan.action) {
            case TrimPlan::Action::TrimStart: {
                reuse.assign(P.begin(), P.end() - 1);
                const spline::Flat piece = spline::segment(F, T(plan.hi->param), F.b);
                const auto ids = assign(piece, nullptr, &P.back());
                shape(*entity(curve), piece, ids);
                attachments.push_back({ids.front(), &*plan.hi});
                break;
            }
            case TrimPlan::Action::TrimEnd: {
                reuse.assign(P.begin() + 1, P.end());
                const spline::Flat piece = spline::segment(F, F.a, T(plan.lo->param));
                const auto ids = assign(piece, &P.front(), nullptr);
                shape(*entity(curve), piece, ids);
                attachments.push_back({ids.back(), &*plan.lo});
                break;
            }
            case TrimPlan::Action::Split: {
                reuse.assign(P.begin() + 1, P.end() - 1);
                const spline::Flat p1 = spline::segment(F, F.a, T(plan.lo->param));
                const spline::Flat p2 = spline::segment(F, T(plan.hi->param), F.b);
                const auto ids1 = assign(p1, &P.front(), nullptr);
                const auto ids2 = assign(p2, nullptr, &P.back());
                shape(*entity(curve), p1, ids1);
                C2 = Entity{};
                C2->id = allocate(true);
                out.created.push_back(C2->id);
                C2->type = orig.type;
                C2->construction = orig.construction;
                shape(*C2, p2, ids2);
                attachments.push_back({ids1.back(), &*plan.lo});
                attachments.push_back({ids2.front(), &*plan.hi});
                break;
            }
            default: {
                reuse.assign(P.begin(), P.end());
                double t0 = T(plan.hi->param), t1 = T(plan.lo->param);
                if (t1 <= t0) t1 += F.period();
                const spline::Flat piece = spline::segment(F, t0, t1);
                const auto ids = assign(piece, nullptr, nullptr);
                Entity& ce = *entity(curve);
                ce.type = EntityType::BSpline;
                shape(ce, piece, ids);
                attachments.push_back({ids.front(), &*plan.hi});
                attachments.push_back({ids.back(), &*plan.lo});
                break;
            }
        }
        const std::set<std::string> gone(reuse.begin() + static_cast<long>(next), reuse.end());
        for (const auto& id : removeEntitiesWithConstraints(d, gone)) removed.insert(id);
        for (auto& e : created) d.entities.push_back(e);
        if (C2) d.entities.push_back(*C2);
        for (const auto& [y, cut] : attachments) attach(y, *cut);
        return finish();
    }
    switch (plan.action) {
        case TrimPlan::Action::Delete: {
            std::set<std::string> gone{curve};
            for (const auto& id : {orig.p1, orig.p2, orig.center, orig.start, orig.end})
                if (!id.empty()) gone.insert(id);
            for (const auto& id : orig.poles) gone.insert(id);
            for (const auto& id : removeEntitiesWithConstraints(d, gone)) removed.insert(id);
            break;
        }
        case TrimPlan::Action::TrimStart:
        case TrimPlan::Action::TrimEnd: {
            const bool atStart = plan.action == TrimPlan::Action::TrimStart;
            const std::string y = isLine ? (atStart ? orig.p1 : orig.p2) : (atStart ? orig.start : orig.end);
            const Cut& cut = atStart ? *plan.hi : *plan.lo;
            movedPoint(y);
            Entity* pe = entity(y);
            pe->x = cut.point.x(), pe->y = cut.point.y();
            changedExtent();
            attach(y, cut);
            break;
        }
        case TrimPlan::Action::Split: {
            changedExtent();
            Entity E = newPoint(plan.lo->point);
            Entity S = newPoint(plan.hi->point);
            std::optional<Entity> Z;
            if (!isLine) Z = newPoint(pointOf(s, orig.center));
            Entity C2;
            C2.id = allocate(true);
            out.created.push_back(C2.id);
            C2.type = orig.type;
            C2.construction = orig.construction;
            if (orig.type == EntityType::EllipseArc) C2.rx = orig.rx, C2.ry = orig.ry, C2.angle = orig.angle;
            if (isLine) {
                C2.p1 = S.id, C2.p2 = orig.p2;
                entity(curve)->p2 = E.id;
            } else {
                C2.center = Z->id, C2.start = S.id, C2.end = orig.end;
                entity(curve)->end = E.id;
            }
            d.entities.push_back(E);
            d.entities.push_back(S);
            if (Z) d.entities.push_back(*Z);
            d.entities.push_back(C2);
            attach(E.id, *plan.lo);
            attach(S.id, *plan.hi);
            if (isLine) {
                constraint("parallel", {curve, C2.id});
                constraint("pointOnObject", {S.id, curve});
            } else {
                constraint("coincident", {Z->id, orig.center});
                constraint("equal", {curve, C2.id});
            }
            break;
        }
        case TrimPlan::Action::CircleToArc:
        case TrimPlan::Action::EllipseToArc: {
            changedExtent();
            Entity A = newPoint(plan.hi->point);
            Entity B = newPoint(plan.lo->point);
            Entity* ce = entity(curve);
            ce->type = plan.action == TrimPlan::Action::EllipseToArc ? EntityType::EllipseArc : EntityType::Arc;
            ce->start = A.id;
            ce->end = B.id;
            ce->r = 0;
            d.entities.push_back(A);
            d.entities.push_back(B);
            attach(A.id, *plan.hi);
            attach(B.id, *plan.lo);
            break;
        }
    }
    return finish();
}

namespace {

std::optional<Geo> geoOfProjection(const Projection& p) {
    Geo g;
    switch (p.kind) {
        case Projection::Kind::Line:
            g.type = EntityType::Line, g.a = Point2(p.x1, p.y1), g.b = Point2(p.x2, p.y2);
            return g;
        case Projection::Kind::Circle:
            g.type = EntityType::Circle, g.c = Point2(p.cx, p.cy), g.r = p.r;
            return g;
        case Projection::Kind::Arc:
            g.type = EntityType::Arc, g.c = Point2(p.cx, p.cy), g.a = Point2(p.sx, p.sy), g.b = Point2(p.ex, p.ey);
            g.r = (g.a - g.c).norm();
            g.alpha = ccwAngle(g.a - g.c, g.b - g.c);
            if (g.alpha == 0) g.alpha = 2 * PI;
            return g;
        default: return std::nullopt;
    }
}

struct ExtendCandidate {
    double dist = 0;
    Point2 X = Point2::Zero();
    std::string target;
    bool implicit = false;
    std::optional<std::string> targetPoint;
};

std::optional<double> beyond(const Geo& g, const Point2& X, bool atEnd) {
    const double k = scale(g);
    if (k <= 0) return std::nullopt;
    const double u = rawParam(g, X);
    double d = 0;
    if (g.type == EntityType::Line) {
        d = atEnd ? (u - 1) * k : -u * k;
    } else {
        if (u <= g.alpha) return std::nullopt;
        d = (atEnd ? u - g.alpha : 2 * PI - u) * k;
        if ((X - (atEnd ? g.a : g.b)).norm() <= TRIM_TOL) return std::nullopt;
    }
    if (d <= TRIM_TOL) return std::nullopt;
    return d;
}

std::optional<ExtendCandidate> nearestTarget(const SketchData& s, const Entity& ce, const Geo& g, bool atEnd,
                                             const std::vector<ExtendTarget>& implicit) {
    std::optional<ExtendCandidate> best;
    auto consider = [&](const Geo& kg, const std::string& id, bool imp) {
        for (const Point2& X : carrierIntersections(g, kg)) {
            if (!onExtent(kg, X)) continue;
            const auto d = beyond(g, X, atEnd);
            if (!d) continue;
            if (best) {
                const bool tie = std::abs(*d - best->dist) <= TRIM_TOL;
                const bool better = *d < best->dist - TRIM_TOL ||
                                    (tie && (imp != best->implicit ? !imp : imp ? id < best->target : compareIds(id, best->target) < 0));
                if (!better) continue;
            }
            ExtendCandidate c;
            c.dist = *d, c.X = X, c.target = id, c.implicit = imp;
            if (!kg.closed())
                for (const auto& [pid, pos] : {std::pair{kg.pa, kg.a}, std::pair{kg.pb, kg.b}})
                    if (!pid.empty() && (pos - X).norm() <= TRIM_TOL && (!c.targetPoint || compareIds(pid, *c.targetPoint) < 0))
                        c.targetPoint = pid;
            best = c;
        }
    };
    std::set<std::string> sources;
    for (const auto& e : s.entities) {
        if (e.id == ce.id) continue;
        if (e.type == EntityType::Projected) {
            sources.insert(e.source);
            if (const auto kg = projectedGeo(s, e)) consider(*kg, e.id, false);
        } else if (curveKinds(SketchOp::TrimCutter).entities.count(e.type)) {
            if (const auto kg = geoOf(s, e)) consider(*kg, e.id, false);
        }
    }
    for (const auto& t : implicit)
        if (!sources.count(t.source))
            if (const auto kg = geoOfProjection(t.geometry)) consider(*kg, t.source, true);
    return best;
}

}

Result<ExtendPlan> extendPlan(const SketchData& s, const std::string& curve, const std::optional<Point2>& pick,
                              const std::vector<ExtendTarget>& implicit) {
    const Entity* ce = s.findEntity(curve);
    if (!ce) return Error("SKETCH_BAD_REFS").withObject(curve).with("detail", std::string("extend"));
    if (isFormulaCurve(*ce)) return Error("SKETCH_FORMULA_CURVE").withObject(curve);
    if (ce->type == EntityType::Projected) return Error("SKETCH_EXTEND_PROJECTION").withObject(curve);
    if (ce->type == EntityType::Circle || ce->type == EntityType::Ellipse || (isSplineType(ce->type) && ce->periodic))
        return Error("SKETCH_EXTEND_CLOSED").withObject(curve);
    if (isSplineType(ce->type)) return Error("SKETCH_EXTEND_SPLINE").withObject(curve);
    if (ce->type != EntityType::Line && ce->type != EntityType::Arc && ce->type != EntityType::EllipseArc)
        return Error("SKETCH_BAD_REFS").withObject(curve).with("detail", std::string("extend"));
    const auto g = geoOf(s, *ce);
    if (!g) return Error("SKETCH_BAD_REFS").withObject(curve).with("detail", std::string("extend"));
    std::vector<bool> ends{true, false};
    if (pick) {
        const double u = rawParam(*g, *pick);
        bool atEnd = true;
        if (g->type == EntityType::Line) atEnd = u >= 0.5;
        else if (u <= g->alpha) atEnd = u >= g->alpha / 2;
        else atEnd = u - g->alpha < 2 * PI - u;
        ends = {atEnd};
    }
    std::optional<ExtendCandidate> best;
    bool bestEnd = true;
    for (bool atEnd : ends)
        if (const auto c = nearestTarget(s, *ce, *g, atEnd, implicit); c && (!best || c->dist < best->dist - TRIM_TOL)) {
            best = c;
            bestEnd = atEnd;
        }
    if (!best) return Error("SKETCH_EXTEND_NO_TARGET").withObject(curve);
    ExtendPlan plan;
    plan.curve = curve;
    plan.atEnd = bestEnd;
    const bool line = g->type == EntityType::Line;
    plan.point = line ? (bestEnd ? ce->p2 : ce->p1) : (bestEnd ? ce->end : ce->start);
    plan.from = bestEnd ? g->b : g->a;
    plan.to = best->X;
    plan.target = best->target;
    plan.implicit = best->implicit;
    plan.targetPoint = best->targetPoint;
    plan.length = best->dist;
    if (line) {
        plan.added.kind = TrimPiece::Kind::Line;
        plan.added.a = plan.from, plan.added.b = plan.to;
    } else {
        plan.added.kind = g->type == EntityType::EllipseArc ? TrimPiece::Kind::EllipseArc : TrimPiece::Kind::Arc;
        plan.added.center = g->c;
        plan.added.rx = g->rx, plan.added.ry = g->ry, plan.added.angle = g->ang;
        plan.added.start = bestEnd ? plan.from : plan.to;
        plan.added.end = bestEnd ? plan.to : plan.from;
    }
    return plan;
}

Result<ExtendOutcome> extend(const SketchData& s, const std::vector<ExtendPick>& picks, const std::vector<ExtendTarget>& implicit,
                             const std::function<std::string(bool entity)>& allocate) {
    ExtendOutcome out;
    out.sketch = s;
    SketchData& d = out.sketch;
    std::optional<Error> first;
    std::set<std::string> removed;
    for (const auto& p : picks) {
        if (std::find(out.extended.begin(), out.extended.end(), p.curve) != out.extended.end()) continue;
        auto plan = extendPlan(d, p.curve, p.pick, implicit);
        if (!plan) {
            if (!first) first = plan.error();
            out.skipped.push_back({p.curve, plan.error()});
            continue;
        }
        std::string target = plan->target;
        if (plan->implicit) {
            Entity e;
            e.id = allocate(true);
            e.type = EntityType::Projected;
            e.source = plan->target;
            e.construction = true;
            for (const auto& t : implicit)
                if (t.source == plan->target) d.projections[e.id] = t.geometry;
            out.created.push_back(e.id);
            target = e.id;
            d.entities.push_back(std::move(e));
        }
        for (auto& e : d.entities)
            if (e.id == plan->point) e.x = plan->to.x(), e.y = plan->to.y();
        ConstraintTransfer tr;
        ExtentChange ch;
        ch.type = d.findEntity(p.curve)->type;
        tr.curves[p.curve] = ch;
        for (const auto& id : transferConstraints(d, tr)) removed.insert(id);
        Constraint c;
        c.id = allocate(false);
        c.type = plan->targetPoint ? "coincident" : "pointOnObject";
        c.refs = {plan->point, plan->targetPoint ? *plan->targetPoint : target};
        out.created.push_back(c.id);
        d.constraints.push_back(std::move(c));
        out.extended.push_back(p.curve);
    }
    if (out.extended.empty()) return first ? *first : Error("SKETCH_EXTEND_NO_TARGET");
    out.removedConstraints.assign(removed.begin(), removed.end());
    std::sort(out.removedConstraints.begin(), out.removedConstraints.end(),
              [](const std::string& a, const std::string& b) { return compareIds(a, b) < 0; });
    return out;
}

std::vector<Point2> cutPoints(const SketchData& s, const std::string& curve) {
    const Entity* ce = s.findEntity(curve);
    if (!ce || !curveKinds(SketchOp::TrimTarget).entities.count(ce->type)) return {};
    const auto g = geoOf(s, *ce);
    if (!g) return {};
    std::vector<Point2> out;
    for (const auto& c : cutsOf(s, *ce, *g)) out.push_back(c.point);
    return out;
}

namespace {

double splitParam(const Geo& g, const Point2& X) {
    if (g.isSpline()) {
        double u = g.splParam(X);
        return g.closed() ? u - std::floor(u) : std::clamp(u, 0.0, 1.0);
    }
    if (g.type == EntityType::Line) return std::clamp(rawParam(g, X), 0.0, 1.0);
    return rawParam(g, X);
}

Point2 pointAt(const Geo& g, double u) {
    switch (g.type) {
        case EntityType::Line: return g.a + u * (g.b - g.a);
        case EntityType::Arc: {
            const double a0 = angle2pi(g.a - g.c) + u;
            return g.c + g.r * Point2(std::cos(a0), std::sin(a0));
        }
        case EntityType::Circle: return g.c + g.r * Point2(std::cos(u), std::sin(u));
        case EntityType::Ellipse: return g.at(u);
        case EntityType::EllipseArc: return g.at(g.t0 + u);
        default: return spline::eval(*g.sp, g.sp->a + u * g.sp->period());
    }
}

std::optional<Point2> constraintPlace(const SketchData& s, const Constraint& c, const std::string& curve, const Geo& g) {
    if (c.type == "pointOnObject" && c.refs.size() == 2 && c.refs[1] == curve) return pointPos(s, c.refs[0]);
    if (c.type != "tangent" || c.refs.size() != 2 || g.isSpline() || g.ellipse()) return std::nullopt;
    const std::string& other = c.refs[0] == curve ? c.refs[1] : c.refs[0];
    const Entity* oe = s.findEntity(other);
    if (!oe) return std::nullopt;
    const auto og = oe->type == EntityType::Projected ? projectedGeo(s, *oe) : geoOf(s, *oe);
    if (!og || og->isSpline() || og->ellipse()) return std::nullopt;
    const bool ol = og->type == EntityType::Line;
    if (g.type == EntityType::Line) {
        if (ol) return std::nullopt;
        const Point2 d = (g.b - g.a).normalized();
        return g.a + (og->c - g.a).dot(d) * d;
    }
    if (ol) {
        const Point2 d = (og->b - og->a).normalized();
        const Point2 foot = og->a + (g.c - og->a).dot(d) * d;
        const Point2 n = foot - g.c;
        if (n.norm() <= TRIM_TOL) return std::nullopt;
        return g.c + g.r * n.normalized();
    }
    const Point2 n = og->c - g.c;
    if (n.norm() <= TRIM_TOL) return std::nullopt;
    const Point2 p1 = g.c + g.r * n.normalized(), p2 = g.c - g.r * n.normalized();
    return std::abs((p1 - og->c).norm() - og->r) <= std::abs((p2 - og->c).norm() - og->r) ? p1 : p2;
}

}

Result<SplitOutcome> split(const SketchData& s, const std::string& curve, const std::vector<Point2>& at,
                           const std::function<std::string(bool entity)>& allocate) {
    const Entity* ce = s.findEntity(curve);
    if (ce && isFormulaCurve(*ce)) return Error("SKETCH_FORMULA_CURVE").withObject(curve);
    if (!ce || !curveKinds(SketchOp::TrimTarget).entities.count(ce->type))
        return Error("SKETCH_BAD_REFS").withObject(curve).with("detail", std::string("split"));
    const auto gOpt = geoOf(s, *ce);
    if (!gOpt) return Error("SKETCH_BAD_REFS").withObject(curve).with("detail", std::string("split"));
    const Geo& g = *gOpt;
    const Entity orig = *ce;
    const bool closed = g.closed();
    const double k = scale(g), end = g.type == EntityType::Line || g.isSpline() ? 1.0 : (closed ? 2 * PI : g.alpha);
    std::vector<double> us;
    for (const Point2& X : at) {
        const double u = splitParam(g, X);
        if (!closed && (u > end || u * k <= TRIM_TOL || (end - u) * k <= TRIM_TOL)) continue;
        if (std::any_of(us.begin(), us.end(), [&](double o) { return paramDistance(g, o, u) <= TRIM_TOL; })) continue;
        us.push_back(u);
    }
    std::sort(us.begin(), us.end());
    if (closed && us.size() < 2) return Error("SKETCH_SPLIT_CLOSED").withObject(curve);
    if (us.empty()) return Error("SKETCH_SPLIT_NO_POINT").withObject(curve);
    std::vector<std::pair<double, double>> parts;
    if (closed) {
        for (size_t i = 0; i < us.size(); ++i) parts.push_back({us[i], i + 1 < us.size() ? us[i + 1] : us[0] + end});
    } else {
        double lo = 0;
        for (double u : us) parts.push_back({lo, u}), lo = u;
        parts.push_back({lo, end});
    }
    SplitOutcome out;
    out.sketch = s;
    SketchData& d = out.sketch;
    auto entity = [&](const std::string& id) -> Entity* {
        for (auto& e : d.entities)
            if (e.id == id) return &e;
        return nullptr;
    };
    std::set<std::string> removed;
    {
        ConstraintTransfer tr;
        ExtentChange ch;
        ch.type = orig.type;
        ch.closedToArc = orig.type == EntityType::Circle || orig.type == EntityType::Ellipse;
        tr.curves[curve] = ch;
        for (const auto& id : transferConstraints(d, tr)) removed.insert(id);
    }
    std::vector<Entity> newEntities;
    std::vector<Constraint> added;
    auto constraint = [&](const std::string& type, std::vector<std::string> refs) {
        Constraint c;
        c.type = type;
        c.refs = std::move(refs);
        added.push_back(std::move(c));
    };
    auto newPoint = [&](const Point2& p) {
        Entity e;
        e.id = allocate(true);
        e.type = EntityType::Point;
        e.x = p.x(), e.y = p.y();
        out.created.push_back(e.id);
        newEntities.push_back(e);
        return e.id;
    };
    auto newCurve = [&](EntityType type) {
        Entity e;
        e.id = allocate(true);
        e.type = type;
        e.construction = orig.construction;
        out.created.push_back(e.id);
        return e;
    };
    std::vector<Entity> curves;
    if (g.isSpline()) {
        const spline::Flat& F = *g.sp;
        auto T = [&](double u) { return F.a + u * F.period(); };
        std::vector<std::string> reuse = orig.poles;
        const std::string firstPole = closed ? std::string() : orig.poles.front(), lastPole = closed ? std::string() : orig.poles.back();
        if (!closed) reuse = std::vector<std::string>(orig.poles.begin() + 1, orig.poles.end() - 1);
        size_t next = 0;
        ConstraintTransfer moved;
        std::vector<std::vector<std::string>> poleIds;
        for (size_t i = 0; i < parts.size(); ++i) {
            const spline::Flat piece = spline::segment(F, T(parts[i].first), T(parts[i].second));
            const spline::Curve c = spline::compress(piece);
            std::vector<std::string> ids;
            for (size_t j = 0; j < c.poles.size(); ++j) {
                std::string id;
                if (i == 0 && j == 0 && !firstPole.empty()) id = firstPole;
                else if (i + 1 == parts.size() && j + 1 == c.poles.size() && !lastPole.empty()) id = lastPole;
                else if (next < reuse.size()) id = reuse[next++], moved.points[id] = "";
                else id = newPoint(c.poles[j]);
                if (Entity* pe = entity(id)) pe->x = c.poles[j].x(), pe->y = c.poles[j].y();
                for (auto& ne : newEntities)
                    if (ne.id == id) ne.x = c.poles[j].x(), ne.y = c.poles[j].y();
                ids.push_back(id);
            }
            Entity* target = nullptr;
            Entity part;
            if (i == 0) {
                target = entity(curve);
            } else {
                part = newCurve(orig.type == EntityType::Bezier ? EntityType::Bezier : EntityType::BSpline);
                target = &part;
            }
            if (closed && i == 0) target->type = EntityType::BSpline;
            target->poles = ids;
            target->weights = c.weights;
            target->periodic = false;
            if (target->type == EntityType::BSpline) target->degree = c.degree, target->knots = c.knots, target->mults = c.mults;
            if (i > 0) curves.push_back(part);
            poleIds.push_back(ids);
        }
        for (const auto& id : transferConstraints(d, moved)) removed.insert(id);
        const std::set<std::string> gone(reuse.begin() + static_cast<long>(next), reuse.end());
        for (const auto& id : removeEntitiesWithConstraints(d, gone)) removed.insert(id);
        for (size_t i = 0; i + 1 < poleIds.size(); ++i) constraint("coincident", {poleIds[i].back(), poleIds[i + 1].front()});
        if (closed) constraint("coincident", {poleIds.back().back(), poleIds.front().front()});
    } else {
        const bool line = g.type == EntityType::Line;
        const EntityType partType = g.type == EntityType::Circle ? EntityType::Arc : g.type == EntityType::Ellipse ? EntityType::EllipseArc : g.type;
        const bool ell = partType == EntityType::EllipseArc;
        std::string firstStart = line ? orig.p1 : orig.start, prevEnd;
        if (closed) firstStart = newPoint(pointAt(g, parts[0].first));
        for (size_t i = 0; i < parts.size(); ++i) {
            const bool last = i + 1 == parts.size();
            std::string startId = i == 0 ? firstStart : newPoint(pointAt(g, parts[i].first));
            std::string endId;
            if (last && !closed) endId = line ? orig.p2 : orig.end;
            else endId = newPoint(pointAt(g, parts[i].second));
            if (i == 0) {
                Entity& c0 = *entity(curve);
                c0.type = partType;
                if (line) c0.p1 = startId, c0.p2 = endId;
                else c0.start = startId, c0.end = endId;
                if (closed) c0.r = 0;
            } else {
                Entity part = newCurve(partType);
                if (line) {
                    part.p1 = startId, part.p2 = endId;
                    constraint("parallel", {curve, part.id});
                } else {
                    part.start = startId, part.end = endId;
                    part.center = newPoint(g.c);
                    constraint("coincident", {part.center, orig.center});
                    if (ell) {
                        part.rx = orig.rx, part.ry = orig.ry, part.angle = orig.angle;
                        constraint("equal", {curve, part.id});
                    }
                }
                curves.push_back(part);
                if (ell) constraint("carrierJoint", {prevEnd, startId, curve});
                else constraint("coincident", {prevEnd, startId});
            }
            prevEnd = endId;
        }
        if (closed) constraint("carrierJoint", {prevEnd, firstStart, curve});
    }
    for (auto& e : newEntities) d.entities.push_back(e);
    for (auto& e : curves) d.entities.push_back(e);
    out.parts.push_back(curve);
    for (const auto& e : curves) out.parts.push_back(e.id);
    for (auto& c : d.constraints) {
        if (std::find(c.refs.begin(), c.refs.end(), curve) == c.refs.end()) continue;
        const auto place = constraintPlace(s, c, curve, g);
        if (!place) continue;
        const double u = splitParam(g, *place);
        size_t best = 0;
        double bestDist = std::numeric_limits<double>::infinity();
        for (size_t i = 0; i < parts.size(); ++i) {
            auto [a, b] = parts[i];
            double v = u;
            if (closed && v < a) v += end;
            const double dist = v >= a && v <= b ? 0.0 : std::min(paramDistance(g, u, a), paramDistance(g, u, b));
            if (dist < bestDist) bestDist = dist, best = i;
        }
        for (auto& r : c.refs)
            if (r == curve) r = out.parts[best];
    }
    for (auto& c : added) {
        c.id = allocate(false);
        out.created.push_back(c.id);
        d.constraints.push_back(std::move(c));
    }
    out.removedConstraints.assign(removed.begin(), removed.end());
    std::sort(out.removedConstraints.begin(), out.removedConstraints.end(),
              [](const std::string& a, const std::string& b) { return compareIds(a, b) < 0; });
    return out;
}

namespace {

std::string curveThrough(const SketchData& s, const Point2& X) {
    std::string best;
    for (const auto& e : s.entities) {
        if (!curveKinds(SketchOp::TrimTarget).entities.count(e.type)) continue;
        const auto g = geoOf(s, e);
        if (!g || carrierDistance(*g, X) > 10 * TRIM_TOL || !onExtent(*g, X)) continue;
        if (best.empty() || compareIds(e.id, best) < 0) best = e.id;
    }
    return best;
}

}

std::vector<PathCrossing> pathCrossings(const SketchData& s, const std::vector<Point2>& path) {
    struct Item {
        double key;
        PathCrossing c;
    };
    std::vector<Item> items;
    for (size_t i = 0; i + 1 < path.size(); ++i) {
        Geo seg;
        seg.type = EntityType::Line, seg.a = path[i], seg.b = path[i + 1];
        const double L = (seg.b - seg.a).norm();
        if (L <= TRIM_TOL) continue;
        for (const auto& e : s.entities) {
            if (!curveKinds(SketchOp::TrimTarget).entities.count(e.type)) continue;
            const auto g = geoOf(s, e);
            if (!g) continue;
            for (const Point2& X : carrierIntersections(seg, *g)) {
                if (!onExtent(seg, X) || !onExtent(*g, X)) continue;
                const double t = std::clamp(rawParam(seg, X), 0.0, 1.0);
                const double key = double(i) + t;
                if (std::any_of(items.begin(), items.end(), [&](const Item& o) { return o.c.curve == e.id && (o.c.point - X).norm() <= TRIM_TOL; }))
                    continue;
                items.push_back({key, {e.id, X}});
            }
        }
    }
    std::vector<size_t> idx(items.size());
    for (size_t i = 0; i < idx.size(); ++i) idx[i] = i;
    std::sort(idx.begin(), idx.end(), [&](size_t a, size_t b) {
        if (items[a].key != items[b].key) return items[a].key < items[b].key;
        return compareIds(items[a].c.curve, items[b].c.curve) < 0;
    });
    std::vector<PathCrossing> out;
    for (size_t i : idx) out.push_back(items[i].c);
    return out;
}

Result<TrimOutcome> trimPath(const SketchData& s, const std::vector<Point2>& path,
                             const std::function<std::string(bool entity)>& allocate) {
    const auto crossings = pathCrossings(s, path);
    TrimOutcome out;
    out.sketch = s;
    std::set<std::string> removed;
    std::vector<std::string> created;
    bool any = false;
    std::vector<std::string> reasons;
    for (const auto& c : crossings) {
        std::string curve = c.curve;
        const Entity* e = out.sketch.findEntity(curve);
        const auto g = e ? geoOf(out.sketch, *e) : std::nullopt;
        if (!g || carrierDistance(*g, c.point) > 10 * TRIM_TOL || !onExtent(*g, c.point)) curve = curveThrough(out.sketch, c.point);
        if (curve.empty()) continue;
        auto t = trim(out.sketch, curve, c.point, allocate);
        if (!t) {
            const std::string reason = curve + ": " + t.error().code;
            if (std::find(reasons.begin(), reasons.end(), reason) == reasons.end()) reasons.push_back(reason);
            continue;
        }
        any = true;
        out.sketch = std::move(t->sketch);
        for (const auto& id : t->removedConstraints) removed.insert(id);
        for (const auto& id : t->created) created.push_back(id);
    }
    if (!any) {
        Error e("SKETCH_TRIM_NOTHING");
        e.with("detail", std::string(crossings.empty() ? "no crossing" : "refused"));
        if (!reasons.empty()) e.with("reasons", reasons);
        return e;
    }
    for (const auto& id : created)
        if (out.sketch.findEntity(id) || out.sketch.findConstraint(id)) out.created.push_back(id);
    for (const auto& id : removed)
        if (std::find(created.begin(), created.end(), id) == created.end()) out.removedConstraints.push_back(id);
    std::sort(out.removedConstraints.begin(), out.removedConstraints.end(),
              [](const std::string& a, const std::string& b) { return compareIds(a, b) < 0; });
    return out;
}

Result<TrimOutcome> corner(const SketchData& s, const std::string& a, const std::optional<Point2>& pickA, const std::string& b,
                           const std::optional<Point2>& pickB, const std::function<std::string(bool entity)>& allocate) {
    auto check = [&](const std::string& id) -> std::optional<Error> {
        const Entity* e = s.findEntity(id);
        if (!e) return Error("SKETCH_BAD_REFS").withObject(id).with("detail", std::string("corner"));
        if (isFormulaCurve(*e)) return Error("SKETCH_FORMULA_CURVE").withObject(id);
        if (e->type == EntityType::Circle || e->type == EntityType::Ellipse) return Error("SKETCH_EXTEND_CLOSED").withObject(id);
        if (e->type != EntityType::Line && e->type != EntityType::Arc) return Error("SKETCH_BAD_REFS").withObject(id).with("detail", std::string("corner"));
        return std::nullopt;
    };
    if (a == b) return Error("SKETCH_BAD_REFS").withObject(a).with("detail", std::string("corner"));
    if (auto err = check(a)) return *err;
    if (auto err = check(b)) return *err;
    const Entity& ea = *s.findEntity(a);
    const Entity& eb = *s.findEntity(b);
    const Geo ga = *geoOf(s, ea), gb = *geoOf(s, eb);
    auto movesEnd = [](const Geo& g, const Point2& X, const std::optional<Point2>& pick) {
        const double u = rawParam(g, X);
        if (g.type == EntityType::Line) {
            if (pick && u > 0 && u < 1) return rawParam(g, *pick) < u;
            return u >= 0.5;
        }
        if (u <= g.alpha) {
            if (pick && rawParam(g, *pick) <= g.alpha) return rawParam(g, *pick) < u;
            return u >= g.alpha / 2;
        }
        return u - g.alpha < 2 * PI - u;
    };
    std::optional<Point2> best;
    double bestCost = 0;
    bool endA = true, endB = true;
    for (const Point2& X : carrierIntersections(ga, gb)) {
        const bool ma = movesEnd(ga, X, pickA), mb = movesEnd(gb, X, pickB);
        const Point2 keptA = ma ? ga.a : ga.b, keptB = mb ? gb.a : gb.b;
        if ((keptA - X).norm() <= TRIM_TOL || (keptB - X).norm() <= TRIM_TOL) continue;
        const double cost = ((ma ? ga.b : ga.a) - X).norm() + ((mb ? gb.b : gb.a) - X).norm();
        if (!best || cost < bestCost - TRIM_TOL) best = X, bestCost = cost, endA = ma, endB = mb;
    }
    if (!best) return Error("SKETCH_CORNER_NO_INTERSECTION").withObject(a);
    auto endPoint = [](const Entity& e, bool atEnd) {
        return e.type == EntityType::Line ? (atEnd ? e.p2 : e.p1) : (atEnd ? e.end : e.start);
    };
    const std::string pa = endPoint(ea, endA), pb = endPoint(eb, endB);
    TrimOutcome out;
    out.sketch = s;
    SketchData& d = out.sketch;
    ConstraintTransfer tr;
    tr.points[pa] = "", tr.points[pb] = "";
    for (const Entity* e : {&ea, &eb}) {
        ExtentChange ch;
        ch.type = e->type;
        tr.curves[e->id] = ch;
    }
    for (const auto& id : transferConstraints(d, tr)) out.removedConstraints.push_back(id);
    std::sort(out.removedConstraints.begin(), out.removedConstraints.end(),
              [](const std::string& x, const std::string& y) { return compareIds(x, y) < 0; });
    for (auto& e : d.entities)
        if (e.id == pa || e.id == pb) e.x = best->x(), e.y = best->y();
    Constraint c;
    c.id = allocate(false);
    c.type = "coincident";
    c.refs = {pa, pb};
    out.created.push_back(c.id);
    d.constraints.push_back(std::move(c));
    return out;
}

}
