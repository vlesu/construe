// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_cut/cutting.h"
#include "regen/sheet_part.h"

#include "base_geom/constants.h"
#include "base_geom/geom2.h"
#include "base_util/number_format.h"
#include "base_geom/spline.h"
#include "sheet/model.h"
#include "sheet/features.h"
#include "sheet/bodies.h"
#include "sheet/layouts.h"
#include "base_ids/ids.h"
#include "doc/model.h"
#include "kernel/queries.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>
#include <set>

namespace construe::drawing {

namespace {

constexpr double JOIN_TOL = CUT_JOIN_TOL;
constexpr double SPLINE_TOL = CUT_SPLINE_TOL;

struct LabelFormat {
    std::mutex mu;
    std::string with = "{material}, {thickness} мм", without = "{thickness} мм", sep = ",";
};
std::string replaceAll(std::string s, const std::string& from, const std::string& to) {
    if (from.empty()) return s;
    for (size_t at = s.find(from); at != std::string::npos; at = s.find(from, at + to.size())) s.replace(at, from.size(), to);
    return s;
}

LabelFormat& labelFormat() {
    static LabelFormat f;
    return f;
}

void extendBox(const CutCurve& p, Point2& lo, Point2& hi) {
    auto ext = [&](const Point2& q) { lo = lo.cwiseMin(q), hi = hi.cwiseMax(q); };
    switch (p.kind) {
        case CutCurve::Kind::Line:
        case CutCurve::Kind::Polyline:
            for (const auto& q : p.points) ext(q);
            break;
        case CutCurve::Kind::Circle:
            ext(p.center - Point2(p.radius, p.radius));
            ext(p.center + Point2(p.radius, p.radius));
            break;
        case CutCurve::Kind::Arc: {
            const double th = geom2::ccwSweepPositive(p.start, p.end);
            ext(p.center + p.radius * Point2(std::cos(p.start), std::sin(p.start)));
            ext(p.center + p.radius * Point2(std::cos(p.start + th), std::sin(p.start + th)));
            for (int k = 0; k < 8; ++k) {
                const double a = k * PI / 2;
                double d = std::fmod(a - p.start, TWO_PI);
                if (d < 0) d += TWO_PI;
                if (d <= th) ext(p.center + p.radius * Point2(std::cos(a), std::sin(a)));
            }
            break;
        }
    }
}

CutCurve linePrim(const Point2& a, const Point2& b) {
    CutCurve p;
    p.kind = CutCurve::Kind::Line;
    p.points = {a, b};
    return p;
}
CutCurve arcPrim(const Point2& c, double r, const Point2& a, const Point2& b) {
    CutCurve p;
    p.kind = CutCurve::Kind::Arc;
    p.center = c;
    p.radius = r;
    p.start = std::atan2(a.y() - c.y(), a.x() - c.x());
    p.end = std::atan2(b.y() - c.y(), b.x() - c.x());
    return p;
}
CutCurve circlePrim(const Point2& c, double r) {
    CutCurve p;
    p.kind = CutCurve::Kind::Circle;
    p.center = c;
    p.radius = r;
    return p;
}
CutCurve polyPrim(std::vector<Point2> pts, bool closed) {
    CutCurve p;
    p.kind = CutCurve::Kind::Polyline;
    p.points = std::move(pts);
    p.closed = closed;
    return p;
}

std::vector<Point2> flattenSpline(const spline::Curve& c) {
    std::vector<Point2> pts;
    if (!spline::validate(c).empty()) return pts;
    const spline::Flat f = spline::expand(c);
    for (double t : spline::flattenParams(f, SPLINE_TOL)) {
        const Point2 q = spline::eval(f, t);
        if (!pts.empty() && (q - pts.back()).norm() <= JOIN_TOL) continue;
        pts.push_back(q);
    }
    return pts;
}

bool sameAs(const CutCurve& a, const CutCurve& b) {
    if (a.kind != b.kind) return false;
    auto near = [](const Point2& x, const Point2& y) { return (x - y).norm() <= JOIN_TOL; };
    switch (a.kind) {
        case CutCurve::Kind::Line:
            return (near(a.points[0], b.points[0]) && near(a.points[1], b.points[1])) ||
                   (near(a.points[0], b.points[1]) && near(a.points[1], b.points[0]));
        case CutCurve::Kind::Circle: return near(a.center, b.center) && std::abs(a.radius - b.radius) <= JOIN_TOL;
        case CutCurve::Kind::Arc: {
            auto pt = [](const CutCurve& p, double t) { return Point2(p.center + p.radius * Point2(std::cos(t), std::sin(t))); };
            return near(a.center, b.center) && std::abs(a.radius - b.radius) <= JOIN_TOL && near(pt(a, a.start), pt(b, b.start)) &&
                   near(pt(a, a.end), pt(b, b.end));
        }
        case CutCurve::Kind::Polyline:
            return a.points.size() == b.points.size() && near(a.points.front(), b.points.front()) && near(a.points.back(), b.points.back()) &&
                   near(a.points[a.points.size() / 2], b.points[b.points.size() / 2]);
        default: return false;
    }
}
void addUnique(std::vector<CutCurve>& out, CutCurve p) {
    if (std::none_of(out.begin(), out.end(), [&](const CutCurve& q) { return sameAs(p, q); })) out.push_back(std::move(p));
}

std::vector<CutCurve> contourOf(const std::vector<kernel::Curve2>& curves) {
    std::vector<CutCurve> out;
    for (const auto& c : curves) {
        switch (c.kind) {
            case kernel::Curve2::Kind::Line:
                if ((c.p2 - c.p1).norm() > JOIN_TOL) addUnique(out, linePrim(c.p1, c.p2));
                break;
            case kernel::Curve2::Kind::Circle: addUnique(out, circlePrim(c.center, c.radius)); break;
            case kernel::Curve2::Kind::Arc: {
                const double a0 = std::atan2(c.start.y() - c.center.y(), c.start.x() - c.center.x());
                const double a1 = std::atan2(c.end.y() - c.center.y(), c.end.x() - c.center.x());
                const double th = geom2::ccwSweepPositive(a0, a1);
                if (th >= TWO_PI - 1e-12 || (c.end - c.start).norm() <= JOIN_TOL) {
                    if (th >= PI || th >= TWO_PI - 1e-12) addUnique(out, circlePrim(c.center, c.radius));
                    break;
                }
                addUnique(out, arcPrim(c.center, c.radius, c.start, c.end));
                break;
            }
            case kernel::Curve2::Kind::Spline: {
                auto pts = flattenSpline(c.spline);
                if (pts.size() >= 2) addUnique(out, polyPrim(std::move(pts), false));
                break;
            }
            default: break;
        }
    }
    return out;
}

}

CutCurve contract::cutLine(const Point2& a, const Point2& b) { return linePrim(a, b); }
CutCurve contract::cutArc(const Point2& center, double r, const Point2& a, const Point2& b) { return arcPrim(center, r, a, b); }
CutCurve contract::cutCircle(const Point2& center, double r) { return circlePrim(center, r); }
CutCurve contract::cutPolyline(std::vector<Point2> points, bool closed) { return polyPrim(std::move(points), closed); }
std::vector<Point2> contract::cutSplinePoints(const spline::Curve& c) { return flattenSpline(c); }
void contract::cutAddCurve(std::vector<CutCurve>& curves, CutCurve c) { addUnique(curves, std::move(c)); }
void contract::cutExtendCurveBox(const CutCurve& c, Point2& lo, Point2& hi) { extendBox(c, lo, hi); }

bool contract::isCutPlan(const doc::Element& drawing) { return drawing.standard() && *drawing.standard() == "cut"; }

void contract::setCutLabelFormat(std::string withMaterial, std::string withoutMaterial, std::string decimalSeparator) {
    auto& f = labelFormat();
    std::lock_guard lk(f.mu);
    f.with = std::move(withMaterial);
    f.without = std::move(withoutMaterial);
    f.sep = std::move(decimalSeparator);
}

std::string contract::cutLabel(const std::string& material, double thickness) {
    auto& f = labelFormat();
    std::lock_guard lk(f.mu);
    const std::string t = replaceAll(fixedTrimmed(thickness, 3), ".", f.sep);
    std::string s = material.empty() ? f.without : f.with;
    s = replaceAll(s, "{thickness}", t);
    return replaceAll(s, "{material}", material);
}

Result<CutPart> contract::cutPart(const kernel::Kernel& k, const regen::StatePtr& st, const doc::Element* el, const std::string& element,
                        const std::string& file) {
    if (!st || !regen::hasFlatPattern(*st)) {
        Error e("DRAWING_CUT_NOT_SHEET_METAL");
        e.with("element", element);
        if (!file.empty()) e.with("file", file);
        return e;
    }
    auto fp = regen::flatPatternOf(k, st);
    if (!fp) return fp.error();
    CutPart p;
    p.thickness = st->sheet->model->params.thickness;
    p.contour = contourOf((*fp)->curves);
    p.warning = regen::flatOverlap(*st, el ? el->name() : element);
    Point2 lo(1e300, 1e300), hi(-1e300, -1e300);
    for (const auto& q : p.contour) extendBox(q, lo, hi);
    if (lo.x() > hi.x()) lo = hi = Point2(0, 0);
    p.min = lo;
    p.max = hi;
    return p;
}

}
