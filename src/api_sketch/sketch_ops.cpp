// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_sketch/sketch_ops.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "sketch/groups.h"
#include "api/sketch_groups.h"
#include "drawing_annotate/dimensioning.h"
#include "sketch/curves.h"
#include "sketch/sketch.h"
#include "sketch/trim.h"
#include "sketch/offset.h"
#include "sketch/formula_curve.h"

#include "base_geom/geom2.h"
#include "base_util/number_format.h"

#include <algorithm>
#include <array>
#include <limits>
#include <cctype>
#include <cstdlib>
#include <functional>
#include <map>
#include <numbers>
#include <regex>
#include <set>
#include <cmath>

namespace construe::api::sketchops {

namespace {

std::string tid(int n) { return "t" + std::to_string(n); }

Json pointItem(const std::string& id, const Point2& p) { return Json{{"id", id}, {"type", "point"}, {"x", p.x()}, {"y", p.y()}}; }

Json constraintItem(const std::string& type, const std::vector<std::string>& refs) {
    Json r = Json::array();
    for (const auto& x : refs) r.push_back(x);
    return Json{{"type", type}, {"refs", r}};
}

using geom2::angleOf;
using geom2::ccwSweep;

void sides(Batch& out, const Point2 (&corners)[4], int& n) {
    std::string lines[4], p1[4], p2[4];
    for (int i = 0; i < 4; ++i) {
        p1[i] = tid(n++);
        p2[i] = tid(n++);
        out.items.push_back(pointItem(p1[i], corners[i]));
        out.items.push_back(pointItem(p2[i], corners[(i + 1) % 4]));
    }
    for (int i = 0; i < 4; ++i) {
        lines[i] = tid(n++);
        out.items.push_back(Json{{"id", lines[i]}, {"type", "line"}, {"p1", p1[i]}, {"p2", p2[i]}});
    }
    for (int i = 0; i < 4; ++i) out.items.push_back(constraintItem("coincident", {p2[i], p1[(i + 1) % 4]}));
    out.items.push_back(constraintItem("horizontal", {lines[0]}));
    out.items.push_back(constraintItem("horizontal", {lines[2]}));
    out.items.push_back(constraintItem("vertical", {lines[1]}));
    out.items.push_back(constraintItem("vertical", {lines[3]}));
    for (int i = 0; i < 4; ++i) {
        out.roles["corner" + std::to_string(i)] = p1[i];
        out.roles["side" + std::to_string(i)] = lines[i];
    }
}

}

std::optional<Point2> circumcenter(const Point2& a, const Point2& b, const Point2& c) {
    const double d = 2 * (a.x() * (b.y() - c.y()) + b.x() * (c.y() - a.y()) + c.x() * (a.y() - b.y()));
    if (std::abs(d) < 1e-12) return std::nullopt;
    const double a2 = a.squaredNorm(), b2 = b.squaredNorm(), c2 = c.squaredNorm();
    return Point2((a2 * (b.y() - c.y()) + b2 * (c.y() - a.y()) + c2 * (a.y() - b.y())) / d,
                  (a2 * (c.x() - b.x()) + b2 * (a.x() - c.x()) + c2 * (b.x() - a.x())) / d);
}

Batch rectangle(const Point2& a, const Point2& c) {
    const Point2 corners[4] = {a, Point2(c.x(), a.y()), c, Point2(a.x(), c.y())};
    Batch out;
    int n = 1;
    sides(out, corners, n);
    return out;
}

Batch centerRectangle(const Point2& c, const Point2& k) {
    const double dx = k.x() - c.x(), dy = k.y() - c.y();
    const Point2 corners[4] = {Point2(c.x() - dx, c.y() - dy), Point2(c.x() + dx, c.y() - dy), Point2(c.x() + dx, c.y() + dy),
                               Point2(c.x() - dx, c.y() + dy)};
    Batch out;
    int n = 1;
    sides(out, corners, n);
    const std::string center = tid(n++);
    out.items.push_back(pointItem(center, c));
    out.roles["center"] = center;
    std::string diag[2];
    for (int dI = 0; dI < 2; ++dI) {
        const std::string a = tid(n++), b = tid(n++);
        diag[dI] = tid(n++);
        out.items.push_back(pointItem(a, corners[dI]));
        out.items.push_back(pointItem(b, corners[dI + 2]));
        out.items.push_back(Json{{"id", diag[dI]}, {"type", "line"}, {"p1", a}, {"p2", b}, {"construction", true}});
        out.items.push_back(constraintItem("coincident", {a, out.roles["corner" + std::to_string(dI)]}));
        out.items.push_back(constraintItem("coincident", {b, out.roles["corner" + std::to_string(dI + 2)]}));
    }
    out.items.push_back(constraintItem("midpoint", {center, diag[0]}));
    return out;
}

std::optional<Batch> polygon(const Point2& c, const Point2& first, int n, bool inscribed) {
    if (n < 3 || n > 40) return std::nullopt;
    const double d = (first - c).norm();
    if (!(d > 0)) return std::nullopt;
    const double pi = 3.14159265358979323846;
    const double a0 = angleOf(c, first);
    const double R = inscribed ? d : d / std::cos(pi / n);
    const double start = inscribed ? a0 : a0 - pi / n;
    Batch out;
    int k = 1;
    const std::string center = tid(k++);
    out.items.push_back(pointItem(center, c));
    out.roles["center"] = center;
    std::vector<std::string> p1(n), p2(n), side(n);
    auto vertex = [&](int i) { return Point2(c + R * Point2(std::cos(start + 2 * pi * i / n), std::sin(start + 2 * pi * i / n))); };
    for (int i = 0; i < n; ++i) {
        p1[i] = tid(k++);
        p2[i] = tid(k++);
        out.items.push_back(pointItem(p1[i], vertex(i)));
        out.items.push_back(pointItem(p2[i], vertex((i + 1) % n)));
    }
    for (int i = 0; i < n; ++i) {
        side[i] = tid(k++);
        out.items.push_back(Json{{"id", side[i]}, {"type", "line"}, {"p1", p1[i]}, {"p2", p2[i]}});
        out.roles["side" + std::to_string(i)] = side[i];
    }
    const std::string outer = tid(k++);
    out.items.push_back(Json{{"id", outer}, {"type", "circle"}, {"center", center}, {"r", R}, {"construction", true}});
    out.roles["circle"] = outer;
    if (!inscribed) {
        const std::string innerCenter = tid(k++), inner = tid(k++);
        out.items.push_back(pointItem(innerCenter, c));
        out.items.push_back(Json{{"id", inner}, {"type", "circle"}, {"center", innerCenter}, {"r", d}, {"construction", true}});
        out.items.push_back(constraintItem("coincident", {innerCenter, center}));
        out.roles["circle"] = inner;
        out.roles["outerCircle"] = outer;
    }
    out.roles["vertex0"] = p1[0];
    for (int i = 0; i < n; ++i) out.items.push_back(constraintItem("coincident", {p2[i], p1[(i + 1) % n]}));
    for (int i = 0; i < n; ++i) out.items.push_back(constraintItem("pointOnObject", {p1[i], outer}));
    for (int i = 1; i < n; ++i) out.items.push_back(constraintItem("equal", {side[0], side[i]}));
    if (!inscribed) out.items.push_back(constraintItem("tangent", {side[0], out.roles["circle"]}));
    return out;
}

namespace {
Batch splineBatch(const spline::Curve& c, bool bezierType) {
    Batch out;
    Json poles = Json::array();
    for (size_t i = 0; i < c.poles.size(); ++i) {
        const std::string id = "t" + std::to_string(i + 1);
        out.items.push_back(pointItem(id, c.poles[i]));
        out.roles["pole" + std::to_string(i)] = id;
        poles.push_back(id);
    }
    const std::string sid = "t" + std::to_string(c.poles.size() + 1);
    Json e{{"id", sid}, {"type", bezierType ? "bezier" : "bspline"}, {"poles", poles}};
    if (!bezierType) {
        e["degree"] = c.degree;
        e["knots"] = c.knots;
        e["mults"] = c.mults;
        if (c.periodic) e["periodic"] = true;
    }
    out.items.push_back(e);
    out.roles["spline"] = sid;
    return out;
}
}

std::optional<Batch> splineByPoles(const std::vector<Point2>& P, bool closed) {
    const int n = static_cast<int>(P.size());
    if (n < (closed ? 3 : 2)) return std::nullopt;
    for (int i = 0; i + 1 < n; ++i)
        if ((P[i + 1] - P[i]).norm() <= 0) return std::nullopt;
    spline::Curve c;
    c.poles = P;
    if (closed) {
        c.degree = std::min(3, n - 1);
        c.periodic = true;
        for (int i = 0; i <= n; ++i) c.knots.push_back(i), c.mults.push_back(1);
        return splineBatch(c, false);
    }
    if (n <= 4) return splineBatch(spline::bezier(P), true);
    c.degree = 3;
    const int inner = n - 4;
    c.knots.push_back(0), c.mults.push_back(4);
    for (int i = 1; i <= inner; ++i) c.knots.push_back(static_cast<double>(i) / (inner + 1)), c.mults.push_back(1);
    c.knots.push_back(1), c.mults.push_back(4);
    return splineBatch(c, false);
}

std::optional<Batch> splineThrough(const std::vector<Point2>& points) {
    const spline::Curve c = spline::interpolate(points);
    if (c.poles.empty()) return std::nullopt;
    return splineBatch(c, false);
}

std::optional<Batch> splineThroughClosed(const std::vector<Point2>& points) {
    const spline::Curve c = spline::interpolateClosed(points);
    if (c.poles.empty()) return std::nullopt;
    return splineBatch(c, false);
}

std::optional<Batch> ellipse(const Point2& c, const Point2& a, const Point2& b) {
    const Point2 ax = a - c;
    const double rx = ax.norm();
    if (rx <= 0) return std::nullopt;
    const Point2 u = ax / rx;
    const Point2 w = b - c;
    const double ry = std::abs(u.x() * w.y() - u.y() * w.x());
    if (ry <= 0) return std::nullopt;
    Batch out;
    out.items.push_back(pointItem("t1", c));
    out.items.push_back(Json{{"id", "t2"}, {"type", "ellipse"}, {"center", "t1"}, {"rx", rx}, {"ry", ry}, {"angle", std::atan2(u.y(), u.x())}});
    out.roles["center"] = "t1";
    out.roles["ellipse"] = "t2";
    return out;
}

std::optional<Batch> ellipseArc(const Point2& c, const Point2& a, const Point2& b, const Point2& s, const Point2& e) {
    auto el = ellipse(c, a, b);
    if (!el) return std::nullopt;
    const Json& sh = el->items[1];
    const double rx = sh["rx"].get<double>(), ry = sh["ry"].get<double>(), ang = sh["angle"].get<double>();
    const Point2 u(std::cos(ang), std::sin(ang)), v(-u.y(), u.x());
    auto param = [&](const Point2& p) -> std::optional<double> {
        const Point2 w = p - c;
        if (w.norm() <= 0) return std::nullopt;
        return std::atan2(w.dot(v) / ry, w.dot(u) / rx);
    };
    auto at = [&](double t) { return c + rx * std::cos(t) * u + ry * std::sin(t) * v; };
    const auto ts = param(s), te = param(e);
    if (!ts || !te) return std::nullopt;
    const Point2 ps = at(*ts), pe = at(*te);
    if ((ps - pe).norm() <= 1e-9 * std::max(rx, ry)) return std::nullopt;
    Batch out;
    out.items.push_back(pointItem("t1", c));
    out.items.push_back(pointItem("t2", ps));
    out.items.push_back(pointItem("t3", pe));
    out.items.push_back(Json{{"id", "t4"}, {"type", "ellipseArc"}, {"center", "t1"}, {"start", "t2"}, {"end", "t3"},
                             {"rx", rx}, {"ry", ry}, {"angle", ang}});
    out.roles = {{"center", "t1"}, {"start", "t2"}, {"end", "t3"}, {"ellipseArc", "t4"}};
    return out;
}

std::optional<Batch> circleThreePoints(const Point2& a, const Point2& b, const Point2& m) {
    const auto c = circumcenter(a, b, m);
    if (!c) return std::nullopt;
    Batch out;
    out.items.push_back(pointItem("t1", *c));
    out.items.push_back(Json{{"id", "t2"}, {"type", "circle"}, {"center", "t1"}, {"r", (a - *c).norm()}});
    out.roles["center"] = "t1";
    out.roles["circle"] = "t2";
    return out;
}

std::optional<Batch> arcThreePoints(const Point2& a, const Point2& b, const Point2& m) {
    const auto c = circumcenter(a, b, m);
    if (!c) return std::nullopt;
    const bool swap = ccwSweep(angleOf(*c, a), angleOf(*c, m)) > ccwSweep(angleOf(*c, a), angleOf(*c, b));
    Batch out;
    out.items.push_back(pointItem("t1", *c));
    out.items.push_back(pointItem("t2", swap ? b : a));
    out.items.push_back(pointItem("t3", swap ? a : b));
    out.items.push_back(Json{{"id", "t4"}, {"type", "arc"}, {"center", "t1"}, {"start", "t2"}, {"end", "t3"}});
    out.roles = {{"center", "t1"}, {"a", swap ? "t3" : "t2"}, {"b", swap ? "t2" : "t3"}, {"arc", "t4"}};
    return out;
}

Batch arcCenterStartEnd(const Point2& c, const Point2& start, const Point2& end, bool ccw) {
    Batch out;
    out.items.push_back(pointItem("t1", c));
    out.items.push_back(pointItem("t2", ccw ? start : end));
    out.items.push_back(pointItem("t3", ccw ? end : start));
    out.items.push_back(Json{{"id", "t4"}, {"type", "arc"}, {"center", "t1"}, {"start", "t2"}, {"end", "t3"}});
    out.roles = {{"center", "t1"}, {"start", ccw ? "t2" : "t3"}, {"end", ccw ? "t3" : "t2"}, {"arc", "t4"}};
    return out;
}

std::optional<Batch> tangentArc(const Point2& p, const Point2& tangent, const Point2& end, const std::string& fromPoint,
                                const std::string& fromCurve) {
    const Point2 t = tangent.normalized();
    const Point2 nrm(-t.y(), t.x());
    const Point2 v = end - p;
    const double den = 2 * v.dot(nrm);
    if (std::abs(den) < 1e-9) return std::nullopt;
    const double sgn = v.squaredNorm() / den;
    const Point2 c = p + sgn * nrm;
    const bool ccw = sgn > 0;
    Batch out;
    out.items.push_back(pointItem("t1", c));
    out.items.push_back(pointItem("t2", ccw ? p : end));
    out.items.push_back(pointItem("t3", ccw ? end : p));
    out.items.push_back(Json{{"id", "t4"}, {"type", "arc"}, {"center", "t1"}, {"start", "t2"}, {"end", "t3"}});
    const std::string atP = ccw ? "t2" : "t3", atEnd = ccw ? "t3" : "t2";
    out.items.push_back(constraintItem("coincident", {atP, fromPoint}));
    if (!fromCurve.empty()) out.items.push_back(constraintItem("tangent", {fromCurve, "t4"}));
    out.roles = {{"end", atEnd}, {"arc", "t4"}};
    return out;
}

namespace {

Point2 reflect(const Point2& p, const Point2& a, const Point2& b) {
    const Point2 u = (b - a).normalized();
    const Point2 q = a + u * (p - a).dot(u);
    return q * 2 - p;
}

}

std::optional<Batch> mirror(const sketch::SketchData& d, const std::vector<std::string>& selected, const std::string& axis,
                            const Point2& a, const Point2& b) {
    if ((b - a).norm() < 1e-12) return std::nullopt;
    auto pos = [&](const std::string& id) { return sketch::pointPos(d, id).value_or(Point2(0, 0)); };
    const double tol = 1e-9 * std::max(1.0, (b - a).norm());
    const Point2 u = (b - a).normalized();
    auto onAxis = [&](const Point2& p) {
        const Point2 w = p - a;
        return std::abs(u.x() * w.y() - u.y() * w.x()) < tol;
    };
    auto same = [&](const Point2& p, const Point2& q) { return (p - q).norm() < tol; };
    const double axisAngle = std::atan2(u.y(), u.x());
    auto selfSymmetric = [&](const sketch::Entity& e) {
        auto R = [&](const std::string& id) { return reflect(pos(id), a, b); };
        auto axisAligned = [&](double ang) {
            const double k = (ang - axisAngle) / (std::numbers::pi / 2);
            return std::abs(k - std::round(k)) * (std::numbers::pi / 2) < 1e-9;
        };
        switch (e.type) {
            case sketch::EntityType::Line:
                return (same(R(e.p1), pos(e.p1)) && same(R(e.p2), pos(e.p2))) || (same(R(e.p1), pos(e.p2)) && same(R(e.p2), pos(e.p1)));
            case sketch::EntityType::Circle: return onAxis(pos(e.center));
            case sketch::EntityType::Arc: return onAxis(pos(e.center)) && same(R(e.start), pos(e.end));
            case sketch::EntityType::Ellipse: return onAxis(pos(e.center)) && axisAligned(e.angle);
            case sketch::EntityType::EllipseArc:
                return onAxis(pos(e.center)) && axisAligned(e.angle) && same(R(e.start), pos(e.end));
            case sketch::EntityType::Bezier:
            case sketch::EntityType::BSpline: {
                const size_t n = e.poles.size();
                bool fwd = n > 0, rev = n > 0;
                for (size_t i = 0; i < n; ++i) {
                    fwd = fwd && same(R(e.poles[i]), pos(e.poles[i]));
                    rev = rev && same(R(e.poles[i]), pos(e.poles[n - 1 - i]));
                }
                if (rev && !fwd && !e.weights.empty())
                    for (size_t i = 0; i < n; ++i) rev = rev && std::abs(e.weights[i] - e.weights[n - 1 - i]) < 1e-12;
                if (rev && !fwd && e.type == sketch::EntityType::BSpline)
                    for (size_t i = 0; i + 1 < e.knots.size(); ++i)
                        rev = rev && std::abs((e.knots[i + 1] - e.knots[i]) - (e.knots[e.knots.size() - 1 - i] - e.knots[e.knots.size() - 2 - i])) < 1e-12;
                if (rev && !fwd && e.type == sketch::EntityType::BSpline)
                    rev = std::equal(e.mults.begin(), e.mults.end(), e.mults.rbegin());
                return fwd || rev;
            }
            default: return false;
        }
    };
    std::vector<const sketch::Entity*> curves, points;
    std::set<std::string> listed;
    for (const auto& id : selected) {
        if (id == axis || !listed.insert(id).second || !sketch::acceptsElement(d, sketch::SketchOp::Mirror, id)) continue;
        const auto* e = d.findEntity(id);
        if (e->type == sketch::EntityType::Point) points.push_back(e);
        else if (!selfSymmetric(*e)) curves.push_back(e);
    }
    if (curves.empty() && points.empty()) return std::nullopt;
    const sketch::CoincidenceClusters clusters(d);
    Batch out;
    int k = 1;
    std::map<std::string, std::string> copyOf;
    auto copyPoint = [&](const std::string& p) {
        if (const auto it = copyOf.find(p); it != copyOf.end()) return it->second;
        const std::string id = "t" + std::to_string(k++);
        out.items.push_back(pointItem(id, reflect(pos(p), a, b)));
        copyOf[p] = id;
        const std::string g = "#" + clusters.root(p);
        if (onAxis(pos(p))) {
            out.items.push_back(constraintItem("coincident", {id, p}));
        } else if (!copyOf.count(g)) {
            out.items.push_back(constraintItem("symmetric", {p, id, axis}));
            copyOf[g] = id;
        } else {
            out.items.push_back(constraintItem("coincident", {id, copyOf.at(g)}));
        }
        return id;
    };
    for (const auto* e : points) copyPoint(e->id);
    for (const auto* e : curves) {
        const std::string id = "t" + std::to_string(k++);
        if (e->type == sketch::EntityType::Line) {
            const std::string p1 = copyPoint(e->p1), p2 = copyPoint(e->p2);
            Json j = {{"id", id}, {"type", "line"}, {"p1", p1}, {"p2", p2}};
            if (e->construction) j["construction"] = true;
            out.items.push_back(j);
        } else if (e->type == sketch::EntityType::Circle) {
            const std::string c = copyPoint(e->center);
            Json j = {{"id", id}, {"type", "circle"}, {"center", c}, {"r", e->r}};
            if (e->construction) j["construction"] = true;
            out.items.push_back(j);
            out.items.push_back(constraintItem("equal", {e->id, id}));
        } else if (e->type == sketch::EntityType::Ellipse) {
            const std::string c = copyPoint(e->center);
            Json j = {{"id", id}, {"type", "ellipse"}, {"center", c}, {"rx", e->rx}, {"ry", e->ry}, {"angle", 2 * axisAngle - e->angle}};
            if (e->construction) j["construction"] = true;
            out.items.push_back(j);
            out.items.push_back(constraintItem("symmetric", {e->id, id, axis}));
        } else if (e->type == sketch::EntityType::EllipseArc) {
            const std::string c = copyPoint(e->center), s = copyPoint(e->end), en = copyPoint(e->start);
            Json j = {{"id", id}, {"type", "ellipseArc"}, {"center", c}, {"start", s}, {"end", en},
                      {"rx", e->rx}, {"ry", e->ry}, {"angle", 2 * axisAngle - e->angle}};
            if (e->construction) j["construction"] = true;
            out.items.push_back(j);
            out.items.push_back(constraintItem("symmetric", {e->id, id, axis}));
        } else if (sketch::isFormulaCurve(*e)) {
            Json poles = Json::array();
            for (const auto& p : e->poles) {
                const std::string pid = "t" + std::to_string(k++);
                out.items.push_back(pointItem(pid, reflect(pos(p), a, b)));
                poles.push_back(pid);
            }
            const Point2 u = (b - a).normalized();
            const double r00 = 2 * u.x() * u.x() - 1, r01 = 2 * u.x() * u.y(), r11 = 2 * u.y() * u.y() - 1;
            const std::array<double, 6> m = {r00, r01, r01, r11, a.x() - (r00 * a.x() + r01 * a.y()), a.y() - (r01 * a.x() + r11 * a.y())};
            const sketch::FormulaDef& fd = *e->formula;
            Json fj = Json::object();
            if (!fd.curve.empty()) {
                fj["curve"] = fd.curve;
            } else {
                if (fd.param != "t") fj["param"] = fd.param;
                fj["from"] = fd.from, fj["to"] = fd.to, fj["x"] = fd.x, fj["y"] = fd.y;
                if (fd.tolerance) fj["tolerance"] = *fd.tolerance;
            }
            fj["transform"] = sketch::composeTransform(m, fd.transform);
            Json j = {{"id", id}, {"type", "bspline"}, {"poles", poles}, {"degree", e->degree}, {"knots", e->knots}, {"mults", e->mults}, {"formula", fj}};
            if (e->construction) j["construction"] = true;
            out.items.push_back(j);
        } else if (sketch::isSplineType(e->type)) {
            Json poles = Json::array();
            for (const auto& p : e->poles) poles.push_back(copyPoint(p));
            Json j = {{"id", id}, {"type", e->type == sketch::EntityType::Bezier ? "bezier" : "bspline"}, {"poles", poles}};
            if (!e->weights.empty()) j["weights"] = e->weights;
            if (e->type == sketch::EntityType::BSpline) {
                j["degree"] = e->degree;
                j["knots"] = e->knots;
                j["mults"] = e->mults;
                if (e->periodic) j["periodic"] = true;
            }
            if (e->construction) j["construction"] = true;
            out.items.push_back(j);
        } else {
            const std::string c = copyPoint(e->center), s = copyPoint(e->end), en = copyPoint(e->start);
            Json j = {{"id", id}, {"type", "arc"}, {"center", c}, {"start", s}, {"end", en}};
            if (e->construction) j["construction"] = true;
            out.items.push_back(j);
        }
        out.roles["copy:" + e->id] = id;
    }
    return out;
}

bool diametralApplicable(const sketch::SketchData& d, const sketch::Constraint& c) {
    if (c.type != "distance" || c.refs.size() != 2) return false;
    const auto* p = d.findEntity(c.refs[0]);
    const auto pp = p ? d.projections.find(p->id) : d.projections.end();
    const bool projectedPoint = p && p->type == sketch::EntityType::Projected && pp != d.projections.end() &&
                                pp->second.kind == sketch::Projection::Kind::Point;
    if (c.refs[0] != "origin" && (!p || (p->type != sketch::EntityType::Point && !projectedPoint))) return false;
    const auto* l = d.findEntity(c.refs[1]);
    if (!l) return false;
    if (l->type == sketch::EntityType::Line) return true;
    if (l->type != sketch::EntityType::Projected) return false;
    const auto it = d.projections.find(l->id);
    return it != d.projections.end() && it->second.kind == sketch::Projection::Kind::Line;
}

std::set<std::string> ownedPoints(const sketch::SketchData& d) { return sketch::ownedPoints(d); }
std::vector<std::string> curvePoints(const sketch::Entity& e) { return sketch::ownedPoints(e); }
std::optional<DragTargets> dragTargets(const sketch::SketchData& d, const sketch::SolvedState& state, const std::string& entity,
                                       const Point2& grab) {
    const auto plan = sketch::dragBegin(d, state, entity, grab);
    if (!plan) return std::nullopt;
    DragTargets out;
    out.grab = plan->grab;
    for (const auto& t : plan->targets) {
        if (t.radius) out.radius = true;
        else out.points.emplace_back(t.entity, t.start);
    }
    return out;
}

std::optional<sketch::ElementGeometry> elementGeometry(const sketch::SketchData& d, const std::string& id) {
    return sketch::geometryOf(d, id);
}
std::vector<std::string> curveEnds(const sketch::Entity& e) { return sketch::curveEnds(e); }
std::optional<Point2> tangentAtEnd(const sketch::SketchData& d, const sketch::Entity& e, const std::string& end,
                                   const sketch::SolvedState* st) {
    return sketch::tangentAtEnd(d, e, end, st);
}
bool isAxisProjection(const sketch::Entity& e) {
    return e.type == sketch::EntityType::Projected && sketch::isAxisProjectionSource(e.source);
}
std::vector<Point2> projectionPoints(const sketch::Projection& p, int steps) { return sketch::projectionPoints(p, steps); }
std::vector<Point2> curveIntersections(const sketch::SketchData& d, const sketch::SolvedState& st, const std::string& a,
                                       const std::string& b) {
    return sketch::curveIntersections(sketch::applySolution(d, st), a, b);
}

std::optional<int> diametralAxisRef(const sketch::SketchData& d, const sketch::SolvedState& st, const sketch::Constraint& c,
                                    const std::vector<DiametralAxis>& revolveAxes) {
    if ((c.type != "distance" && c.type != "distanceX" && c.type != "distanceY") || c.refs.size() != 2) return std::nullopt;
    auto pos = [&](const std::string& id) { return sketch::pointPos(d, id, &st); };
    const auto a = pos(c.refs[0]), b = pos(c.refs[1]);
    if (!a || !b) return std::nullopt;
    Point2 u = c.type == "distanceX" ? Point2(1, 0) : c.type == "distanceY" ? Point2(0, 1) : Point2(*b - *a);
    if (u.norm() < DIAMETRAL_AXIS_TOL) return std::nullopt;
    u.normalize();
    std::vector<DiametralAxis> axes = revolveAxes;
    const std::set<std::string> axisIds = sketch::axisLines(d);
    for (const auto& e : d.entities) {
        if (e.type == sketch::EntityType::Line && axisIds.count(e.id)) {
            const auto p1 = st.points.find(e.p1), p2 = st.points.find(e.p2);
            if (p1 != st.points.end() && p2 != st.points.end()) axes.push_back({p1->second, Point2(p2->second - p1->second)});
        } else if (e.type == sketch::EntityType::Projected) {
            const auto pr = d.projections.find(e.id);
            if (pr != d.projections.end() && pr->second.kind == sketch::Projection::Kind::Line)
                axes.push_back({Point2(pr->second.x1, pr->second.y1), Point2(pr->second.x2 - pr->second.x1, pr->second.y2 - pr->second.y1)});
        }
    }
    if (axes.empty()) axes = {{Point2::Zero(), Point2(1, 0)}, {Point2::Zero(), Point2(0, 1)}};
    for (int i = 0; i < 2; ++i) {
        const Point2 q = i == 0 ? *a : *b;
        for (const auto& ax : axes) {
            if (ax.dir.norm() < DIAMETRAL_AXIS_TOL) continue;
            const Point2 dv = ax.dir.normalized();
            if (std::abs(dv.dot(u)) > DIAMETRAL_AXIS_TOL) continue;
            const Point2 w = q - ax.p;
            if (std::abs(dv.x() * w.y() - dv.y() * w.x()) <= DIAMETRAL_AXIS_TOL) return i;
        }
    }
    return std::nullopt;
}

bool diametralApplicable(const sketch::SketchData& d, const sketch::SolvedState& st, const sketch::Constraint& c,
                         const std::vector<DiametralAxis>& revolveAxes) {
    return diametralApplicable(d, c) || diametralAxisRef(d, st, c, revolveAxes).has_value();
}

bool acceptsElement(const sketch::SketchData& d, sketch::SketchOp op, const std::string& id) { return sketch::acceptsElement(d, op, id); }

std::vector<std::string> textAsAnchor(const sketch::SketchData& d, const std::vector<std::string>& selected) {
    std::vector<std::string> out;
    std::set<std::string> substituted;
    for (const auto& id : selected) {
        const auto* e = id == "origin" ? nullptr : d.findEntity(id);
        if (e && e->type == sketch::EntityType::Text && !e->center.empty()) {
            if (std::find(out.begin(), out.end(), e->center) == out.end()) out.push_back(e->center);
            substituted.insert(e->center);
        } else if (!substituted.count(id)) {
            out.push_back(id);
        }
    }
    return out;
}

std::vector<std::string> fixTargets(const sketch::SketchData& d, const std::vector<std::string>& selected) {
    std::set<std::string> segmentEnds;
    for (const auto& id : selected)
        if (const auto* e = id == "origin" ? nullptr : d.findEntity(id); e && e->type == sketch::EntityType::Line)
            segmentEnds.insert(e->p1), segmentEnds.insert(e->p2);
    std::vector<std::string> out;
    auto add = [&](const std::string& id) {
        if (!id.empty() && !segmentEnds.count(id) && std::find(out.begin(), out.end(), id) == out.end()) out.push_back(id);
    };
    for (const auto& id : selected) {
        const auto* e = id == "origin" ? nullptr : d.findEntity(id);
        if (!e) continue;
        switch (e->type) {
            case sketch::EntityType::Line: out.push_back(id); break;
            case sketch::EntityType::Text: add(e->center); break;
            case sketch::EntityType::Bezier:
            case sketch::EntityType::BSpline:
                for (const auto& p : e->poles) add(p);
                break;
            case sketch::EntityType::Projected: break;
            default: add(id); break;
        }
    }
    return out;
}

namespace {

std::vector<Point2> curveSamples(const sketch::SketchData& d, const std::string& id) {
    constexpr int N = 256;
    std::vector<Point2> out;
    const auto* e = d.findEntity(id);
    if (!e) return out;
    if (e->type == sketch::EntityType::Projected) {
        const auto it = d.projections.find(id);
        if (it != d.projections.end()) out = sketch::projectionPoints(it->second, N);
        if (out.size() == 2) {
            const Point2 a = out[0], b = out[1];
            out.clear();
            for (int i = 0; i <= N; ++i) out.push_back(a + (b - a) * (double(i) / N));
        }
        return out;
    }
    auto pos = [&](const std::string& q) { return sketch::pointPos(d, q).value_or(Point2::Zero()); };
    switch (e->type) {
        case sketch::EntityType::Line:
            for (int i = 0; i <= N; ++i) out.push_back(pos(e->p1) + (pos(e->p2) - pos(e->p1)) * (double(i) / N));
            break;
        case sketch::EntityType::Circle:
            for (int i = 0; i <= N; ++i) {
                const double t = 2 * std::numbers::pi * i / N;
                out.push_back(pos(e->center) + e->r * Point2(std::cos(t), std::sin(t)));
            }
            break;
        case sketch::EntityType::Arc: {
            const Point2 c = pos(e->center), a = pos(e->start) - c, b = pos(e->end) - c;
            const double r = a.norm(), t0 = std::atan2(a.y(), a.x()), sw = geom2::ccwSweepPositive(t0, std::atan2(b.y(), b.x()));
            for (int i = 0; i <= N; ++i) out.push_back(c + r * Point2(std::cos(t0 + sw * i / N), std::sin(t0 + sw * i / N)));
            break;
        }
        case sketch::EntityType::Ellipse:
        case sketch::EntityType::EllipseArc: {
            const Point2 c = pos(e->center), u(std::cos(e->angle), std::sin(e->angle)), v(-u.y(), u.x());
            double t0 = 0, sw = 2 * std::numbers::pi;
            if (e->type == sketch::EntityType::EllipseArc) {
                auto par = [&](const Point2& p) { return std::atan2((p - c).dot(v) / e->ry, (p - c).dot(u) / e->rx); };
                t0 = par(pos(e->start));
                sw = par(pos(e->end)) - t0;
                while (sw <= 0) sw += 2 * std::numbers::pi;
            }
            for (int i = 0; i <= N; ++i) {
                const double t = t0 + sw * i / N;
                out.push_back(c + e->rx * std::cos(t) * u + e->ry * std::sin(t) * v);
            }
            break;
        }
        case sketch::EntityType::Bezier:
        case sketch::EntityType::BSpline: {
            const spline::Flat f = spline::expand(sketch::splineCurve(*e, {}, &d));
            for (int i = 0; i <= N; ++i) out.push_back(spline::eval(f, f.a + (f.b - f.a) * i / N));
            break;
        }
        default: break;
    }
    return out;
}

bool isSplineRef(const sketch::SketchData& d, const std::string& id) {
    const auto* e = d.findEntity(id);
    if (!e) return false;
    if (sketch::isSplineType(e->type)) return true;
    const auto it = d.projections.find(id);
    return e->type == sketch::EntityType::Projected && it != d.projections.end() && it->second.kind == sketch::Projection::Kind::Spline;
}

std::optional<Json> symmetricCurveItems(const sketch::SketchData& d, const std::vector<std::string>& ents) {
    if (ents.size() != 3 || ents[0] == ents[1] || ents[0] == ents[2] || ents[1] == ents[2]) return std::nullopt;
    std::vector<sketch::ElementGeometry> g;
    for (const auto& id : ents) {
        auto e = sketch::geometryOf(d, id);
        if (!e) return std::nullopt;
        g.push_back(*e);
    }
    using K = sketch::ElementGeometry::Kind;
    const auto isLine = [&](int i) { return g[size_t(i)].kind == K::Line; };
    const auto own = [&](int i) { return !g[size_t(i)].projected; };
    std::vector<int> axes;
    const int lineCount = int(isLine(0)) + int(isLine(1)) + int(isLine(2));
    if (lineCount == 1) {
        for (int i = 0; i < 3; ++i)
            if (isLine(i)) axes.push_back(i);
    } else if (lineCount == 3) {
        std::vector<int> marked;
        for (int i = 0; i < 3; ++i) {
            const auto* e = d.findEntity(ents[size_t(i)]);
            if (g[size_t(i)].projected || (e && e->construction)) marked.push_back(i);
        }
        if (marked.size() == 1) axes = marked;
        else axes = {0, 1, 2};
    } else {
        return std::nullopt;
    }
    struct Option {
        int axis = -1;
        std::vector<std::pair<std::string, std::string>> pairs;
        double cost = 0;
    };
    std::optional<Option> best;
    for (const int ax : axes) {
        std::vector<int> pair;
        for (int i = 0; i < 3; ++i)
            if (i != ax) pair.push_back(i);
        const auto& f = g[size_t(pair[0])];
        const auto& h = g[size_t(pair[1])];
        if (!own(pair[0]) || !own(pair[1]) || f.kind != h.kind) continue;
        const Point2 a = g[size_t(ax)].a, b = g[size_t(ax)].b;
        if ((b - a).norm() < 1e-12) continue;
        const auto off = [&](const Point2& p, const Point2& q) { return (reflect(p, a, b) - q).norm(); };
        Option o;
        o.axis = ax;
        if (f.kind == K::Line) {
            const double same = off(f.a, h.a) + off(f.b, h.b), cross = off(f.a, h.b) + off(f.b, h.a);
            o.pairs = same <= cross ? std::vector<std::pair<std::string, std::string>>{{f.pa, h.pa}, {f.pb, h.pb}}
                                    : std::vector<std::pair<std::string, std::string>>{{f.pa, h.pb}, {f.pb, h.pa}};
            o.cost = std::min(same, cross);
        } else if (f.kind == K::Circle) {
            o.pairs = {{f.center, h.center}};
            o.cost = off(f.c, h.c) + std::abs(f.r - h.r);
        } else if (f.kind == K::Arc) {
            o.pairs = {{f.center, h.center}, {f.pa, h.pb}, {f.pb, h.pa}};
            o.cost = off(f.c, h.c) + off(f.a, h.b) + off(f.b, h.a);
        } else {
            continue;
        }
        if (!best || o.cost < best->cost - 1e-9) best = o;
    }
    if (!best) return std::nullopt;
    const std::string& axis = ents[size_t(best->axis)];
    Json items = Json::array();
    for (const auto& [p, q] : best->pairs) {
        if (p.empty() || q.empty()) return std::nullopt;
        items.push_back(p == q ? constraintItem("pointOnObject", {p, axis}) : constraintItem("symmetric", {p, q, axis}));
    }
    std::vector<std::string> pair;
    for (int i = 0; i < 3; ++i)
        if (i != best->axis) pair.push_back(ents[size_t(i)]);
    if (g[size_t(best->axis == 0 ? 1 : 0)].kind == K::Circle) items.push_back(constraintItem("equal", pair));
    return items;
}

std::optional<Json> splineContactItems(const sketch::SketchData& d, const std::string& type, const std::vector<std::string>& ents) {
    if (type != "tangent" && type != "curvature") return std::nullopt;
    std::vector<std::string> curves;
    std::string point;
    for (const auto& id : ents) {
        const auto* e = id == "origin" ? nullptr : d.findEntity(id);
        const bool isPoint = id == "origin" || (e && e->type == sketch::EntityType::Point) ||
                             (e && e->type == sketch::EntityType::Projected && d.projections.count(id) &&
                              d.projections.at(id).kind == sketch::Projection::Kind::Point);
        if (isPoint) point = id;
        else curves.push_back(id);
    }
    if (curves.size() != 2 || ents.size() != (point.empty() ? 2u : 3u)) return std::nullopt;
    if (!isSplineRef(d, curves[0]) && !isSplineRef(d, curves[1])) return std::nullopt;
    if (!isSplineRef(d, curves[1])) std::swap(curves[0], curves[1]);
    Json items = Json::array();
    if (point.empty()) {
        const auto* a = d.findEntity(curves[0]);
        const auto* b = d.findEntity(curves[1]);
        const bool endKind = a && (a->type == sketch::EntityType::Line || a->type == sketch::EntityType::Arc || sketch::isSplineType(a->type));
        if (endKind && b && sketch::isSplineType(b->type)) {
            sketch::CoincidenceClusters cl(d);
            std::map<std::string, Point2> positions;
            for (const auto* e : {a, b})
                for (const auto& q : sketch::curveEnds(*e))
                    if (const auto p = sketch::pointPos(d, q)) positions[q] = *p;
            cl.mergeByPosition(positions, 1e-9);
            for (const auto& qa : sketch::curveEnds(*a))
                for (const auto& qb : sketch::curveEnds(*b))
                    if (cl.same(qa, qb)) {
                        items.push_back(constraintItem(type, {curves[0], curves[1]}));
                        return items;
                    }
        }
        const auto sa = curveSamples(d, curves[0]), sb = curveSamples(d, curves[1]);
        if (sa.empty() || sb.empty()) return std::nullopt;
        double best = std::numeric_limits<double>::infinity();
        Point2 P = Point2::Zero();
        for (const auto& x : sa)
            for (const auto& y : sb)
                if (const double dd = (x - y).squaredNorm(); dd < best) best = dd, P = (x + y) / 2;
        items.push_back(pointItem("t1", P));
        point = "t1";
    }
    if (type == "curvature") {
        bool tangentExists = false;
        for (const auto& c : d.constraints)
            if (c.type == "tangent" && c.refs.size() == 3 && c.refs[2] == point &&
                std::is_permutation(c.refs.begin(), c.refs.begin() + 2, curves.begin()))
                tangentExists = true;
        if (!tangentExists) items.push_back(constraintItem("tangent", {curves[0], curves[1], point}));
    }
    items.push_back(constraintItem(type, {curves[0], curves[1], point}));
    return items;
}

}

namespace {

int selectionKind(const sketch::SketchData& d, const std::string& id) {
    if (id == "origin") return 0;
    const auto* e = d.findEntity(id);
    if (!e) return -1;
    if (e->type == sketch::EntityType::Point) return 0;
    if (e->type == sketch::EntityType::Line) return 1;
    if (e->type == sketch::EntityType::Projected) {
        const auto it = d.projections.find(id);
        if (it != d.projections.end() && it->second.kind == sketch::Projection::Kind::Point) return 0;
        if (it != d.projections.end() && it->second.kind == sketch::Projection::Kind::Line) return 1;
    }
    return 2;
}

}

std::optional<std::vector<std::pair<std::string, std::vector<std::string>>>> eachWithFirst(const sketch::SketchData& d,
                                                                                          const std::string& type,
                                                                                          const std::vector<std::string>& ents) {
    using Pairs = std::vector<std::pair<std::string, std::vector<std::string>>>;
    std::vector<std::string> points, others;
    for (const auto& id : ents) {
        const int k = selectionKind(d, id);
        if (k < 0) continue;
        (k == 0 ? points : others).push_back(id);
    }
    const auto order = [&](const std::string& a, const std::string& b) {
        return std::find(ents.begin(), ents.end(), a) < std::find(ents.begin(), ents.end(), b) ? std::vector<std::string>{a, b}
                                                                                              : std::vector<std::string>{b, a};
    };
    Pairs out;
    if (type == "coincident") {
        if (others.empty() && points.size() >= 2)
            for (size_t i = 1; i < points.size(); ++i) out.push_back({"coincident", {points[0], points[i]}});
        else if (others.size() == 1 && !points.empty())
            for (const auto& p : points) out.push_back({"pointOnObject", order(p, others[0])});
        else return std::nullopt;
        return out;
    }
    if (type == "horizontal" || type == "vertical") {
        const bool segments = !others.empty() && std::all_of(others.begin(), others.end(), [&](const std::string& id) { return selectionKind(d, id) == 1; });
        if (points.empty() && segments)
            for (const auto& id : others) out.push_back({type, {id}});
        else if (others.empty() && points.size() >= 2)
            for (size_t i = 1; i < points.size(); ++i) out.push_back({type, {points[0], points[i]}});
        else if (points.size() == 1 && others.size() == 1 && segments)
            out.push_back({type, order(points[0], others[0])});
        else return std::nullopt;
        return out;
    }
    return std::nullopt;
}

namespace {
std::optional<double> splineLengthOf(const sketch::SketchData& d, const PointPos& pos, const sketch::Entity& e);
double ellipseArcLengthOf(const PointPos& pos, const sketch::Entity& e);
}

ConstraintPlan constraintsForSelection(const sketch::SketchData& d, const std::string& type, const std::vector<std::string>& selected,
                                      const expr::DocumentUnits& units) {
    ConstraintPlan plan;
    std::vector<std::string> ents;
    for (const auto& id : textAsAnchor(d, selected))
        if (id == "origin" || d.findEntity(id)) ents.push_back(id);
    if (ents.empty()) {
        plan.outcome = ConstraintOutcome::PickEntities;
        return plan;
    }
    auto kindOf = [&](const std::string& id) { return selectionKind(d, id); };
    Json items = Json::array();
    if (auto contact = splineContactItems(d, type, ents)) {
        items = *contact;
    } else if (auto pairs = eachWithFirst(d, type, ents)) {
        for (const auto& [t, refs] : *pairs) items.push_back(constraintItem(t, refs));
    } else if (type == "fix") {
        const auto targets = fixTargets(d, ents);
        if (targets.empty()) {
            plan.outcome = ConstraintOutcome::PickEntities;
            return plan;
        }
        for (const auto& id : targets) items.push_back(constraintItem("fix", {id}));
    } else if (auto sym = type == "symmetric" ? symmetricCurveItems(d, ents) : std::nullopt) {
        items = *sym;
    } else if (type == "symmetric" && ents.size() == 3) {
        std::vector<std::string> refs = ents;
        if (std::count_if(refs.begin(), refs.end(), [&](const std::string& id) { return kindOf(id) == 1; }) == 1)
            std::stable_partition(refs.begin(), refs.end(), [&](const std::string& id) { return kindOf(id) != 1; });
        items.push_back(constraintItem(type, refs));
    } else if (type == "coradial" && ents.size() >= 2) {
        for (size_t i = 1; i < ents.size(); ++i) {
            items.push_back(constraintItem("concentric", {ents[0], ents[i]}));
            items.push_back(constraintItem("equal", {ents[0], ents[i]}));
        }
    } else if (type == "intersection") {
        std::string p;
        std::vector<std::string> curves;
        for (const auto& id : ents) (kindOf(id) == 0 ? p : (curves.push_back(id), p)) = kindOf(id) == 0 ? id : p;
        for (const auto& cv : curves) items.push_back(constraintItem("pointOnObject", {p, cv}));
    } else if (type == "pathLength") {
        double sum = 0;
        const PointPos dataPos = [&](const std::string& id) {
            const auto* p = d.findEntity(id);
            return p ? Point2(p->x, p->y) : Point2::Zero();
        };
        for (const auto& id : ents) {
            if (const auto* e = d.findEntity(id); e && e->type == sketch::EntityType::EllipseArc) {
                sum += ellipseArcLengthOf(dataPos, *e);
                continue;
            } else if (e && sketch::isSplineType(e->type)) {
                sum += splineLengthOf(d, dataPos, *e).value_or(0.0);
                continue;
            }
            const auto g = sketch::geometryOf(d, id);
            if (!g) continue;
            if (g->kind == sketch::ElementGeometry::Kind::Line) sum += (g->b - g->a).norm();
            if (g->kind == sketch::ElementGeometry::Kind::Arc) {
                const Point2 s = g->a - g->c, en = g->b - g->c;
                double a = std::atan2(s.x() * en.y() - s.y() * en.x(), s.dot(en));
                if (a <= 0) a += 2 * std::numbers::pi;
                sum += g->r * a;
            }
        }
        Json it = constraintItem("pathLength", ents);
        const double v = sum / expr::lengthFactor(units.length);
        it["value"] = canonicalNumber(std::round(v * 1e6) / 1e6);
        it["driving"] = true;
        items.push_back(it);
    } else if ((type == "parallel" || type == "equal" || type == "concentric") && ents.size() >= 2) {
        for (size_t i = 1; i < ents.size(); ++i) items.push_back(constraintItem(type, {ents[0], ents[i]}));
    } else {
        items.push_back(constraintItem(type, ents));
    }
    for (const auto& it : items) {
        if (!it.contains("refs")) {
            plan.items.push_back(it);
            continue;
        }
        bool exists = false;
        for (const auto& c : d.constraints) {
            if (c.type != it["type"].get<std::string>()) continue;
            std::vector<std::string> a = c.refs, b;
            for (const auto& r : it["refs"]) b.push_back(r);
            std::sort(a.begin(), a.end());
            std::sort(b.begin(), b.end());
            if (a == b) exists = true;
        }
        if (!exists) plan.items.push_back(it);
    }
    if (plan.items.empty() || std::none_of(plan.items.begin(), plan.items.end(), [](const Json& it) { return it.contains("refs"); })) {
        plan.items = Json::array();
        plan.outcome = ConstraintOutcome::AlreadyExists;
    }
    return plan;
}

namespace {
struct DimGeo {
    enum class Kind { None, Point, Line, Circle, Arc, Ellipse };
    Kind kind = Kind::None;
    Point2 p = Point2::Zero(), a = Point2::Zero(), b = Point2::Zero(), c = Point2::Zero();
    double r = 0;
    std::string centerId, p1Id;
    bool projected = false;
    bool construction = false;
    bool curve() const { return kind == Kind::Circle || kind == Kind::Arc; }
};

DimGeo dimGeo(const sketch::SketchData& d, const PointPos& pos, const std::map<std::string, double>& radii, const std::string& id) {
    DimGeo g;
    if (id == "origin") {
        g.kind = DimGeo::Kind::Point, g.p = pos(id);
        return g;
    }
    const auto* e = d.findEntity(id);
    if (!e) return g;
    switch (e->type) {
        case sketch::EntityType::Point: g.kind = DimGeo::Kind::Point, g.p = pos(id); break;
        case sketch::EntityType::Line:
            g.kind = DimGeo::Kind::Line, g.a = pos(e->p1), g.b = pos(e->p2), g.p1Id = e->p1, g.construction = e->construction;
            break;
        case sketch::EntityType::Circle: {
            g.kind = DimGeo::Kind::Circle, g.c = pos(e->center), g.centerId = e->center;
            const auto it = radii.find(id);
            g.r = it != radii.end() ? it->second : e->r;
            break;
        }
        case sketch::EntityType::Arc: g.kind = DimGeo::Kind::Arc, g.c = pos(e->center), g.r = (pos(e->start) - g.c).norm(), g.centerId = e->center; break;
        case sketch::EntityType::Ellipse:
        case sketch::EntityType::EllipseArc: g.kind = DimGeo::Kind::Ellipse, g.c = pos(e->center), g.centerId = e->center; break;
        case sketch::EntityType::Projected: {
            const auto pg = sketch::geometryOf(d, id);
            if (!pg) break;
            g.projected = true;
            switch (pg->kind) {
                case sketch::ElementGeometry::Kind::Point: g.kind = DimGeo::Kind::Point, g.p = pg->p; break;
                case sketch::ElementGeometry::Kind::Line: g.kind = DimGeo::Kind::Line, g.a = pg->a, g.b = pg->b; break;
                case sketch::ElementGeometry::Kind::Circle: g.kind = DimGeo::Kind::Circle, g.c = pg->c, g.r = pg->r; break;
                case sketch::ElementGeometry::Kind::Arc: g.kind = DimGeo::Kind::Arc, g.c = pg->c, g.r = (pg->a - pg->c).norm(); break;
            }
            break;
        }
        default: break;
    }
    return g;
}

using geom2::distToLine;

struct CurveSampler {
    std::function<Point2(double)> at;
    double lo = 0, hi = 1;
    bool closed = false;
};

std::optional<CurveSampler> curveSampler(const sketch::SketchData& d, const PointPos& pos, const std::string& id) {
    const auto* e = id == "origin" ? nullptr : d.findEntity(id);
    if (!e) return std::nullopt;
    CurveSampler s;
    if (sketch::isEllipseType(e->type)) {
        const Point2 c = pos(e->center), u(std::cos(e->angle), std::sin(e->angle)), v(-u.y(), u.x());
        const double rx = e->rx, ry = e->ry;
        s.at = [c, u, v, rx, ry](double t) { return Point2(c + rx * std::cos(t) * u + ry * std::sin(t) * v); };
        s.lo = 0, s.hi = 2 * PI, s.closed = true;
        return s;
    }
    if (sketch::isSplineType(e->type)) {
        spline::Curve cv = sketch::splineCurve(*e, {}, &d);
        for (size_t i = 0; i < e->poles.size() && i < cv.poles.size(); ++i) cv.poles[i] = pos(e->poles[i]);
        if (!spline::validate(cv).empty()) return std::nullopt;
        const auto f = std::make_shared<spline::Flat>(spline::expand(cv));
        s.at = [f](double t) { return spline::eval(*f, t); };
        s.lo = f->a, s.hi = f->b, s.closed = f->periodic;
        return s;
    }
    return std::nullopt;
}

double curveExtremum(const CurveSampler& s, const std::function<double(const Point2&)>& f, bool wantMax) {
    const int n = 1024;
    const double step = (s.hi - s.lo) / (s.closed ? n : n - 1);
    auto g = [&](double t) { return (wantMax ? -1 : 1) * f(s.at(t)); };
    int best = 0;
    double bv = std::numeric_limits<double>::infinity();
    for (int i = 0; i < n; ++i)
        if (const double v = g(s.lo + i * step); v < bv) bv = v, best = i;
    double a = s.lo + (best - 1) * step, b = s.lo + (best + 1) * step;
    if (!s.closed) a = std::max(a, s.lo), b = std::min(b, s.hi);
    const double gr = (std::sqrt(5.0) - 1) / 2;
    double x1 = b - gr * (b - a), x2 = a + gr * (b - a), f1 = g(x1), f2 = g(x2);
    for (int it = 0; it < 80; ++it) {
        if (f1 < f2) b = x2, x2 = x1, f2 = f1, x1 = b - gr * (b - a), f1 = g(x1);
        else a = x1, x1 = x2, f1 = f2, x2 = a + gr * (b - a), f2 = g(x2);
    }
    const double t = f1 < f2 ? x1 : x2;
    return g(t) < g(s.lo + best * step) ? t : s.lo + best * step;
}

std::optional<double> splineLengthOf(const sketch::SketchData& d, const PointPos& pos, const sketch::Entity& e) {
    spline::Curve cv = sketch::splineCurve(e, {}, &d);
    for (size_t i = 0; i < e.poles.size() && i < cv.poles.size(); ++i) cv.poles[i] = pos(e.poles[i]);
    if (!spline::validate(cv).empty()) return std::nullopt;
    const spline::Flat f = spline::expand(cv);
    return spline::length(f, f.a, f.b);
}

double ellipseArcLengthOf(const PointPos& pos, const sketch::Entity& e) {
    const Point2 c = pos(e.center), u(std::cos(e.angle), std::sin(e.angle)), v(-u.y(), u.x());
    auto param = [&](const Point2& p) { const Point2 w = p - c; return std::atan2(w.dot(v) / e.ry, w.dot(u) / e.rx); };
    const double t0 = param(pos(e.start));
    double dt = param(pos(e.end)) - t0;
    while (dt <= 0) dt += 2 * PI;
    const int n = 4096;
    double sum = 0;
    for (int i = 0; i < n; ++i) {
        const double t = t0 + dt * (i + 0.5) / n;
        sum += std::hypot(e.rx * std::sin(t), e.ry * std::cos(t));
    }
    return sum * dt / n;
}

}

std::optional<std::string> dimensionKind(const sketch::SketchData& d, const PointPos& pos, const std::vector<std::string>& picked,
                                         const Point2& at, const std::function<Point2(const Point2&)>& view,
                                         double parallelTolDeg) {
    const std::vector<std::string> ids = textAsAnchor(d, picked);
    const std::map<std::string, double> noRadii;
    auto byPosition = [&](const Point2& p, const Point2& q, const char* dflt) -> std::string {
        const Point2 a = view(p), b = view(q);
        const bool inX = at.x() >= std::min(a.x(), b.x()) && at.x() <= std::max(a.x(), b.x());
        const bool inY = at.y() >= std::min(a.y(), b.y()) && at.y() <= std::max(a.y(), b.y());
        if (inX && !inY) return "distanceX";
        if (!inX && inY) return "distanceY";
        return dflt;
    };
    if (ids.size() == 1) {
        const DimGeo g = dimGeo(d, pos, noRadii, ids[0]);
        if (g.projected) return std::nullopt;
        if (g.kind == DimGeo::Kind::Line) {
            const bool axis = std::abs(g.a.x() - g.b.x()) < 1e-9 || std::abs(g.a.y() - g.b.y()) < 1e-9;
            return axis ? std::string("length") : byPosition(g.a, g.b, "length");
        }
        if (g.kind == DimGeo::Kind::Circle) return std::string("diameter");
        if (g.kind == DimGeo::Kind::Arc) return std::string("radius");
        if (const auto* e = d.findEntity(ids[0]); e && sketch::isSplineType(e->type)) return std::string("length");
        if (const auto* e = d.findEntity(ids[0]); e && sketch::isEllipseType(e->type)) {
            const Point2 c = pos(e->center), u(std::cos(e->angle), std::sin(e->angle)), v(-u.y(), u.x());
            const Point2 C = view(c), A = view(c + e->rx * u) - C, B = view(c + e->ry * v) - C, W = at - C;
            const double det = A.x() * B.y() - A.y() * B.x();
            if (std::abs(det) < 1e-12) return std::string("semiMajor");
            const double s = (W.x() * B.y() - W.y() * B.x()) / det, t = (A.x() * W.y() - A.y() * W.x()) / det;
            return std::string(std::abs(s) >= std::abs(t) ? "semiMajor" : "semiMinor");
        }
        return std::nullopt;
    }
    if (ids.size() == 2) {
        for (int i = 0; i < 2; ++i) {
            const auto* sp = d.findEntity(ids[1 - i]);
            if (sp && sketch::isSplineType(sp->type) && std::find(sp->poles.begin(), sp->poles.end(), ids[i]) != sp->poles.end())
                return std::string("weight");
        }
        const DimGeo ga = dimGeo(d, pos, noRadii, ids[0]), gb = dimGeo(d, pos, noRadii, ids[1]);
        for (int i = 0; i < 2; ++i) {
            const auto* sp = d.findEntity(ids[1 - i]);
            const DimGeo& go = i == 0 ? ga : gb;
            if (sp && sketch::isSplineType(sp->type) && (go.kind == DimGeo::Kind::Point || go.kind == DimGeo::Kind::Line)) return std::string("distance");
        }
        if (ga.kind == DimGeo::Kind::None || gb.kind == DimGeo::Kind::None) return std::nullopt;
        if (ga.kind == DimGeo::Kind::Point && gb.kind == DimGeo::Kind::Point) return byPosition(ga.p, gb.p, "distance");
        if (ga.kind == DimGeo::Kind::Line && gb.kind == DimGeo::Kind::Line) {
            const Point2 da = (ga.b - ga.a).normalized(), db = (gb.b - gb.a).normalized();
            const double ang = std::acos(std::clamp(std::abs(da.dot(db)), 0.0, 1.0)) * 180 / PI;
            return ang < parallelTolDeg ? std::string("distance") : std::string("angle");
        }
        return std::string("distance");
    }
    return std::nullopt;
}

std::optional<DimensionPlan> dimensionFor(const sketch::SketchData& d, const PointPos& pos, const std::map<std::string, double>& radii,
                                          const std::vector<std::string>& picked, const std::string& k, const std::optional<Point2>& at) {
    const std::vector<std::string> ids = textAsAnchor(d, picked);
    auto ent = [&](const std::string& id) { return id == "origin" ? nullptr : d.findEntity(id); };
    DimensionPlan out;
    auto signedPair = [&](const std::string& pa, const Point2& a, const std::string& pb, const Point2& b) {
        const Point2 dd = b - a;
        const double v = k == "distanceX" ? dd.x() : dd.y();
        out.refs = v < 0 ? std::vector<std::string>{pb, pa} : std::vector<std::string>{pa, pb};
        out.value = std::abs(v);
    };
    if (k == "weight" && ids.size() == 2) {
        const bool spFirst = ent(ids[0]) && sketch::isSplineType(ent(ids[0])->type);
        const auto* sp = ent(ids[spFirst ? 0 : 1]);
        const std::string pole = ids[spFirst ? 1 : 0];
        if (!sp || !sketch::isSplineType(sp->type)) return std::nullopt;
        const auto it = std::find(sp->poles.begin(), sp->poles.end(), pole);
        if (it == sp->poles.end()) return std::nullopt;
        const size_t i = static_cast<size_t>(it - sp->poles.begin());
        out.refs = {pole, sp->id};
        out.value = sp->weights.size() == sp->poles.size() ? sp->weights[i] : 1.0;
        out.number = true;
        return out;
    }
    if (ids.size() == 1) {
        const auto* e = ent(ids[0]);
        if (!e) return std::nullopt;
        if (k == "length" && sketch::isSplineType(e->type)) {
            const auto len = splineLengthOf(d, pos, *e);
            if (!len) return std::nullopt;
            out.refs = {e->id};
            out.value = *len;
        } else if (k == "length") {
            out.refs = {e->id};
            out.value = (pos(e->p2) - pos(e->p1)).norm();
        } else if (k == "distanceX" || k == "distanceY") {
            signedPair(e->p1, pos(e->p1), e->p2, pos(e->p2));
        } else if (k == "radius" || k == "diameter") {
            const DimGeo g = dimGeo(d, pos, radii, e->id);
            if (!g.curve()) return std::nullopt;
            out.refs = {e->id};
            out.value = k == "diameter" ? 2 * g.r : g.r;
        } else if (k == "semiMajor" || k == "semiMinor" || k == "ellipseAngle") {
            if (!sketch::isEllipseType(e->type)) return std::nullopt;
            out.refs = {e->id};
            if (k == "ellipseAngle") {
                double a = std::fmod(e->angle, PI);
                if (a < 0) a += PI;
                out.value = a;
                out.angle = true;
            } else {
                out.value = k == "semiMajor" ? e->rx : e->ry;
            }
        } else {
            return std::nullopt;
        }
    } else if (ids.size() == 2 && k == "distance" && [&] {
                   for (int i = 0; i < 2; ++i) {
                       const std::string cid = ids[1 - i], oid = ids[i];
                       const auto* ce = ent(cid);
                       if (!ce || !(sketch::isEllipseType(ce->type) || sketch::isSplineType(ce->type))) continue;
                       const DimGeo go = dimGeo(d, pos, radii, oid);
                       const bool spl = sketch::isSplineType(ce->type);
                       if (!(go.kind == DimGeo::Kind::Point || go.kind == DimGeo::Kind::Line || (!spl && go.curve()))) continue;
                       const auto cs = curveSampler(d, pos, cid);
                       if (!cs) return false;
                       std::function<double(const Point2&)> f;
                       if (go.kind == DimGeo::Kind::Point) {
                           f = [p = go.p](const Point2& q) { return (q - p).norm(); };
                       } else if (go.kind == DimGeo::Kind::Line) {
                           const Point2 dv = go.b - go.a;
                           const double len = dv.norm();
                           if (len <= 0) return false;
                           const Point2 ref = spl ? cs->at(0.5 * (cs->lo + cs->hi)) : pos(ce->center);
                           const double sref = (dv.x() * (ref - go.a).y() - dv.y() * (ref - go.a).x()) / len;
                           out.side = sref >= 0 ? 1 : -1;
                           f = [a = go.a, dv, len, side = out.side](const Point2& q) {
                               return side * (dv.x() * (q - a).y() - dv.y() * (q - a).x()) / len;
                           };
                       } else {
                           f = [c = go.c, r = go.r](const Point2& q) { return (q - c).norm() - r; };
                       }
                       out.value = f(cs->at(curveExtremum(*cs, f, false)));
                       out.refs = {oid, cid};
                       out.arc = "near";
                       return out.value > 0;
                   }
                   return false;
               }()) {
    } else if (ids.size() == 2) {
        const std::string a = ids[0], b = ids[1];
        const DimGeo ga = dimGeo(d, pos, radii, a), gb = dimGeo(d, pos, radii, b);
        if (ga.kind == DimGeo::Kind::None || gb.kind == DimGeo::Kind::None) return std::nullopt;
        auto asPoint = [&](const std::string& id, const DimGeo& g) -> std::optional<std::pair<std::string, Point2>> {
            if (g.kind == DimGeo::Kind::Point) return std::pair{id, g.p};
            if ((g.curve() || g.kind == DimGeo::Kind::Ellipse) && !g.centerId.empty()) return std::pair{g.centerId, g.c};
            return std::nullopt;
        };
        if (k == "angle") {
            if (ga.kind != DimGeo::Kind::Line || gb.kind != DimGeo::Kind::Line) return std::nullopt;
            out.refs = {a, b};
            out.angle = true;
            Point2 da = (ga.b - ga.a).normalized(), db = (gb.b - gb.a).normalized();
            const double det = da.x() * db.y() - da.y() * db.x();
            if (at && std::abs(det) > 1e-12) {
                const Point2 p = ga.a, q = gb.a;
                const double t = ((q.x() - p.x()) * db.y() - (q.y() - p.y()) * db.x()) / det;
                const Point2 x = p + t * da, v = *at - x;
                const double sa = (v.x() * db.y() - v.y() * db.x()) / det, sb = (da.x() * v.y() - da.y() * v.x()) / det;
                if (sa < 0) da = -da;
                if (sb < 0) db = -db;
            }
            out.value = std::acos(std::clamp(da.dot(db), -1.0, 1.0));
        } else if (ga.kind == DimGeo::Kind::Line && gb.kind == DimGeo::Kind::Line) {
            const std::set<std::string> axisIds = sketch::axisLines(d);
            auto onAxis = [&](const DimGeo& g, const std::string& id) {
                if (g.construction || axisIds.count(id)) return true;
                const Point2 u = g.b - g.a;
                if (u.norm() < DIAMETRAL_AXIS_TOL) return false;
                for (const auto& e : d.entities) {
                    if (e.type != sketch::EntityType::Line || !axisIds.count(e.id)) continue;
                    const Point2 p1 = pos(e.p1), v = pos(e.p2) - p1;
                    if (v.norm() < DIAMETRAL_AXIS_TOL) continue;
                    const Point2 dv = v.normalized();
                    auto off = [&](const Point2& x) { return std::abs(dv.x() * (x - p1).y() - dv.y() * (x - p1).x()); };
                    if (off(g.a) <= DIAMETRAL_AXIS_TOL && off(g.b) <= DIAMETRAL_AXIS_TOL) return true;
                }
                return false;
            };
            const bool aAxis = onAxis(ga, a), bAxis = !gb.projected && onAxis(gb, b);
            const bool aReal = !ga.projected && !(aAxis && !bAxis && !gb.projected);
            const DimGeo& pl = aReal ? ga : gb;
            const DimGeo& other = aReal ? gb : ga;
            if (pl.projected) {
                out.refs = {a, b};
                out.value = distToLine(0.5 * (ga.a + ga.b), gb.a, gb.b);
            } else {
                out.refs = {pl.p1Id, aReal ? b : a};
                out.value = distToLine(pl.a, other.a, other.b);
            }
        } else if (k == "distance" && (ga.curve() || gb.curve()) && ga.kind != DimGeo::Kind::Ellipse && gb.kind != DimGeo::Kind::Ellipse && [&] {
                       const bool cb = gb.curve();
                       const DimGeo& gc = cb ? gb : ga;
                       const DimGeo& go = cb ? ga : gb;
                       out.refs = {cb ? a : b, cb ? b : a};
                       out.arc = "near";
                       if (ga.curve() && gb.curve()) {
                           const double dc = (ga.c - gb.c).norm();
                           if (dc < std::abs(ga.r - gb.r)) {
                               out.value = std::abs(ga.r - gb.r) - dc;
                               out.arc = "inside";
                               out.side = gb.r > ga.r ? 1 : -1;
                           } else {
                               out.value = dc - ga.r - gb.r;
                           }
                       } else if (go.kind == DimGeo::Kind::Line) {
                           const double dl = distToLine(gc.c, go.a, go.b);
                           out.value = dl - gc.r;
                           if (out.value <= 0 && gc.r - dl > 0) {
                               const Point2 dv = go.b - go.a, w = gc.c - go.a;
                               const double sdc = dv.x() * w.y() - dv.y() * w.x();
                               out.value = gc.r - dl;
                               out.arc = "far";
                               out.side = sdc >= 0 ? -1 : 1;
                           }
                       } else out.value = std::abs((go.p - gc.c).norm() - gc.r);
                       return out.value > 0;
                   }()) {
        } else {
            out.arc.clear();
            out.side = 0;
            const bool la = ga.kind == DimGeo::Kind::Line, lb = gb.kind == DimGeo::Kind::Line;
            if (la || lb) {
                const DimGeo& line = la ? ga : gb;
                const auto other = la ? asPoint(b, gb) : asPoint(a, ga);
                if (!other) return std::nullopt;
                out.refs = {other->first, la ? a : b};
                out.value = distToLine(other->second, line.a, line.b);
            } else {
                const auto pa = asPoint(a, ga), pb = asPoint(b, gb);
                if (!pa || !pb) return std::nullopt;
                if (k == "distanceX" || k == "distanceY") {
                    signedPair(pa->first, pa->second, pb->first, pb->second);
                } else {
                    out.value = (pb->second - pa->second).norm();
                    out.refs = {pa->first, pb->first};
                }
            }
        }
    } else {
        return std::nullopt;
    }
    if (!out.angle && k != "distanceX" && k != "distanceY" && out.value <= 0) return std::nullopt;
    out.reference = !out.refs.empty() && std::all_of(out.refs.begin(), out.refs.end(), [&](const std::string& id) {
        const auto* e = ent(id);
        return id == "origin" || (e && e->type == sketch::EntityType::Projected);
    });
    return out;
}

Json dimensionValueChanges(const sketch::Constraint& c, double current, const std::string& text, double entered) {
    std::string t = text;
    while (!t.empty() && std::isspace(static_cast<unsigned char>(t.front()))) t.erase(t.begin());
    while (!t.empty() && std::isspace(static_cast<unsigned char>(t.back()))) t.pop_back();
    auto absText = [&] {
        if (!t.empty() && t[0] == '-') {
            std::string r = t.substr(1);
            while (!r.empty() && std::isspace(static_cast<unsigned char>(r.front()))) r.erase(r.begin());
            return r;
        }
        return "-(" + t + ")";
    };
    Json ch = {{"id", c.id}};
    if ((c.type == "distanceX" || c.type == "distanceY") && c.refs.size() == 2) {
        const double signedNew = (current < 0 ? -1.0 : 1.0) * entered;
        if (signedNew < 0) ch["refs"] = Json::array({c.refs[1], c.refs[0]});
        ch["value"] = entered < 0 ? absText() : t;
    } else if (c.type == "distance" && c.branch && c.branch->kind == sketch::Branch::Kind::Side && entered < 0) {
        ch["value"] = absText();
        ch["branch"] = Json{{"side", -c.branch->side}};
    } else {
        ch["value"] = t;
    }
    return Json::array({ch});
}

AngleSector angleSector(const Point2& d1, const Point2& d2, double angle, const std::array<int, 2>& signs, bool supplementary) {
    const auto s = supplementary ? drawing::supplementarySector(d1, d2, angle, signs) : drawing::angleSector(d1, d2, angle, signs);
    return AngleSector{s.drawn, s.angle, s.a0, s.phi};
}

Json supplementaryAngleChanges(const sketch::Constraint& c, int sign, bool supplementary, const std::string& plainValue,
                               const std::optional<std::array<double, 2>>& labelOffset) {
    Json ch = {{"id", c.id}, {"branch", Json{{"sign", sign < 0 ? -1 : 1}, {"supplementary", !supplementary}}}};
    if (c.driving.value_or(true) && c.value) {
        static const std::regex plain(R"(^\s*[+]?[0-9.]+(e[+-]?[0-9]+)?\s*(deg|rad)?\s*$)");
        ch["value"] = std::regex_match(*c.value, plain) ? plainValue : "180 deg - (" + *c.value + ")";
    }
    if (labelOffset) ch["labelOffset"] = Json::array({(*labelOffset)[0], (*labelOffset)[1]});
    return Json::array({ch});
}

std::vector<std::string> applicableConstraints(const sketch::SketchData& d, const std::vector<std::string>& selected) {
    int points = 0, lines = 0, circles = 0, arcs = 0, ellipses = 0, ellipseArcs = 0, splines = 0, closedSplines = 0;
    for (const auto& id : textAsAnchor(d, selected)) {
        if (id == "origin") {
            ++points;
            continue;
        }
        const auto* e = d.findEntity(id);
        if (!e) continue;
        sketch::EntityType t = e->type;
        if (t == sketch::EntityType::Projected) {
            const auto it = d.projections.find(id);
            if (it == d.projections.end()) continue;
            switch (it->second.kind) {
                case sketch::Projection::Kind::Point: t = sketch::EntityType::Point; break;
                case sketch::Projection::Kind::Line: t = sketch::EntityType::Line; break;
                case sketch::Projection::Kind::Circle: t = sketch::EntityType::Circle; break;
                case sketch::Projection::Kind::Arc: t = sketch::EntityType::Arc; break;
                case sketch::Projection::Kind::Ellipse: t = sketch::EntityType::Ellipse; break;
                case sketch::Projection::Kind::EllipseArc: t = sketch::EntityType::EllipseArc; break;
                case sketch::Projection::Kind::Spline: t = sketch::EntityType::BSpline; break;
            }
        }
        if (t == sketch::EntityType::Point) ++points;
        else if (t == sketch::EntityType::Line) ++lines;
        else if (t == sketch::EntityType::Circle) ++circles;
        else if (t == sketch::EntityType::Arc) ++arcs;
        else if (sketch::isEllipseType(t)) ++ellipses, ellipseArcs += t == sketch::EntityType::EllipseArc;
        else if (sketch::isSplineType(t)) {
            ++splines;
            closedSplines += e->type != sketch::EntityType::Projected && e->periodic;
        }
    }
    const int curves = circles + arcs, n = points + lines + curves + ellipses + splines;
    std::vector<std::string> out;
    auto fixAvailable = [&] { return !fixTargets(d, selected).empty(); };
    if (n == 0) {
        if (fixAvailable()) out.push_back("fix");
        return out;
    }
    if (splines > 0) {
        if (eachWithFirst(d, "coincident", textAsAnchor(d, selected))) out.push_back("coincident");
        if ((n == 2 && points == 0) || (n == 3 && points == 1)) out.push_back("tangent"), out.push_back("curvature");
        if (n >= 2 && points == 0 && circles == 0 && ellipses == ellipseArcs && closedSplines == 0) out.push_back("pathLength");
        if (fixAvailable()) out.push_back("fix");
        return out;
    }
    const auto ents = textAsAnchor(d, selected);
    if (eachWithFirst(d, "coincident", ents)) out.push_back("coincident");
    const bool onlyLines = lines == n;
    if (eachWithFirst(d, "horizontal", ents)) {
        out.push_back("horizontal");
        out.push_back("vertical");
    }
    if (onlyLines && lines >= 2) out.push_back("parallel");
    if (onlyLines && lines == 2) out.push_back("perpendicular");
    if (onlyLines && lines == 2) out.push_back("collinear");
    if (n == 2 && ((lines == 1 && curves == 1) || curves == 2 || (lines == 1 && ellipses == 1) || (curves == 1 && ellipses == 1) ||
                   ellipses == 2))
        out.push_back("tangent");
    if ((onlyLines && lines >= 2) || (curves == n && curves >= 2) || (ellipses == n && ellipses >= 2)) out.push_back("equal");
    if (curves + ellipses == n && n >= 2) out.push_back("concentric");
    if (curves == n && curves >= 2) out.push_back("coradial");
    if (n == 2 && points == 1 && (lines == 1 || arcs == 1)) out.push_back("midpoint");
    if (n == 3 && points == 1 && lines + curves + ellipses == 2) out.push_back("intersection");
    if (n >= 2 && points == 0 && circles == 0 && ellipses == ellipseArcs) out.push_back("pathLength");
    if ((n == 3 && lines == 1 && (points == 2 || ellipses == 2)) || symmetricCurveItems(d, ents)) out.push_back("symmetric");
    if (fixAvailable()) out.push_back("fix");
    return out;
}

namespace {

using Seg = std::pair<Point2, Point2>;

constexpr int LAYOUT_CIRCLE_SEGMENTS = 48;
constexpr double LAYOUT_EXTENT_TEXT = 40;
constexpr double LAYOUT_CHAR_RATIO = 0.6;
constexpr double LAYOUT_PAD = 0.5;
constexpr double LAYOUT_ROW = 2;
constexpr double LAYOUT_OVERSHOOT = 0.2;
constexpr double LAYOUT_DEFAULT_OFFSET = 0.75;
constexpr double W_RECT_RECT = 1000, W_DIM = 100, W_RECT_GEOM = 10, W_LINE_GEOM = 1, W_FAR = 0.01, W_OUTSIDE = 0.005;
constexpr double W_DIST = 0.05, W_EXT_GEOM = 0.2;
constexpr int LAYOUT_MAX_ROWS = 40;

using geom2::cross2;

bool segsCross(const Seg& s, const Seg& t, double eps) {
    const Point2 r = s.second - s.first, q = t.second - t.first, w = t.first - s.first;
    const double lr = r.norm(), lq = q.norm();
    if (lr <= eps || lq <= eps) return false;
    const Point2 ur = r / lr, uq = q / lq;
    if (std::abs(cross2(ur, uq)) < 1e-9) {
        if (std::abs(cross2(ur, w)) > eps) return false;
        double b0 = ur.dot(t.first - s.first), b1 = ur.dot(t.second - s.first);
        if (b0 > b1) std::swap(b0, b1);
        return std::min(lr, b1) - std::max(0.0, b0) > eps;
    }
    const double den = cross2(r, q);
    const double tt = cross2(w, q) / den, uu = cross2(w, r) / den;
    const double er = eps / lr, eq = eps / lq;
    return tt > er && tt < 1 - er && uu > eq && uu < 1 - eq;
}

bool segHitsRect(const Seg& s, const Point2& lo, const Point2& hi, double eps) {
    double t0 = 0, t1 = 1;
    const Point2 d = s.second - s.first;
    auto clip = [&](double p, double q) {
        if (std::abs(p) < 1e-15) return q >= 0;
        const double r = q / p;
        if (p < 0) {
            if (r > t1) return false;
            t0 = std::max(t0, r);
        } else {
            if (r < t0) return false;
            t1 = std::min(t1, r);
        }
        return true;
    };
    if (!clip(-d.x(), s.first.x() - lo.x()) || !clip(d.x(), hi.x() - s.first.x()) || !clip(-d.y(), s.first.y() - lo.y()) ||
        !clip(d.y(), hi.y() - s.first.y()))
        return false;
    return (t1 - t0) * d.norm() > eps;
}

bool rectsOverlap(const DimFootprint& a, const DimFootprint& b, double eps) {
    return std::min(a.hi.x(), b.hi.x()) - std::max(a.lo.x(), b.lo.x()) > eps &&
           std::min(a.hi.y(), b.hi.y()) - std::max(a.lo.y(), b.lo.y()) > eps;
}

std::optional<Point2> posOf(const sketch::SolvedState& st, const std::string& id) {
    if (id == "origin") return Point2(0, 0);
    if (auto it = st.points.find(id); it != st.points.end()) return it->second;
    return std::nullopt;
}

std::optional<Seg> lineOf(const sketch::SketchData& d, const sketch::SolvedState& st, const std::string& id) {
    const auto* e = d.findEntity(id);
    if (!e) return std::nullopt;
    if (e->type == sketch::EntityType::Line) {
        auto a = posOf(st, e->p1), b = posOf(st, e->p2);
        if (a && b) return Seg{*a, *b};
    }
    if (e->type == sketch::EntityType::Projected)
        if (auto it = d.projections.find(id); it != d.projections.end() && it->second.kind == sketch::Projection::Kind::Line)
            return Seg{Point2(it->second.x1, it->second.y1), Point2(it->second.x2, it->second.y2)};
    return std::nullopt;
}

std::optional<std::pair<Point2, double>> curveOf(const sketch::SketchData& d, const sketch::SolvedState& st, const std::string& id) {
    const auto* e = d.findEntity(id);
    if (!e) return std::nullopt;
    if (e->type == sketch::EntityType::Circle) {
        auto c = posOf(st, e->center);
        if (!c) return std::nullopt;
        auto it = st.radii.find(id);
        return std::pair{*c, it != st.radii.end() ? it->second : e->r};
    }
    if (e->type == sketch::EntityType::Arc) {
        auto c = posOf(st, e->center), s = posOf(st, e->start);
        if (c && s) return std::pair{*c, (*s - *c).norm()};
    }
    if (e->type == sketch::EntityType::Projected)
        if (auto it = d.projections.find(id);
            it != d.projections.end() && (it->second.kind == sketch::Projection::Kind::Arc || it->second.kind == sketch::Projection::Kind::Circle))
            return std::pair{Point2(it->second.cx, it->second.cy), it->second.r};
    return std::nullopt;
}

std::optional<Point2> anchorOf(const sketch::SketchData& d, const sketch::SolvedState& st, const std::string& id) {
    if (auto p = posOf(st, id)) return p;
    if (auto l = lineOf(d, st, id)) return Point2((l->first + l->second) / 2);
    if (auto c = curveOf(d, st, id)) return c->first;
    if (auto it = d.projections.find(id); it != d.projections.end() && it->second.kind == sketch::Projection::Kind::Point)
        return Point2(it->second.px, it->second.py);
    return std::nullopt;
}

}

std::optional<Point2> dimensionAnchor(const sketch::SketchData& d, const sketch::SolvedState& st, const sketch::Constraint& c) {
    auto refAnchor = [&](const std::string& id) -> std::optional<Point2> {
        if (auto a = anchorOf(d, st, id)) return a;
        const auto* e = d.findEntity(id);
        if (!e) return std::nullopt;
        if (sketch::isEllipseType(e->type)) return posOf(st, e->center);
        if (e->type == sketch::EntityType::Text) return posOf(st, e->center);
        if (sketch::isSplineType(e->type) && !e->poles.empty()) {
            Point2 sum(0, 0);
            for (const auto& q : e->poles) {
                const auto p = posOf(st, q);
                if (!p) return std::nullopt;
                sum += *p;
            }
            return Point2(sum / double(e->poles.size()));
        }
        return std::nullopt;
    };
    if (c.refs.empty()) return std::nullopt;
    if (c.type == "weight") return refAnchor(c.refs[0]);
    Point2 sum(0, 0);
    for (const auto& r : c.refs) {
        const auto a = refAnchor(r);
        if (!a) return std::nullopt;
        sum += *a;
    }
    return Point2(sum / double(c.refs.size()));
}

std::optional<Point2> dimensionLabelPoint(const sketch::SketchData& d, const sketch::SolvedState& st, const sketch::Constraint& c) {
    if (!c.labelOffset) return std::nullopt;
    const auto a = dimensionAnchor(d, st, c);
    if (!a) return std::nullopt;
    return Point2(*a + Point2((*c.labelOffset)[0], (*c.labelOffset)[1]));
}

std::optional<std::array<double, 2>> labelOffsetFor(const sketch::SketchData& d, const sketch::SolvedState& st, const sketch::Constraint& c,
                                                    const Point2& label) {
    const auto a = dimensionAnchor(d, st, c);
    if (!a) return std::nullopt;
    return std::array<double, 2>{label.x() - a->x(), label.y() - a->y()};
}

namespace {

int dimTextChars(const sketch::Constraint& c) {
    std::string v = c.value.value_or("0");
    if (auto sp = v.find(' '); sp != std::string::npos) v = v.substr(0, sp);
    bool number = !v.empty();
    for (char ch : v) number = number && (std::isdigit(static_cast<unsigned char>(ch)) || ch == '.' || ch == '-' || ch == '+' || ch == 'e');
    int n = number ? static_cast<int>(v.size()) : 6;
    if (number && v[0] == '-') --n;
    if (c.type == "radius" || c.type == "diameter" || c.type == "arcLength" || c.type == "arcAngle" || c.type == "pathLength" || c.diametral)
        ++n;
    if (sketch::isAngleDimension(c.type)) ++n;
    if (!c.driving.value_or(true)) n += 2;
    return std::max(n, 1);
}

struct Box {
    Point2 lo{0, 0}, hi{0, 0};
    void add(const Point2& p) { lo = lo.cwiseMin(p), hi = hi.cwiseMax(p); }
};

Box sketchBox(const sketch::SketchData& d, const sketch::SolvedState& st);

}

std::vector<std::pair<Point2, Point2>> geometrySegments(const sketch::SketchData& d, const sketch::SolvedState& st) {
    std::vector<Seg> out;
    auto arc = [&](const Point2& c, double r, double a0, double sweep) {
        const int n = std::max(2, static_cast<int>(std::ceil(LAYOUT_CIRCLE_SEGMENTS * sweep / (2 * PI))));
        for (int i = 0; i < n; ++i) {
            const double u = a0 + sweep * i / n, v = a0 + sweep * (i + 1) / n;
            out.push_back({c + r * Point2(std::cos(u), std::sin(u)), c + r * Point2(std::cos(v), std::sin(v))});
        }
    };
    auto ccwSweep = [](const Point2& c, const Point2& s, const Point2& e) {
        const double a0 = angleOf(c, s);
        return std::pair{a0, geom2::ccwSweepPositive(a0, angleOf(c, e))};
    };
    for (const auto& e : d.entities) {
        if (e.type == sketch::EntityType::Line) {
            if (auto l = lineOf(d, st, e.id)) out.push_back(*l);
        } else if (e.type == sketch::EntityType::Circle) {
            if (auto c = curveOf(d, st, e.id)) arc(c->first, c->second, 0, 2 * PI);
        } else if (e.type == sketch::EntityType::Arc) {
            auto c = posOf(st, e.center), s = posOf(st, e.start), en = posOf(st, e.end);
            if (c && s && en) {
                const auto [a0, sw] = ccwSweep(*c, *s, *en);
                arc(*c, (*s - *c).norm(), a0, sw);
            }
        } else if (e.type == sketch::EntityType::Projected) {
            auto it = d.projections.find(e.id);
            if (it == d.projections.end()) continue;
            const auto& p = it->second;
            if (p.kind == sketch::Projection::Kind::Line) {
                out.push_back({Point2(p.x1, p.y1), Point2(p.x2, p.y2)});
            } else if (p.kind == sketch::Projection::Kind::Circle) {
                arc(Point2(p.cx, p.cy), p.r, 0, 2 * PI);
            } else if (p.kind == sketch::Projection::Kind::Arc) {
                const auto [a0, sw] = ccwSweep(Point2(p.cx, p.cy), Point2(p.sx, p.sy), Point2(p.ex, p.ey));
                arc(Point2(p.cx, p.cy), p.r, a0, sw);
            } else if (sketch::isEllipseProjection(p.kind) || p.kind == sketch::Projection::Kind::Spline) {
                const auto q = sketch::projectionPoints(p, LAYOUT_CIRCLE_SEGMENTS);
                for (size_t i = 0; i + 1 < q.size(); ++i) out.push_back({q[i], q[i + 1]});
            }
        }
    }
    return out;
}

namespace {

Box sketchBox(const sketch::SketchData& d, const sketch::SolvedState& st) {
    Box b;
    for (const auto& s : geometrySegments(d, st)) b.add(s.first), b.add(s.second);
    for (const auto& e : d.entities)
        if (auto p = posOf(st, e.id)) b.add(*p);
    return b;
}

}

FullyDefineLayout resolvedLayout(const sketch::SketchData& d, const sketch::SolvedState& st, const FullyDefineLayout& m) {
    FullyDefineLayout r = m;
    if (r.textHeight <= 0) {
        const Box b = sketchBox(d, st);
        r.textHeight = std::max({b.hi.x() - b.lo.x(), b.hi.y() - b.lo.y(), 1.0}) / LAYOUT_EXTENT_TEXT;
    }
    if (r.charWidth <= 0) r.charWidth = LAYOUT_CHAR_RATIO * r.textHeight;
    return r;
}

std::optional<DimFootprint> dimensionFootprint(const sketch::SketchData& d, const sketch::SolvedState& st, const sketch::Constraint& c,
                                               const Point2& L, const FullyDefineLayout& m) {
    if (!sketch::isDimensionType(c.type)) return std::nullopt;
    const double h = m.textHeight, w = dimTextChars(c) * m.charWidth + LAYOUT_PAD * h;
    DimFootprint fp;
    fp.lo = L - Point2(w / 2, h / 2), fp.hi = L + Point2(w / 2, h / 2);
    const double eps = 1e-9 * std::max(1.0, h);
    auto unit = [](const Point2& v, const Point2& def) {
        const double l = v.norm();
        return l > 0 ? Point2(v / l) : def;
    };
    const auto& t = c.type;
    if (t == "length" || t == "distance" || t == "distanceX" || t == "distanceY") {
        std::optional<Point2> A, B;
        if (t == "length") {
            if (auto l = c.refs.empty() ? std::nullopt : lineOf(d, st, c.refs[0])) A = l->first, B = l->second;
        } else if (c.refs.size() == 2) {
            A = anchorOf(d, st, c.refs[0]);
            const auto l = lineOf(d, st, c.refs[1]);
            if (l && A && !lineOf(d, st, c.refs[0])) {
                const Point2 dv = l->second - l->first;
                B = dv.squaredNorm() > 0 ? Point2(l->first + (*A - l->first).dot(dv) / dv.squaredNorm() * dv) : l->first;
            } else {
                B = anchorOf(d, st, c.refs[1]);
            }
        }
        if (!A || !B) return std::nullopt;
        Point2 u = unit(*B - *A, Point2(1, 0));
        if (t == "distanceX") u = Point2(1, 0);
        if (t == "distanceY") u = Point2(0, 1);
        const Point2 n(-u.y(), u.x());
        const Point2 A2 = *A + n * n.dot(L - *A), B2 = *B + n * n.dot(L - *B);
        for (const auto& [from, to] : {std::pair{*A, A2}, std::pair{*B, B2}})
            if ((to - from).norm() > eps) fp.extension.push_back({from, to + unit(to - from, n) * (LAYOUT_OVERSHOOT * h)});
        fp.dimension.push_back({A2, B2});
        const Point2 ub = unit(B2 - A2, u);
        const double sl = (L - A2).dot(ub), total = (B2 - A2).norm();
        if (sl < 0) fp.dimension.push_back({A2, A2 + ub * sl});
        if (sl > total) fp.dimension.push_back({B2, A2 + ub * sl});
        return fp;
    }
    if (t == "radius" || t == "diameter") {
        auto cc = c.refs.empty() ? std::nullopt : curveOf(d, st, c.refs[0]);
        if (!cc) return std::nullopt;
        const Point2 C = cc->first;
        const double r = cc->second;
        const Point2 v = unit(L - C, Point2(1, 0));
        if (t == "radius") fp.dimension.push_back({C, L});
        else fp.dimension.push_back({C - v * r, (L - C).norm() > r ? L : Point2(C + v * r)});
        return fp;
    }
    return fp;
}

std::vector<Point2> layoutDimensionLabels(const sketch::SketchData& d, const sketch::SolvedState& st,
                                          const std::vector<sketch::Constraint>& added, const FullyDefineLayout& m0) {
    const FullyDefineLayout m = resolvedLayout(d, st, m0);
    const double h = m.textHeight, eps = 1e-9 * std::max(1.0, h);
    const std::vector<Seg> geom = geometrySegments(d, st);
    const Box box = sketchBox(d, st);
    std::vector<DimFootprint> placed;
    for (const auto& c : d.constraints) {
        if (!sketch::isDimensionType(c.type)) continue;
        Point2 L;
        if (const auto lp = dimensionLabelPoint(d, st, c)) {
            L = *lp;
        } else {
            Point2 s(0, 0);
            int n = 0;
            for (const auto& r : c.refs)
                if (auto a = anchorOf(d, st, r)) s += *a, ++n;
            L = (n ? Point2(s / n) : s) + Point2(LAYOUT_DEFAULT_OFFSET * h, LAYOUT_DEFAULT_OFFSET * h);
        }
        if (auto fp = dimensionFootprint(d, st, c, L, m)) placed.push_back(*fp);
    }
    struct BB {
        Point2 lo, hi;
        bool meets(const BB& o, double e) const {
            return lo.x() <= o.hi.x() + e && o.lo.x() <= hi.x() + e && lo.y() <= o.hi.y() + e && o.lo.y() <= hi.y() + e;
        }
    };
    auto bbOfSeg = [](const Seg& s) {
        return BB{Point2(std::min(s.first.x(), s.second.x()), std::min(s.first.y(), s.second.y())),
                  Point2(std::max(s.first.x(), s.second.x()), std::max(s.first.y(), s.second.y()))};
    };
    auto bbOf = [&](const DimFootprint& fp) {
        BB b{fp.lo, fp.hi};
        for (const auto* set : {&fp.dimension, &fp.extension})
            for (const auto& s : *set) {
                const BB sb = bbOfSeg(s);
                b.lo = b.lo.cwiseMin(sb.lo), b.hi = b.hi.cwiseMax(sb.hi);
            }
        return b;
    };
    std::vector<BB> geomBB;
    for (const auto& g : geom) geomBB.push_back(bbOfSeg(g));
    std::vector<BB> placedBB;
    for (const auto& p : placed) placedBB.push_back(bbOf(p));
    auto cost = [&](const DimFootprint& fp, double bound) {
        double k = 0;
        const BB fb = bbOf(fp);
        for (size_t pi = 0; pi < placed.size() && k < bound; ++pi) {
            const auto& p = placed[pi];
            if (!fb.meets(placedBB[pi], eps)) continue;
            if (rectsOverlap(fp, p, eps)) k += W_RECT_RECT;
            for (const auto* set : {&fp.dimension, &fp.extension})
                for (const auto& s : *set) k += segHitsRect(s, p.lo, p.hi, eps) ? W_DIM : 0;
            for (const auto* set : {&p.dimension, &p.extension})
                for (const auto& s : *set) k += segHitsRect(s, fp.lo, fp.hi, eps) ? W_DIM : 0;
            for (const auto& s : fp.dimension) {
                for (const auto& t : p.dimension) k += segsCross(s, t, eps) ? W_DIM : 0;
                for (const auto& t : p.extension) k += segsCross(s, t, eps) ? W_DIM : 0;
            }
            for (const auto& s : fp.extension)
                for (const auto& t : p.dimension) k += segsCross(s, t, eps) ? W_DIM : 0;
        }
        for (size_t gi = 0; gi < geom.size() && k < bound; ++gi) {
            const auto& g = geom[gi];
            if (!fb.meets(geomBB[gi], eps)) continue;
            if (segHitsRect(g, fp.lo, fp.hi, eps)) k += W_RECT_GEOM;
            for (const auto& s : fp.dimension) k += segsCross(s, g, eps) ? W_LINE_GEOM : 0;
            for (const auto& s : fp.extension) k += segsCross(s, g, eps) ? W_LINE_GEOM + W_EXT_GEOM : 0;
        }
        return k;
    };
    struct AxisDim {
        bool X;
        Point2 a, b;
    };
    auto axisDim = [&](const sketch::Constraint& c) -> std::optional<AxisDim> {
        if ((c.type == "distanceX" || c.type == "distanceY") && c.refs.size() == 2) {
            auto a = anchorOf(d, st, c.refs[0]), b = anchorOf(d, st, c.refs[1]);
            if (a && b) return AxisDim{c.type == "distanceX", *a, *b};
        } else if (c.type == "length" && c.refs.size() == 1) {
            if (auto l = lineOf(d, st, c.refs[0])) {
                const Point2 dv = l->second - l->first;
                const double tol = 1e-9 * std::max(1.0, dv.norm());
                if (std::abs(dv.y()) <= tol) return AxisDim{true, l->first, l->second};
                if (std::abs(dv.x()) <= tol) return AxisDim{false, l->first, l->second};
            }
        }
        return std::nullopt;
    };
    auto group = [&](const sketch::Constraint& c) {
        const auto ad = axisDim(c);
        return ad ? (ad->X ? 0 : 1) : 2;
    };
    auto span = [&](const sketch::Constraint& c) {
        const auto ad = axisDim(c);
        if (!ad) return 0.0;
        return ad->X ? std::abs(ad->b.x() - ad->a.x()) : std::abs(ad->b.y() - ad->a.y());
    };
    std::vector<size_t> order(added.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](size_t i, size_t j) {
        const int gi = group(added[i]), gj = group(added[j]);
        if (gi != gj) return gi < gj;
        return span(added[i]) < span(added[j]) - eps;
    });
    double wmaxY = 2 * h;
    for (const auto& c : added)
        if (group(c) == 1) wmaxY = std::max(wmaxY, dimTextChars(c) * m.charWidth + LAYOUT_PAD * h);
    const int rows = std::min(m0.maxRows > 0 ? m0.maxRows : LAYOUT_MAX_ROWS, 2 * static_cast<int>(added.size()) + 4);
    std::vector<Point2> out(added.size(), Point2::Zero());
    for (size_t idx : order) {
        const auto& c = added[idx];
        const double w = dimTextChars(c) * m.charWidth + LAYOUT_PAD * h;
        struct Cand {
            Point2 at;
            double penalty;
        };
        std::vector<Cand> cands;
        if (const auto ad = axisDim(c)) {
            const bool X = ad->X;
            const Point2* a = &ad->a;
            const Point2* b = &ad->b;
            const double lo = X ? std::min(a->x(), b->x()) : std::min(a->y(), b->y());
            const double hi = X ? std::max(a->x(), b->x()) : std::max(a->y(), b->y());
            const double along = X ? w : h;
            const std::array<std::pair<double, double>, 3> alongPos{
                {{(lo + hi) / 2, 0.0}, {hi + along / 2 + h, W_OUTSIDE}, {lo - along / 2 - h, W_OUTSIDE}}};
            const double aLo = X ? std::min(a->y(), b->y()) : std::min(a->x(), b->x());
            const double aHi = X ? std::max(a->y(), b->y()) : std::max(a->x(), b->x());
            const double bLo = X ? box.lo.y() : box.lo.x(), bHi = X ? box.hi.y() : box.hi.x();
            auto offset = [&](int k) { return X ? LAYOUT_ROW * h * (k + 1) : (h + wmaxY / 2) + k * (wmaxY + h); };
            auto addRow = [&](double across, double pen) {
                const double dist = across < aLo ? aLo - across : across > aHi ? across - aHi : 0.0;
                for (const auto& [p, pa] : alongPos) cands.push_back({X ? Point2(p, across) : Point2(across, p), pen + pa + W_DIST * dist / h});
            };
            if (m0.besideElement && std::find(c.refs.begin(), c.refs.end(), "origin") != c.refs.end()) {
                const Point2& e = a->norm() <= b->norm() ? *b : *a;
                const double eA = X ? e.y() : e.x();
                for (int k = 0; k < rows; ++k)
                    for (int side : {-1, 1})
                        if (const double across = eA + side * offset(k); across > aLo && across < aHi) addRow(across, W_FAR * k);
            }
            for (int k = 0; k < rows; ++k) {
                if (aLo - offset(k) > bLo) addRow(aLo - offset(k), W_FAR * k);
                if (aHi + offset(k) < bHi) addRow(aHi + offset(k), W_FAR * k);
            }
            for (int k = 0; k < rows; ++k)
                for (int side : {-1, 1}) addRow(side < 0 ? bLo - offset(k) : bHi + offset(k), W_FAR * k);
        } else if ((c.type == "radius" || c.type == "diameter") && !c.refs.empty()) {
            if (auto cc = curveOf(d, st, c.refs[0]))
                for (int k = 0; k < 4; ++k)
                    for (int j = 0; j < 8; ++j) {
                        const double ang = PI / 4 + j * PI / 4, dist = cc->second + h + w / 2 + k * LAYOUT_ROW * h;
                        cands.push_back({cc->first + dist * Point2(std::cos(ang), std::sin(ang)), W_FAR * k});
                    }
        }
        if (cands.empty()) {
            Point2 s(0, 0);
            int n = 0;
            for (const auto& r : c.refs)
                if (auto p = anchorOf(d, st, r)) s += *p, ++n;
            const Point2 mid = n ? Point2(s / n) : s;
            for (int k = 0; k < 4; ++k)
                for (int j = 0; j < 8; ++j) {
                    const double ang = PI / 4 + j * PI / 4, dist = h + w / 2 + k * LAYOUT_ROW * h;
                    cands.push_back({mid + dist * Point2(std::cos(ang), std::sin(ang)), W_FAR * k});
                }
        }
        double best = std::numeric_limits<double>::infinity();
        Point2 bestAt = cands.front().at;
        std::optional<DimFootprint> bestFp;
        for (const auto& cd : cands) {
            if (cd.penalty >= best) continue;
            const auto fp = dimensionFootprint(d, st, c, cd.at, m);
            if (!fp) continue;
            const double k = cost(*fp, best - cd.penalty) + cd.penalty;
            if (k < best) best = k, bestAt = cd.at, bestFp = fp;
        }
        out[idx] = bestAt;
        if (bestFp) placed.push_back(*bestFp), placedBB.push_back(bbOf(*bestFp));
    }
    return out;
}

std::optional<std::pair<Point2, Point2>> patternAxis(const sketch::SketchData& d, const std::string& id) {
    return sketch::patternAxisSegment(d, id);
}

Json groupAddItems(const std::vector<sketch::GroupItem>& items, std::map<std::string, std::string>* byRole) {
    std::map<std::string, std::string> temp, roles;
    int n = 1;
    for (const auto& it : items)
        if (it.entity) temp[it.entity->id] = roles[it.role] = "t" + std::to_string(n++);
    std::function<void(Json&)> fix = [&](Json& j) {
        if (j.is_string()) {
            const std::string v = j.get<std::string>();
            if (const auto f = temp.find(v); f != temp.end()) j = f->second;
            else if (v.rfind('@', 0) == 0 && roles.count(v.substr(1))) j = roles.at(v.substr(1));
        } else if (j.is_array() || j.is_object()) {
            for (auto& x : j) fix(x);
        }
    };
    Json out = Json::array();
    for (const auto& it : items) {
        if (!it.entity && !it.constraint) continue;
        Json j = it.entity ? doc::entityToJsonValue(*it.entity) : doc::constraintToJsonValue(*it.constraint);
        j.erase("id");
        fix(j);
        if (it.entity) j["id"] = temp.at(it.entity->id);
        out.push_back(std::move(j));
    }
    if (byRole) *byRole = std::move(roles);
    return out;
}

Result<std::vector<sketch::GroupItem>> groupItems(const sketch::SketchData& d, const std::string& type,
                                                  const std::vector<std::string>& sources, const Json& params,
                                                  const expr::DocumentUnits& units, const expr::Env& env) {
    return generateGroup(d, type, sources, params, units, env, "", nullptr);
}

CornerFind findCorner(const sketch::SketchData& d, const std::string& point) {
    CornerFind out;
    const auto* pe = d.findEntity(point);
    if (!pe || pe->type != sketch::EntityType::Point) {
        out.problem = "not a point";
        return out;
    }
    const auto members = sketch::CoincidenceClusters(d).members(point);
    const std::set<std::string> cluster(members.begin(), members.end());
    for (const auto& e : d.entities)
        if (cluster.count(e.id)) out.cluster.push_back(e.id);
    bool otherCurve = false;
    std::vector<std::pair<std::string, std::string>> sides;
    for (const auto& e : d.entities) {
        if (e.construction) continue;
        if (sketch::curveKinds(sketch::SketchOp::FilletSide).entities.count(e.type) && !(sketch::isSplineType(e.type) && e.periodic)) {
            const bool spl = sketch::isSplineType(e.type);
            if (spl && e.poles.size() < 2) continue;
            const std::string e1 = spl ? e.poles.front() : e.p1, e2 = spl ? e.poles.back() : e.p2;
            const bool a = cluster.count(e1) > 0, b = cluster.count(e2) > 0;
            if (a && b) continue;
            if (a || b) {
                sides.emplace_back(e.id, a ? e1 : e2);
                if (spl) out.splines.insert(e.id);
            }
        } else if (e.type != sketch::EntityType::Point && e.type != sketch::EntityType::Text) {
            std::vector<std::string> ends{e.p1, e.p2, e.start, e.end};
            if (!e.poles.empty() && !e.periodic) ends.push_back(e.poles.front()), ends.push_back(e.poles.back());
            for (const auto& r : ends)
                if (!r.empty() && cluster.count(r)) otherCurve = true;
        }
    }
    out.lines = int(sides.size());
    std::stable_partition(sides.begin(), sides.end(), [&](const auto& s) { return s.second == point; });
    if (sides.size() == 2 && !otherCurve) {
        out.l1 = sides[0].first, out.p = sides[0].second;
        out.l2 = sides[1].first, out.q = sides[1].second;
        return out;
    }
    out.problem = sides.size() > 2 ? "many lines" : otherCurve ? "not lines" : sides.empty() ? "no lines" : "one line";
    return out;
}

std::optional<EqualMatch> equalTarget(const sketch::SketchData& d, const sketch::SolvedState& st, bool radius, double value, double absTol,
                                      const std::set<std::string>& exclude, const std::optional<Point2>& dir, double dirTolRad) {
    auto P = [&](const std::string& id) { return sketch::pointPos(d, id, &st); };
    std::optional<EqualMatch> best;
    double bestDiff = absTol;
    for (const auto& e : d.entities) {
        if (exclude.count(e.id)) continue;
        std::optional<double> v;
        if (radius && e.type == sketch::EntityType::Circle) {
            const auto it = st.radii.find(e.id);
            v = it != st.radii.end() ? it->second : e.r;
        } else if (radius && e.type == sketch::EntityType::Arc) {
            if (auto c = P(e.center), a = P(e.start); c && a) v = (*a - *c).norm();
        } else if (!radius && e.type == sketch::EntityType::Line) {
            if (auto a = P(e.p1), b = P(e.p2); a && b) {
                v = (*b - *a).norm();
                if (dir && *v > 0 && std::abs(geom2::cross2(*dir, *b - *a)) > std::sin(dirTolRad) * dir->norm() * *v) v.reset();
            }
        }
        if (!v || *v <= 0) continue;
        const double diff = std::abs(value - *v);
        if (diff <= bestDiff && (!best || diff < bestDiff)) best = EqualMatch{e.id, *v}, bestDiff = diff;
    }
    return best;
}

std::optional<double> neighborFilletRadius(const sketch::SketchData& d, const sketch::SolvedState& st, const std::string& point) {
    const CornerFind corner = findCorner(d, point);
    if (!corner.problem.empty()) return std::nullopt;
    auto P = [&](const std::string& id) { return sketch::pointPos(d, id, &st).value_or(Point2::Zero()); };
    const sketch::CoincidenceClusters clusters(d);
    auto root = [&](const std::string& x) { return clusters.root(x); };
    std::vector<const sketch::Entity*> curves;
    for (const auto& e : d.entities)
        if (!e.construction && (e.type == sketch::EntityType::Line || e.type == sketch::EntityType::Arc)) curves.push_back(&e);
    auto ends = [](const sketch::Entity& e) {
        return e.type == sketch::EntityType::Line ? std::array<std::string, 2>{e.p1, e.p2} : std::array<std::string, 2>{e.start, e.end};
    };
    std::set<std::string> reached{root(corner.p)}, inComponent;
    for (bool grown = true; grown;) {
        grown = false;
        for (const auto* c : curves) {
            if (inComponent.count(c->id)) continue;
            const auto en = ends(*c);
            if (!reached.count(root(en[0])) && !reached.count(root(en[1]))) continue;
            inComponent.insert(c->id);
            reached.insert(root(en[0])), reached.insert(root(en[1]));
            grown = true;
        }
    }
    const Point2 at = P(point);
    std::optional<double> best;
    double bestDist = std::numeric_limits<double>::infinity();
    for (const auto* c : curves) {
        if (c->type != sketch::EntityType::Arc || !inComponent.count(c->id)) continue;
        const Point2 o = P(c->center), a = P(c->start) - o, b = P(c->end) - o;
        const double r = a.norm();
        if (r <= 0) continue;
        double a0 = std::atan2(a.y(), a.x()), sw = geom2::ccwSweepPositive(a0, std::atan2(b.y(), b.x()));
        const Point2 mid = o + r * Point2(std::cos(a0 + sw / 2), std::sin(a0 + sw / 2));
        const double dd = (mid - at).norm();
        if (dd < bestDist) bestDist = dd, best = r;
    }
    return best;
}

std::string tangentAtJoin(const sketch::SketchData& d, const sketch::SolvedState& st, const std::string& point, const Point2& dir,
                          double tolRad) {
    if (dir.norm() <= 0) return {};
    const auto members = sketch::CoincidenceClusters(d).members(point);
    const std::set<std::string> joint(members.begin(), members.end());
    const Point2 u = dir.normalized();
    for (const auto& e : d.entities) {
        for (const auto& end : sketch::curveEnds(e)) {
            if (!joint.count(end)) continue;
            const auto t = sketch::tangentAtEnd(d, e, end, &st);
            if (t && std::abs(u.x() * t->y() - u.y() * t->x()) <= std::sin(tolRad)) return e.id;
        }
    }
    return {};
}

std::vector<std::string> contourOf(const sketch::SketchData& d, const std::string& curve) { return sketch::contourOf(d, curve); }

bool derivedOffsetDimension(const sketch::SketchData& d, const std::string& constraintId) { return sketch::derivedOffsetDimension(d, constraintId); }

int offsetSign(const sketch::SketchData& d, const std::vector<std::string>& sources, const std::string& curve, int side) {
    return sketch::offsetSign(d, sources, curve, side);
}

void addWeakBaseEntities(sketch::SketchData& d, const SketchState& st) {
    for (const auto& [id, src] : st.weakBases) {
        if (d.findEntity(id)) continue;
        sketch::Entity e;
        e.id = id;
        e.type = sketch::EntityType::Projected;
        e.source = src;
        e.construction = true;
        if (const auto p = st.projections.find(id); p != st.projections.end()) {
            d.projections[id] = p->second;
        } else {
            sketch::Projection g;
            g.px = st.result.state.points.at(id).x(), g.py = st.result.state.points.at(id).y();
            d.projections[id] = g;
        }
        d.entities.push_back(std::move(e));
    }
}

Point2 applyMotion(const Motion& m, const Point2& p) {
    switch (m.kind) {
        case Motion::Kind::Move: return p + m.vector;
        case Motion::Kind::Rotate: {
            const double c = std::cos(m.angle), sn = std::sin(m.angle);
            const Point2 d = p - m.center;
            return m.center + Point2(c * d.x() - sn * d.y(), sn * d.x() + c * d.y());
        }
        case Motion::Kind::Scale: return m.center + m.factor * (p - m.center);
    }
    return p;
}

Motion repeatMotion(const Motion& m, int n) {
    Motion r = m;
    r.vector = m.vector * double(n);
    r.angle = m.angle * n;
    r.factor = std::pow(m.factor, n);
    return r;
}

namespace {

Point2 motionVector(const Motion& m, const Point2& v) {
    if (m.kind == Motion::Kind::Rotate) {
        const double c = std::cos(m.angle), sn = std::sin(m.angle);
        return Point2(c * v.x() - sn * v.y(), sn * v.x() + c * v.y());
    }
    if (m.kind == Motion::Kind::Scale) return m.factor * v;
    return v;
}

int quarterTurn(const Motion& m) {
    if (m.kind != Motion::Kind::Rotate) return 0;
    const double tau = 2 * std::numbers::pi;
    double a = std::fmod(m.angle, tau);
    if (a < 0) a += tau;
    for (int q = 0; q <= 4; ++q)
        if (std::abs(a - q * std::numbers::pi / 2) <= 1e-9) return q % 4;
    return -1;
}

std::string scaledValue(const std::string& v, double factor) {
    const std::string f = significantDigits(factor, 12);
    size_t i = v.find_first_not_of(' ');
    const size_t start = i == std::string::npos ? v.size() : i;
    i = start;
    if (i < v.size() && (v[i] == '+' || v[i] == '-')) ++i;
    const size_t digits0 = i;
    while (i < v.size() && (std::isdigit(static_cast<unsigned char>(v[i])) || v[i] == '.')) ++i;
    if (i < v.size() && i > digits0 && (v[i] == 'e' || v[i] == 'E')) {
        size_t j = i + 1;
        if (j < v.size() && (v[j] == '+' || v[j] == '-')) ++j;
        if (j < v.size() && std::isdigit(static_cast<unsigned char>(v[j]))) {
            i = j;
            while (i < v.size() && std::isdigit(static_cast<unsigned char>(v[i]))) ++i;
        }
    }
    const std::string num = v.substr(start, i - start);
    size_t k = v.find_first_not_of(' ', i);
    std::string unit;
    while (k != std::string::npos && k < v.size() && std::isalpha(static_cast<unsigned char>(v[k]))) unit += v[k++];
    const bool rest = k != std::string::npos && v.find_first_not_of(' ', k) != std::string::npos;
    const bool number = i > digits0 && std::count(num.begin(), num.end(), '.') <= 1 && num.find_first_of("0123456789") != std::string::npos;
    if (number && !rest) {
        const std::string n = significantDigits(std::strtod(num.c_str(), nullptr) * factor, 12);
        return unit.empty() ? n : n + " " + unit;
    }
    return "(" + v + ")*" + f;
}

bool moveConstraint(sketch::Constraint& c, const Motion& m, const sketch::SketchData& d) {
    const int q = quarterTurn(m);
    const bool orient = c.type == "horizontal" || c.type == "vertical" || c.type == "distanceX" || c.type == "distanceY";
    if (orient && q < 0) return false;
    if (c.type == "ellipseAngle" && q != 0 && q != 2) return false;
    if (c.type == "horizontal" || c.type == "vertical") {
        if (q == 1 || q == 3) c.type = c.type == "horizontal" ? "vertical" : "horizontal";
    } else if ((c.type == "distanceX" || c.type == "distanceY") && c.refs.size() == 2) {
        const bool x = c.type == "distanceX";
        bool swap = false;
        if (q == 2) swap = true;
        else if (q == 1) c.type = x ? "distanceY" : "distanceX", swap = !x;
        else if (q == 3) c.type = x ? "distanceY" : "distanceX", swap = x;
        if (swap) std::swap(c.refs[0], c.refs[1]);
    }
    if (c.type == "fix" && !c.target.empty() && !c.refs.empty()) {
        const sketch::Entity* e = d.findEntity(c.refs[0]);
        auto& t = c.target;
        auto pointAt = [&](size_t i) {
            if (i + 1 >= t.size()) return;
            const Point2 p = applyMotion(m, Point2(t[i], t[i + 1]));
            t[i] = p.x(), t[i + 1] = p.y();
        };
        auto vectorAt = [&](size_t i) {
            if (i + 1 >= t.size()) return;
            const Point2 v = motionVector(m, Point2(t[i], t[i + 1]));
            t[i] = v.x(), t[i + 1] = v.y();
        };
        const double f = m.kind == Motion::Kind::Scale ? m.factor : 1.0;
        const sketch::EntityType ty = e ? e->type : sketch::EntityType::Point;
        if (ty == sketch::EntityType::Line) pointAt(0), pointAt(2);
        else if (ty == sketch::EntityType::Circle) {
            pointAt(0);
            if (t.size() > 2) t[2] *= f;
        } else if (ty == sketch::EntityType::Arc) pointAt(0), pointAt(2), pointAt(4);
        else if (ty == sketch::EntityType::Ellipse || ty == sketch::EntityType::EllipseArc) {
            pointAt(0), vectorAt(2);
            if (t.size() > 4) t[4] *= f;
            if (ty == sketch::EntityType::EllipseArc) pointAt(5), pointAt(7);
        } else pointAt(0);
    }
    if (c.vector) {
        const Point2 v = motionVector(m, Point2((*c.vector)[0], (*c.vector)[1]));
        c.vector = std::array<double, 2>{v.x(), v.y()};
    }
    for (auto* off : {&c.labelOffset, &c.glyphOffset})
        if (*off) {
            const Point2 v = motionVector(m, Point2((**off)[0], (**off)[1]));
            *off = std::array<double, 2>{v.x(), v.y()};
        }
    if (m.kind == Motion::Kind::Scale && c.value && sketch::isDimensionType(c.type) && !sketch::isAngleDimension(c.type) &&
        !sketch::isNumberDimension(c.type) && c.type != "ellipseAngle")
        c.value = scaledValue(*c.value, m.factor);
    return true;
}

void moveEntity(sketch::Entity& e, const Motion& m) {
    const double f = m.kind == Motion::Kind::Scale ? m.factor : 1.0;
    const double turn = m.kind == Motion::Kind::Rotate ? m.angle : 0.0;
    switch (e.type) {
        case sketch::EntityType::Point: {
            const Point2 p = applyMotion(m, Point2(e.x, e.y));
            e.x = p.x(), e.y = p.y();
            break;
        }
        case sketch::EntityType::Circle: e.r *= f; break;
        case sketch::EntityType::Ellipse:
        case sketch::EntityType::EllipseArc: e.rx *= f, e.ry *= f, e.angle += turn; break;
        case sketch::EntityType::Text: e.angle += turn, e.height *= f; break;
        default: break;
    }
    if (sketch::isFormulaCurve(e) && m.kind != Motion::Kind::Scale) {
        std::array<double, 6> t = e.formula->transform.value_or(std::array<double, 6>{1, 0, 0, 1, 0, 0});
        const double c = std::cos(turn), sn = std::sin(turn);
        const Point2 o = applyMotion(m, Point2(t[4], t[5]));
        const double a = c * t[0] - sn * t[2], b = c * t[1] - sn * t[3], cc = sn * t[0] + c * t[2], dd = sn * t[1] + c * t[3];
        t = {a, b, cc, dd, o.x(), o.y()};
        e.formula->transform = t;
    }
}

std::vector<std::string> ownPoints(const sketch::Entity& e) {
    std::vector<std::string> out;
    for (const std::string* p : {&e.p1, &e.p2, &e.center, &e.start, &e.end})
        if (!p->empty()) out.push_back(*p);
    out.insert(out.end(), e.poles.begin(), e.poles.end());
    return out;
}

}

Result<TransformPlan> transform(const sketch::SketchData& d, const std::vector<std::string>& selected, const Motion& m, int copies,
                                bool keepRelations, const std::function<std::string(bool constraint)>& newId) {
    auto bad = [](const std::string& name, const std::string& detail) {
        return Error("API_INVALID_ARGUMENT").with("name", name).with("detail", detail);
    };
    if (copies < 0 || copies > SKETCH_TRANSFORM_MAX_COPIES) return bad("copies", "out of range");
    if (m.kind == Motion::Kind::Scale && !(m.factor > 0)) return bad("factor", "not positive");
    std::set<std::string> inSel;
    std::vector<std::string> order;
    for (const auto& id : selected) {
        const sketch::Entity* e = d.findEntity(id);
        if (!e) return Error("API_NOT_FOUND").with("id", id);
        if (e->type == sketch::EntityType::Projected) continue;
        inSel.insert(id);
        for (const auto& p : ownPoints(*e))
            if (const sketch::Entity* pe = d.findEntity(p); pe && pe->type != sketch::EntityType::Projected) inSel.insert(p);
    }
    bool hasPoint = false;
    for (const auto& e : d.entities)
        if (inSel.count(e.id)) {
            order.push_back(e.id);
            if (e.type == sketch::EntityType::Point) hasPoint = true;
            if (d.groupOfMember(e.id)) return bad("ids", "group member");
            if (m.kind == Motion::Kind::Scale && sketch::isFormulaCurve(e)) return bad("ids", "formula scale");
        }
    if (!hasPoint) return bad("ids", "nothing");
    auto internal = [&](const sketch::Constraint& c) {
        if (c.refs.empty()) return false;
        return std::all_of(c.refs.begin(), c.refs.end(), [&](const std::string& r) { return inSel.count(r) > 0; });
    };
    auto touches = [&](const sketch::Constraint& c) {
        return std::any_of(c.refs.begin(), c.refs.end(), [&](const std::string& r) { return inSel.count(r) > 0; });
    };
    TransformPlan out;
    out.data = d;
    if (copies == 0) {
        for (auto& e : out.data.entities)
            if (inSel.count(e.id)) moveEntity(e, m);
        std::vector<sketch::Constraint> kept;
        for (auto c : out.data.constraints) {
            if (internal(c)) {
                if (!moveConstraint(c, m, d)) {
                    out.removed.push_back(c.id);
                    continue;
                }
            } else if (touches(c) && !keepRelations) {
                out.removed.push_back(c.id);
                continue;
            }
            kept.push_back(std::move(c));
        }
        out.data.constraints = std::move(kept);
        return out;
    }
    for (int i = 1; i <= copies; ++i) {
        const Motion mi = repeatMotion(m, i);
        std::map<std::string, std::string> ids;
        for (const auto& id : order) ids[id] = newId(false);
        auto mapped = [&](const std::string& r) {
            const auto it = ids.find(r);
            return it == ids.end() ? r : it->second;
        };
        for (const auto& id : order) {
            sketch::Entity e = *d.findEntity(id);
            e.id = ids[id];
            for (std::string* p : {&e.p1, &e.p2, &e.center, &e.start, &e.end})
                if (!p->empty()) *p = mapped(*p);
            for (auto& p : e.poles) p = mapped(p);
            moveEntity(e, mi);
            out.data.entities.push_back(std::move(e));
            out.created.push_back(ids[id]);
            out.roles["copy" + std::to_string(i) + ":" + id] = ids[id];
        }
        for (const auto& c0 : d.constraints) {
            if (!internal(c0)) continue;
            sketch::Constraint c = c0;
            if (!moveConstraint(c, mi, d)) continue;
            c.id = newId(true);
            for (auto& r : c.refs) r = mapped(r);
            c.name.reset();
            c.yielded.clear();
            out.data.constraints.push_back(std::move(c));
        }
    }
    return out;
}

}
