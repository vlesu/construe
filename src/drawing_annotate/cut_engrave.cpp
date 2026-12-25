// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_annotate/cut_plan.h"

#include "base_geom/constants.h"
#include "base_geom/geom2.h"
#include "base_ids/ids.h"
#include "doc/model.h"
#include "regen/sheet_part.h"
#include "sheet/bodies.h"
#include "sheet/features.h"
#include "sheet/layouts.h"
#include "sheet/model.h"
#include "sketch/data.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace construe::drawing {

namespace {

constexpr int ELLIPSE_STEPS = 72;

std::vector<std::string> freeSketches(const doc::Element& el) {
    std::set<std::string, IdLess> used;
    for (const auto& f : el.features())
        for (const auto& id : doc::featureDependencies(*f))
            if (id != f->id()) used.insert(id);
    std::vector<std::string> out;
    for (const auto& f : el.features())
        if (f->sketchData() && !f->suppressed() && !used.count(f->id())) out.push_back(f->id());
    return out;
}

std::vector<Point2> outlinePoints(const sheet::Loop& loop) {
    std::vector<Point2> pts;
    for (const auto& s : loop) {
        pts.push_back(s.rev ? s.b : s.a);
        if (s.kind == sheet::Seg::Kind::Arc) {
            const double a0 = std::atan2(s.a.y() - s.c.y(), s.a.x() - s.c.x());
            const double th = geom2::ccwSweepPositive(a0, std::atan2(s.b.y() - s.c.y(), s.b.x() - s.c.x()));
            for (int k = 1; k < 8; ++k) {
                const double t = a0 + th * (s.rev ? 1 - k / 8.0 : k / 8.0);
                pts.push_back(s.c + s.r * Point2(std::cos(t), std::sin(t)));
            }
        }
    }
    return pts;
}
double distToPolygon(const std::vector<Point2>& poly, const Point2& p) {
    double best = 1e300;
    for (size_t i = 0; i < poly.size(); ++i) {
        const Point2 a = poly[i], b = poly[(i + 1) % poly.size()];
        const Point2 ab = b - a;
        const double L = ab.squaredNorm();
        const double t = L > 0 ? std::clamp((p - a).dot(ab) / L, 0.0, 1.0) : 0.0;
        best = std::min(best, (a + t * ab - p).norm());
    }
    return best;
}
bool insidePolygon(const std::vector<Point2>& poly, const Point2& p) {
    return geom2::pointInPolygon(poly, p) || (!poly.empty() && distToPolygon(poly, p) <= CUT_PLANE_TOL);
}

struct LocalCurve {
    CutCurve::Kind kind = CutCurve::Kind::Line;
    std::vector<Point2> pts;
    Point2 center{0, 0};
    double radius = 0;
    bool closed = false;
};

std::vector<LocalCurve> sketchCurves(const regen::SketchEntry& se) {
    std::vector<LocalCurve> out;
    std::set<std::string> taken;
    for (const auto& w : se.curves) {
        taken.insert(w.id);
        LocalCurve c;
        switch (w.kind) {
            case regen::WorldCurve::Kind::Line: c.kind = CutCurve::Kind::Line, c.pts = {se.frame.toLocal(w.a), se.frame.toLocal(w.b)}; break;
            case regen::WorldCurve::Kind::Arc:
                c.kind = CutCurve::Kind::Arc, c.center = se.frame.toLocal(w.center), c.radius = w.radius;
                c.pts = {se.frame.toLocal(w.a), se.frame.toLocal(w.b)};
                if (w.axis.dot(se.frame.normal) < 0) std::swap(c.pts[0], c.pts[1]);
                break;
            case regen::WorldCurve::Kind::Circle: c.kind = CutCurve::Kind::Circle, c.center = se.frame.toLocal(w.center), c.radius = w.radius; break;
        }
        out.push_back(std::move(c));
    }
    auto addSeg = [&](const sketch::Segment& s) {
        if (taken.count(s.id)) return;
        LocalCurve c;
        switch (s.kind) {
            case sketch::Segment::Kind::Line: c.kind = CutCurve::Kind::Line, c.pts = {s.p1, s.p2}; break;
            case sketch::Segment::Kind::Arc: c.kind = CutCurve::Kind::Arc, c.center = s.center, c.radius = s.radius, c.pts = {s.start, s.end}; break;
            case sketch::Segment::Kind::Circle: c.kind = CutCurve::Kind::Circle, c.center = s.center, c.radius = s.radius; break;
            case sketch::Segment::Kind::Ellipse:
            case sketch::Segment::Kind::EllipseArc: {
                const bool full = s.kind == sketch::Segment::Kind::Ellipse;
                const Vec2 ux(std::cos(s.angle), std::sin(s.angle)), uy(-ux.y(), ux.x());
                auto at = [&](double t) { return Point2(s.center + s.radius * std::cos(t) * ux + s.minorRadius * std::sin(t) * uy); };
                auto param = [&](const Point2& q) {
                    const Point2 d = q - s.center;
                    return std::atan2(d.dot(uy) / std::max(s.minorRadius, 1e-12), d.dot(ux) / std::max(s.radius, 1e-12));
                };
                const double t0 = full ? 0 : param(s.start), th = full ? TWO_PI : geom2::ccwSweepPositive(t0, param(s.end));
                c.kind = CutCurve::Kind::Polyline;
                c.closed = full;
                const int n = std::max(2, int(std::ceil(ELLIPSE_STEPS * th / TWO_PI)));
                for (int i = 0; i <= (full ? n - 1 : n); ++i) c.pts.push_back(at(t0 + th * i / n));
                break;
            }
            case sketch::Segment::Kind::Spline: {
                c.kind = CutCurve::Kind::Polyline;
                c.pts = cutSplinePoints(s.curve);
                c.closed = s.curve.periodic;
                if (c.pts.size() < 2) return;
                break;
            }
        }
        out.push_back(std::move(c));
    };
    for (const auto& r : se.result.profiles.regions) {
        for (const auto& s : r.outer.segments) addSeg(s);
        for (const auto& h : r.holes)
            for (const auto& s : h.segments) addSeg(s);
    }
    return out;
}

std::vector<CutCurve> engravingOf(const regen::PartState& st, const doc::Element& el) {
    std::vector<CutCurve> out;
    const auto& m = *st.sheet->model;
    const double T = m.params.thickness;
    for (const auto& id : freeSketches(el)) {
        const auto it = st.sketches.find(id);
        if (it == st.sketches.end()) continue;
        const auto curves = sketchCurves(it->second);
        if (curves.empty()) continue;
        const Plane& fr = it->second.frame;
        if (const auto f = el.find(id); f && f->sketchData() && f->sketchData()->plane.sheetFlat) {
            const Transform3 inv = m.root.inverse();
            auto toFlat = [&](const Point2& q) {
                const Point3 w = inv * fr.toWorld(q);
                return Point2(w.x(), w.y());
            };
            for (const auto& c : curves)
                if (c.kind == CutCurve::Kind::Line) cutAddCurve(out, cutLine(toFlat(c.pts[0]), toFlat(c.pts[1])));
                else if (c.kind == CutCurve::Kind::Circle) cutAddCurve(out, cutCircle(toFlat(c.center), c.radius));
            continue;
        }
        std::vector<Point3> probe;
        for (const auto& c : curves) {
            for (const auto& q : c.pts) probe.push_back(fr.toWorld(q));
            if (c.kind == CutCurve::Kind::Circle) probe.push_back(fr.toWorld(c.center + Point2(c.radius, 0)));
        }
        for (size_t i = 0; i < m.pieces.size(); ++i) {
            const auto& piece = m.pieces[i];
            if (piece.kind != sheet::Piece::Kind::Wall) continue;
            const Transform3 inv = sheet::fold(m, int(i)).inverse();
            const Vec3 n = inv.linear() * fr.normal;
            if (std::abs(n.z()) < 1 - CUT_PLANE_TOL) continue;
            bool onFace = !probe.empty();
            for (const auto& w : probe) {
                const double z = (inv * w).z();
                if (std::abs(z) > CUT_PLANE_TOL && std::abs(z - T) > CUT_PLANE_TOL) onFace = false;
            }
            const double z0 = (inv * probe.front()).z();
            for (const auto& w : probe)
                if (std::abs((inv * w).z() - z0) > CUT_PLANE_TOL) onFace = false;
            if (!onFace) continue;
            const Point3 f0 = inv * probe.front();
            if (!insidePolygon(outlinePoints(piece.region.outer), Point2(f0.x(), f0.y()))) continue;
            auto toFlat = [&](const Point2& q) {
                const Point3 f = inv * fr.toWorld(q);
                return Point2(f.x(), f.y());
            };
            const bool keep = n.z() > 0;
            for (const auto& c : curves) {
                switch (c.kind) {
                    case CutCurve::Kind::Line: cutAddCurve(out, cutLine(toFlat(c.pts[0]), toFlat(c.pts[1]))); break;
                    case CutCurve::Kind::Circle: cutAddCurve(out, cutCircle(toFlat(c.center), c.radius)); break;
                    case CutCurve::Kind::Arc:
                        cutAddCurve(out, keep ? cutArc(toFlat(c.center), c.radius, toFlat(c.pts[0]), toFlat(c.pts[1]))
                                            : cutArc(toFlat(c.center), c.radius, toFlat(c.pts[1]), toFlat(c.pts[0])));
                        break;
                    case CutCurve::Kind::Polyline: {
                        std::vector<Point2> pts;
                        for (const auto& q : c.pts) pts.push_back(toFlat(q));
                        cutAddCurve(out, cutPolyline(std::move(pts), c.closed));
                        break;
                    }
                    default: break;
                }
            }
            break;
        }
    }
    return out;
}

}

Result<CutPart> cutPartEngraved(const kernel::Kernel& k, const regen::StatePtr& st, const doc::Element* el, const std::string& element,
                                const std::string& file) {
    auto p = cutPart(k, st, el, element, file);
    if (!p || !el) return p;
    p->engraving = engravingOf(*st, *el);
    if (p->engraving.empty()) return p;
    Point2 lo(1e300, 1e300), hi(-1e300, -1e300);
    for (const auto& q : p->contour) cutExtendCurveBox(q, lo, hi);
    for (const auto& q : p->engraving) cutExtendCurveBox(q, lo, hi);
    p->min = lo;
    p->max = hi;
    return p;
}

}
