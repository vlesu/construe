// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_annotate/dimension_parts.h"

#include "base_geom/constants.h"
#include "base_geom/geom2.h"
#include "doc/model.h"

#include <algorithm>
#include <cmath>

namespace construe::drawing {

namespace dimdetail {

namespace {

Error bindError(const Error& e, const std::string& name) {
    const char* code = e.code == "DRAWING_DIM_REF_LOST"        ? "DRAWING_CONS_REF_LOST"
                       : e.code == "DRAWING_DIM_REF_AMBIGUOUS" ? "DRAWING_CONS_REF_AMBIGUOUS"
                                                               : "DRAWING_CONS_BAD_REF";
    return Error(code).with("name", name);
}

int& bindingDepth() {
    thread_local int depth = 0;
    return depth;
}

Result<Point2> curvePointAt(const Ctx& c, const RefGeom& g, double at, const std::string& name) {
    auto poly = curvePolylines(c, g);
    if (!poly) return bindError(poly.error(), name);
    std::vector<Point2> pts;
    for (const auto& pl : *poly)
        for (const auto& P : pl) pts.push_back(c.vp.toView(P));
    if (pts.empty()) return Error("DRAWING_CONS_BAD_REF").with("name", name);
    double total = 0;
    for (size_t i = 1; i < pts.size(); ++i) total += (pts[i] - pts[i - 1]).norm();
    double rest = at * total;
    for (size_t i = 1; i < pts.size(); ++i) {
        const double l = (pts[i] - pts[i - 1]).norm();
        if (rest <= l && l > 0) return Point2(pts[i - 1] + (rest / l) * (pts[i] - pts[i - 1]));
        rest -= l;
    }
    return pts.back();
}

Result<Point2> relationPoint(const Ctx& c, const doc::ConstructionPoint& p, const std::string& kind, const Point2& first) {
    int& depth = bindingDepth();
    if (depth >= CONSTRUCTION_BIND_DEPTH) return Error("DRAWING_CONS_BAD_REF").with("name", p.name);
    ++depth;
    auto g = refGeom(c, doc::DimensionRef{"construction", p.name});
    --depth;
    if (!g) return bindError(g.error(), p.name);
    const Point2 q(p.xy[0], p.xy[1]);
    const Error bad = Error("DRAWING_CONS_BAD_REF").with("name", p.name);
    const bool round = g->kind == RefGeom::Kind::Circle || g->kind == RefGeom::Kind::Arc;
    if (p.bind == "parallel" || p.bind == "perpendicular") {
        if (g->kind != RefGeom::Kind::Segment) return bad;
        Point2 t = (g->b - g->a).normalized();
        if (p.bind == "perpendicular") t = Point2(-t.y(), t.x());
        return Point2(first + (q - first).dot(t) * t);
    }
    if (kind == "circle") {
        if (g->kind == RefGeom::Kind::Segment) {
            const Point2 t = (g->b - g->a).normalized();
            return Point2(g->a + (first - g->a).dot(t) * t);
        }
        if (!round) return bad;
        const double dc = (first - g->center).norm();
        if (dc < DRAWING_MIN_LINE) return bad;
        const Point2 u = (first - g->center) / dc;
        const Point2 t1 = g->center + g->radius * u, t2 = g->center - g->radius * u;
        return (q - t1).norm() <= (q - t2).norm() ? t1 : t2;
    }
    if (!round) return bad;
    const Point2 v = first - g->center;
    const double dc = v.norm();
    if (!(dc > g->radius + DRAWING_MIN_LINE)) return bad;
    const double base = std::atan2(v.y(), v.x()), beta = std::acos(g->radius / dc);
    const Point2 t1 = g->center + g->radius * Point2(std::cos(base + beta), std::sin(base + beta));
    const Point2 t2 = g->center + g->radius * Point2(std::cos(base - beta), std::sin(base - beta));
    return (q - t1).norm() <= (q - t2).norm() ? t1 : t2;
}

Result<Point2> pointOf(const Ctx& c, const doc::ConstructionPoint& p, const std::string& kind = {}, const Point2* first = nullptr) {
    if (p.bind.empty()) return Point2(p.xy[0], p.xy[1]);
    if (p.bind == "parallel" || p.bind == "perpendicular" || p.bind == "tangent") {
        if (!first) return Error("DRAWING_CONS_BAD_REF").with("name", p.name);
        return relationPoint(c, p, kind, *first);
    }
    if (p.bind == "intersect") {
        auto g1 = refGeom(c, doc::DimensionRef{"edge", p.name});
        if (!g1) return bindError(g1.error(), p.name);
        auto g2 = refGeom(c, doc::DimensionRef{"edge", p.name2});
        if (!g2) return bindError(g2.error(), p.name2);
        if (g1->kind != RefGeom::Kind::Segment || g2->kind != RefGeom::Kind::Segment) return Error("DRAWING_CONS_BAD_REF").with("name", p.name);
        const auto x = geom2::lineLine(g1->a, g1->b - g1->a, g2->a, g2->b - g2->a, 1e-12);
        if (!x) return Error("DRAWING_CONS_BAD_REF").with("name", p.name2);
        return *x;
    }
    doc::DimensionRef ref;
    ref.kind = p.bind;
    ref.name = p.name;
    ref.side = p.side;
    int& depth = bindingDepth();
    if (p.bind == "construction" && depth >= CONSTRUCTION_BIND_DEPTH) return Error("DRAWING_CONS_BAD_REF").with("name", p.name);
    struct Guard {
        int& d;
        bool on;
        ~Guard() { if (on) --d; }
    } guard{depth, p.bind == "construction"};
    if (guard.on) ++depth;
    auto g = refGeom(c, ref);
    if (!g) return bindError(g.error(), p.name);
    if (p.bind == "vertex" || p.bind == "center") {
        if (g->kind != RefGeom::Kind::Point) return Error("DRAWING_CONS_BAD_REF").with("name", p.name);
        return g->a;
    }
    switch (g->kind) {
        case RefGeom::Kind::Segment: return p.at ? Point2(g->a + *p.at * (g->b - g->a)) : Point2((g->a + g->b) / 2);
        case RefGeom::Kind::Circle:
        case RefGeom::Kind::Arc: {
            if (p.angle) {
                const double a = *p.angle * PI / 180;
                return Point2(g->center + g->radius * Point2(std::cos(a), std::sin(a)));
            }
            if (p.at) {
                const double s0 = g->kind == RefGeom::Kind::Circle ? 0.0 : g->start;
                double e0 = g->kind == RefGeom::Kind::Circle ? 2 * PI : g->end;
                while (e0 <= s0) e0 += 2 * PI;
                const double a = s0 + *p.at * (e0 - s0);
                return Point2(g->center + g->radius * Point2(std::cos(a), std::sin(a)));
            }
            return g->center;
        }
        case RefGeom::Kind::Curve:
            if (p.bind == "edge") return curvePointAt(c, *g, p.at.value_or(0.5), p.name);
            break;
        default: break;
    }
    return Error("DRAWING_CONS_BAD_REF").with("name", p.name);
}

std::optional<std::pair<Point2, double>> fitCircle(const std::vector<Point2>& pts) {
    const double n = double(pts.size());
    Point2 m(0, 0);
    for (const auto& p : pts) m += p;
    m /= n;
    double suu = 0, svv = 0, suv = 0, suuu = 0, svvv = 0, suvv = 0, svuu = 0;
    for (const auto& p : pts) {
        const double u = p.x() - m.x(), v = p.y() - m.y();
        suu += u * u, svv += v * v, suv += u * v;
        suuu += u * u * u, svvv += v * v * v, suvv += u * v * v, svuu += v * u * u;
    }
    const double det = suu * svv - suv * suv;
    if (!(std::abs(det) > CONSTRUCTION_COLLINEAR_TOL * (suu + svv) * (suu + svv))) return std::nullopt;
    const double bu = 0.5 * (suuu + suvv), bv = 0.5 * (svvv + svuu);
    const Point2 c(m.x() + (bu * svv - bv * suv) / det, m.y() + (suu * bv - suv * bu) / det);
    double r = 0;
    for (const auto& p : pts) r += (p - c).norm();
    return std::pair{c, r / n};
}

}

Result<ConstructionShape> constructionShape(const Ctx& c, const doc::SheetConstruction& cs) {
    ConstructionShape s;
    for (const auto& p : cs.points) {
        const Point2 first = s.points.empty() ? Point2(0, 0) : s.points.front();
        auto q = pointOf(c, p, cs.kind, s.points.size() == 1 ? &first : nullptr);
        if (!q) {
            if (!s.bindError) s.bindError = q.error();
            s.points.emplace_back(p.xy[0], p.xy[1]);
        } else {
            s.points.push_back(*q);
        }
    }
    const Error degenerate = Error("DRAWING_CONS_DEGENERATE").with("id", cs.id);
    const auto& P = s.points;
    RefGeom& g = s.geom;
    g.depth = g.depthMin = 0;
    if (cs.kind == "line" || cs.kind == "axis") {
        if (P.size() != 2 || (P[1] - P[0]).norm() < DRAWING_MIN_LINE) return degenerate;
        g.kind = RefGeom::Kind::Segment;
        g.a = P[0], g.b = P[1];
        g.p1 = Point3(P[0].x() * c.vp.r + P[0].y() * c.vp.u), g.p2 = Point3(P[1].x() * c.vp.r + P[1].y() * c.vp.u);
        g.dir3 = (g.p2 - g.p1).normalized();
    } else if (cs.kind == "circle") {
        if (P.empty()) return degenerate;
        const double r = cs.radius ? *cs.radius : P.size() > 1 ? (P[1] - P[0]).norm() : 0.0;
        if (!(r >= DRAWING_MIN_LINE)) return degenerate;
        g.kind = RefGeom::Kind::Circle;
        g.center = P[0], g.radius = r;
    } else if (cs.kind == "arc") {
        if (P.size() != 3) return degenerate;
        const Point2 v1 = P[1] - P[0], v2 = P[2] - P[0];
        if (v1.norm() < DRAWING_MIN_LINE || v2.norm() < DRAWING_MIN_LINE) return degenerate;
        g.kind = RefGeom::Kind::Arc;
        g.center = P[0], g.radius = v1.norm();
        g.start = std::atan2(v1.y(), v1.x()), g.end = std::atan2(v2.y(), v2.x());
        if (g.end <= g.start) g.end += 2 * PI;
        if (g.end - g.start < 1e-9) return degenerate;
    } else if (cs.kind == "pitchCircle") {
        if (P.size() < 3) return degenerate;
        const auto f = fitCircle(P);
        if (!f || f->second < DRAWING_MIN_LINE) return degenerate;
        g.kind = RefGeom::Kind::Circle;
        g.center = f->first, g.radius = f->second;
    } else {
        return Error("API_INVALID_DEFINITION").with("detail", std::string("kind"));
    }
    return s;
}

Result<RefGeom> constructionRefGeom(const Ctx& c, const std::string& id) {
    const int ci = c.sheet ? c.sheet->constructionIndex(id) : -1;
    if (ci < 0) return Error("DRAWING_DIM_REF_LOST").with("name", id);
    const doc::SheetConstruction& cs = c.sheet->constructions()[size_t(ci)];
    if (cs.view != c.viewId) return badRefs("refs");
    auto s = constructionShape(c, cs);
    if (!s) return badRefs("zero");
    if (s->bindError && s->bindError->code == "DRAWING_CONS_BAD_REF" && bindingDepth() > 0) return badRefs("refs");
    return s->geom;
}

}

namespace {

using dimdetail::RefGeom;

LineType constructionLineType(const doc::SheetConstruction& cs) {
    const std::string& l = cs.line.empty() ? defaultConstructionLine(cs.kind) : cs.line;
    return l == "dashDot"      ? LineType::DashDot
           : l == "dashed"     ? LineType::Dashed
           : l == "dashDotDot" ? LineType::DashDotDot
           : l == "dashDotThick" ? LineType::DashDotThick
           : l == "wavy"       ? LineType::Wavy
                               : LineType::Solid;
}

std::vector<Primitive> constructionPrims(const dimdetail::Ctx& c, const doc::SheetConstruction& cs, const RefGeom& g) {
    Primitive p;
    p.lineType = constructionLineType(cs);
    p.weight = p.lineType == LineType::DashDotThick ? Weight::Medium : Weight::Thin;
    p.role = "cons:" + cs.id;
    if (g.kind == RefGeom::Kind::Segment) {
        p.kind = PrimitiveKind::Line;
        Point2 a = c.T(g.a), b = c.T(g.b);
        if (cs.kind == "axis") {
            const Point2 d = (b - a).normalized();
            a -= CONSTRUCTION_AXIS_OVERSHOOT_MM * d, b += CONSTRUCTION_AXIS_OVERSHOOT_MM * d;
        }
        p.points = {a, b};
        if (cs.line == "zigzag" && (b - a).norm() > 8) {
            const Point2 t = (b - a).normalized(), nu(-t.y(), t.x()), M = (a + b) / 2;
            p.kind = PrimitiveKind::Polyline;
            p.points = {a, M - 2 * t, M - t + 2.5 * nu, M + t - 2.5 * nu, M + 2 * t, b};
        }
    } else {
        p.kind = g.kind == RefGeom::Kind::Arc ? PrimitiveKind::Arc : PrimitiveKind::Circle;
        p.center = c.T(g.center);
        p.radius = g.radius * c.vp.scale;
        p.start = g.start, p.end = g.end;
    }
    return {p};
}

}

const std::string& contract::defaultConstructionLine(const std::string& kind) {
    static const std::string solid = "solid", dashDot = "dashDot";
    return kind == "pitchCircle" || kind == "axis" ? dashDot : solid;
}

Result<ConstructionPreview> contract::previewConstruction(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet,
                                                const doc::SheetConstruction& cs, const ModelProvider& models, const SheetGraphics* built) {
    bool viewError = false;
    auto su = dimdetail::setup(sheet, cs.view, models, viewError, built);
    if (!su) {
        if (su.error().code == "DRAWING_DIM_VIEW_NOT_FOUND") return Error("DRAWING_CONS_VIEW_NOT_FOUND").with("view", cs.view);
        return su.error();
    }
    const dimdetail::Ctx c = dimdetail::makeCtx(d, &drawing, sheet, cs.view, *su, models, nullptr);
    auto s = dimdetail::constructionShape(c, cs);
    if (!s) return s.error();
    ConstructionPreview out;
    out.construction = cs;
    out.primitives = constructionPrims(c, cs, s->geom);
    for (const auto& q : s->points) out.points.push_back(c.T(q));
    out.error = s->bindError;
    return out;
}

void appendConstructions(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet, const ModelProvider& models,
                         SheetGraphics& out) {
    for (const auto& cs : sheet.constructions()) {
        if (std::find(out.pending.begin(), out.pending.end(), cs.view) != out.pending.end()) {
            out.pending.push_back(cs.id);
            continue;
        }
        if (std::any_of(out.errors.begin(), out.errors.end(), [&](const ViewError& e) { return e.view == cs.view; })) continue;
        auto r = previewConstruction(d, drawing, sheet, cs, models, &out);
        if (!r) {
            if (r.error().code == VIEW_PENDING) out.pending.push_back(cs.id);
            else out.errors.push_back({cs.id, r.error()});
            continue;
        }
        for (auto& p : r->primitives) out.primitives.push_back(std::move(p));
        if (r->error) out.errors.push_back({cs.id, *r->error});
    }
}

}
