// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "sketch/corner_fillet.h"

#include "base_geom/geom2.h"
#include "sketch/sketch.h"
#include "sketch/spline_edit.h"

#include <algorithm>
#include <cmath>

namespace construe::sketch {

double CornerSide::sMax() const { return spline ? f.b - f.a : (far - v).norm(); }

Point2 CornerSide::at(double s) const {
    if (!spline) return v + (far - v).normalized() * s;
    return spline::eval(f, curveParam(s));
}

Point2 CornerSide::dir(double s) const {
    if (!spline) return (far - v).normalized();
    Point2 d[3];
    spline::derivs(f, curveParam(s), d);
    const double n = d[1].norm();
    if (n <= 0) return Point2::Zero();
    return (fromStart ? 1.0 : -1.0) * d[1] / n;
}

namespace {

Point2 rot90(const Point2& u) { return Point2(-u.y(), u.x()); }

double lengthTo(const CornerSide& side, double s) {
    if (!side.spline) return s;
    const double t = side.curveParam(s);
    return side.fromStart ? spline::length(side.f, side.f.a, t) : spline::length(side.f, t, side.f.b);
}

double paramAtLength(const CornerSide& side, double l) {
    if (!side.spline) return l;
    double lo = 0, hi = side.sMax();
    if (lengthTo(side, hi) <= l) return hi;
    for (int i = 0; i < 60; ++i) {
        const double mid = (lo + hi) / 2;
        (lengthTo(side, mid) < l ? lo : hi) = mid;
    }
    return (lo + hi) / 2;
}

}

std::optional<FilletContact> filletContact(const CornerSide& a, const CornerSide& b, double R) {
    if (!(R > 0)) return std::nullopt;
    const Point2 u1 = a.dir(0), u2 = b.dir(0);
    const double cr = geom2::cross2(u1, u2);
    if (u1.norm() <= 0 || u2.norm() <= 0 || std::abs(cr) < 1e-9) return std::nullopt;
    const double sa = cr > 0 ? 1.0 : -1.0, sb = -sa;
    auto centerA = [&](double s) -> Point2 { return a.at(s) + R * sa * rot90(a.dir(s)); };
    auto centerB = [&](double s) -> Point2 { return b.at(s) + R * sb * rot90(b.dir(s)); };
    const double theta = std::acos(std::clamp(u1.dot(u2), -1.0, 1.0));
    const double t0 = R / std::tan(theta / 2);
    double s1 = paramAtLength(a, t0), s2 = paramAtLength(b, t0);
    const double m1 = a.sMax(), m2 = b.sMax();
    const double tol = FILLET_TOL * std::max(1.0, R);
    bool converged = false;
    for (int it = 0; it < FILLET_NEWTON_ITER; ++it) {
        const Point2 F = centerA(s1) - centerB(s2);
        if (F.norm() <= tol) {
            converged = true;
            break;
        }
        const double h1 = 1e-7 * std::max(1.0, m1), h2 = 1e-7 * std::max(1.0, m2);
        const Point2 j1 = (centerA(s1 + h1) - centerA(s1 - h1)) / (2 * h1);
        const Point2 j2 = -(centerB(s2 + h2) - centerB(s2 - h2)) / (2 * h2);
        const double det = j1.x() * j2.y() - j1.y() * j2.x();
        if (std::abs(det) < 1e-300) return std::nullopt;
        const double d1 = (F.x() * j2.y() - F.y() * j2.x()) / det;
        const double d2 = (j1.x() * F.y() - j1.y() * F.x()) / det;
        s1 = std::clamp(s1 - d1, 0.0, m1);
        s2 = std::clamp(s2 - d2, 0.0, m2);
    }
    if (!converged) {
        const Point2 F = centerA(s1) - centerB(s2);
        if (F.norm() > tol) return std::nullopt;
    }
    const double e1 = 1e-9 * std::max(1.0, m1), e2 = 1e-9 * std::max(1.0, m2);
    if (s1 <= e1 || s2 <= e2 || s1 >= m1 - e1 || s2 >= m2 - e2) return std::nullopt;
    FilletContact c;
    c.s1 = s1, c.s2 = s2;
    c.t1 = a.at(s1), c.t2 = b.at(s2);
    c.center = (centerA(s1) + centerB(s2)) / 2;
    return c;
}

std::optional<double> sideParamAtLength(const CornerSide& side, double l) {
    if (!(l > 0) || l >= lengthTo(side, side.sMax())) return std::nullopt;
    return paramAtLength(side, l);
}

std::optional<Point2> cornerVertex(const CornerSide& a, const CornerSide& b, const Point2& v) {
    auto start = [&](const CornerSide& side) {
        if (!side.spline) return (v - side.v).dot((side.far - side.v).normalized());
        const double t = spline::closestParamFrom(side.f, v, side.fromStart ? side.f.a : side.f.b);
        return side.fromStart ? t - side.f.a : side.f.b - t;
    };
    double s1 = start(a), s2 = start(b);
    const double tol = FILLET_TOL * std::max(1.0, v.norm());
    for (int it = 0; it <= FILLET_NEWTON_ITER; ++it) {
        const Point2 F = a.at(s1) - b.at(s2);
        if (!std::isfinite(F.x()) || !std::isfinite(F.y())) return std::nullopt;
        if (F.norm() <= tol) return (a.at(s1) + b.at(s2)) / 2;
        if (it == FILLET_NEWTON_ITER) break;
        const double h1 = 1e-7 * std::max(1.0, a.sMax()), h2 = 1e-7 * std::max(1.0, b.sMax());
        const Point2 j1 = (a.at(s1 + h1) - a.at(s1 - h1)) / (2 * h1);
        const Point2 j2 = -(b.at(s2 + h2) - b.at(s2 - h2)) / (2 * h2);
        const double det = j1.x() * j2.y() - j1.y() * j2.x();
        if (std::abs(det) < 1e-300) return std::nullopt;
        s1 -= (F.x() * j2.y() - F.y() * j2.x()) / det;
        s2 -= (j1.x() * F.y() - j1.y() * F.x()) / det;
    }
    return std::nullopt;
}

SplineShortening shortenSplineEnd(SketchData& s, const std::string& id, bool fromStart, double t,
                                  const std::function<std::string(bool entity)>& allocate) {
    SplineShortening out;
    auto find = [&](const std::string& x) -> Entity* {
        for (auto& en : s.entities)
            if (en.id == x) return &en;
        return nullptr;
    };
    Entity* e = find(id);
    const spline::Flat F = spline::expand(splineCurve(*e, {}, &s));
    const spline::Flat piece = fromStart ? spline::segment(F, t, F.b) : spline::segment(F, F.a, t);
    const std::vector<std::string> P = e->poles;
    const size_t m = piece.P.size();
    std::vector<std::string> inner(P.begin() + 1, P.end() - 1);
    std::vector<std::string> ids(m);
    ids.front() = P.front(), ids.back() = P.back();
    std::vector<Entity> added;
    size_t next = 0;
    for (size_t i = 1; i + 1 < m; ++i) {
        if (next < inner.size()) {
            ids[i] = inner[next++];
            continue;
        }
        Entity p;
        p.id = allocate(true);
        p.type = EntityType::Point;
        p.x = piece.P[i].x(), p.y = piece.P[i].y();
        p.construction = e->construction;
        ids[i] = p.id;
        out.created.push_back(p.id);
        added.push_back(p);
    }
    for (size_t k = next; k < inner.size(); ++k) out.gone.insert(inner[k]);
    for (size_t i = 0; i < m; ++i) {
        Entity* pe = find(ids[i]);
        if (!pe) continue;
        if (i > 0 && i + 1 < m && (Point2(pe->x, pe->y) - piece.P[i]).norm() > SPLINE_EDIT_TOL) out.moved.insert(ids[i]);
        pe->x = piece.P[i].x(), pe->y = piece.P[i].y();
    }
    const spline::Curve c = spline::compress(piece);
    e = find(id);
    e->poles = ids;
    e->weights = c.weights;
    if (e->type == EntityType::BSpline) e->degree = c.degree, e->knots = c.knots, e->mults = c.mults;
    if (!added.empty()) {
        const auto it = std::find_if(s.entities.begin(), s.entities.end(), [&](const Entity& x) { return x.id == id; });
        s.entities.insert(it, added.begin(), added.end());
    }
    return out;
}

}
