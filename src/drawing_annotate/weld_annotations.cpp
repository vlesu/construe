// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_annotate/weld_annotations.h"
#include "drawing_annotate/sheet_room.h"
#include "drawing_views/primitive_builders.h"

#include "drawing_views/render.h"
#include "drawing_annotate/sheet_marks.h"
#include "drawing_views/standard.h"
#include "drawing_views/view_parts.h"
#include "drawing_annotate/weld_geometry.h"
#include "regen/assembly_model.h"
#include "regen_assembly/assembly_solve.h"
#include "regen/names.h"
#include "base_geom/geom2.h"
#include "kernel/algorithms.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_tessellation.h"
#include "kernel/tessellation.h"
#include "kernel/tolerances.h"
#include "regen/rebuild.h"
#include "regen/part_queries.h"
#include "regen/connections.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>
#include <set>

namespace construe::drawing {

WeldValues contract::weldValues(const doc::Document& d, const Json& weld) {
    WeldValues out;
    const auto vars = regen::documentVariables(d);
    const auto units = regen::documentUnits(d);
    auto eval = [&](const Json* text, const char* name, std::optional<double>& into) {
        if (!text || !text->is_string() || out.error) return;
        auto q = expr::evaluateField(text->get<std::string>(), expr::LENGTH, vars.env(), units);
        if (!q) {
            out.error = Error("WELD_BAD_VALUE").with("name", std::string(name));
            return;
        }
        into = q->value;
    };
    if (weld.contains("leg")) eval(&weld["leg"], "leg", out.leg);
    if (weld.contains("intermittent")) {
        const auto& im = weld["intermittent"];
        eval(im.contains("length") ? &im["length"] : nullptr, "length", out.length);
        eval(im.contains("pitch") ? &im["pitch"] : nullptr, "pitch", out.pitch);
    }
    if (weld.contains("reverse") && weld["reverse"].is_object() && weld["reverse"].contains("leg"))
        eval(&weld["reverse"]["leg"], "reverseLeg", out.reverseLeg);
    if (weld.contains("diameter")) eval(&weld["diameter"], "diameter", out.diameter);
    if (weld.contains("spacing") && weld["spacing"].is_object() && weld["spacing"].contains("pitch"))
        eval(&weld["spacing"]["pitch"], "pitch", out.pitch);
    if (out.error) return out;
    if (out.leg && *out.leg <= 0) out.error = Error("WELD_BAD_VALUE").with("name", std::string("leg"));
    else if (out.length && *out.length <= 0) out.error = Error("WELD_BAD_VALUE").with("name", std::string("length"));
    else if (out.pitch && out.length && *out.pitch <= *out.length) out.error = Error("WELD_BAD_VALUE").with("name", std::string("pitch"));
    else if (out.reverseLeg && *out.reverseLeg <= 0) out.error = Error("WELD_BAD_VALUE").with("name", std::string("reverseLeg"));
    else if (out.diameter && *out.diameter <= 0) out.error = Error("WELD_BAD_VALUE").with("name", std::string("diameter"));
    else if (!out.length && out.pitch && *out.pitch <= 0) out.error = Error("WELD_BAD_VALUE").with("name", std::string("pitch"));
    return out;
}

pmi::WeldTexts contract::weldTexts(const WeldValues& v) {
    pmi::WeldTexts t;
    if (v.leg) t.leg = pmi::formatNumber(*v.leg, pmi::WELD_DECIMALS);
    if (v.length) t.length = pmi::formatNumber(*v.length, pmi::WELD_DECIMALS);
    if (v.pitch) t.pitch = pmi::formatNumber(*v.pitch, pmi::WELD_DECIMALS);
    if (v.reverseLeg) t.reverseLeg = pmi::formatNumber(*v.reverseLeg, pmi::WELD_DECIMALS);
    if (v.diameter) t.diameter = pmi::formatNumber(*v.diameter, pmi::WELD_DECIMALS);
    return t;
}

std::optional<std::string> contract::weldLostEdge(const naming::NameTable& names, const Json& weld) {
    if (!weld.contains("edges")) return std::nullopt;
    for (const auto& e : weld["edges"])
        if (naming::resolvedIndices(e.get<std::string>(), naming::EntityKind::Edge, names, true).empty()) return e.get<std::string>();
    return std::nullopt;
}

std::vector<std::vector<Point3>> edgePolylines(const kernel::Kernel& k, const regen::PartState& s, const std::vector<int>& entries) {
    std::vector<std::vector<Point3>> out;
    std::map<int, kernel::CanonicalTopology> topo;
    std::map<int, kernel::Tessellation> tess;
    const double step = 2 * std::numbers::pi / WELD_CIRCLE_SEGMENTS;
    for (int idx : entries) {
        const auto& ee = s.names.edges.at(size_t(idx));
        const kernel::Shape& shape = s.bodies.at(size_t(ee.body)).shape;
        const auto ci = kernel::geometry(k).edgeCurve(shape, ee.logical);
        std::vector<Point3> pl;
        if (ci.kind == kernel::CurveInfo::Kind::Line) {
            pl = {ci.p1, ci.p2};
        } else if (ci.kind == kernel::CurveInfo::Kind::Circle) {
            const Vec3 n = ci.axis.normalized();
            const auto [e1, e2] = regen::orthoPair(n);
            auto at = [&](double phi) { return Point3(ci.center + ci.radius * (std::cos(phi) * e1 + std::sin(phi) * e2)); };
            auto angleOf = [&](const Point3& p) { return std::atan2((p - ci.center).dot(e2), (p - ci.center).dot(e1)); };
            if (ci.closed) {
                for (int i = 0; i <= WELD_CIRCLE_SEGMENTS; ++i) pl.push_back(at(step * i));
            } else {
                if (!topo.count(ee.body)) topo[ee.body] = kernel::canonicalTopology(k, shape);
                const auto& ends = topo[ee.body].logicalEdges.at(size_t(ee.logical)).ends;
                if (ends.size() == 2) {
                    const Point3 A = kernel::measure(k).vertexPoint(shape, ends[0]), B = kernel::measure(k).vertexPoint(shape, ends[1]);
                    const double a0 = angleOf(A);
                    double sweep = geom2::ccwSweep(a0, angleOf(B));
                    if (sweep == 0) sweep = 2 * std::numbers::pi;
                    if (geom2::ccwSweep(a0, angleOf(ee.key)) > sweep) sweep -= 2 * std::numbers::pi;
                    const int n = std::max(1, int(std::ceil(std::abs(sweep) / step - 1e-9)));
                    for (int i = 0; i <= n; ++i) pl.push_back(at(a0 + sweep * i / n));
                    pl.front() = A;
                    pl.back() = B;
                }
            }
        }
        if (pl.empty()) {
            if (!tess.count(ee.body)) {
                auto t = kernel::tessellation(k).tessellate(shape, {WELD_TESS_CHORD, WELD_TESS_ANGLE});
                tess[ee.body] = t ? std::move(*t) : kernel::Tessellation{};
            }
            for (const auto& em : tess[ee.body].edges) {
                if (em.edge != ee.logical) continue;
                for (const auto& f : em.polylines) {
                    std::vector<Point3> q;
                    for (size_t i = 0; i + 2 < f.size(); i += 3) q.emplace_back(f[i], f[i + 1], f[i + 2]);
                    if (q.size() >= 2) out.push_back(std::move(q));
                }
            }
            continue;
        }
        out.push_back(std::move(pl));
    }
    return out;
}

std::vector<std::vector<Point3>> weldPolylines(const kernel::Kernel& k, const regen::PartState& s, const Json& weld) {
    std::vector<std::vector<Point3>> out;
    if (weld.contains("faces")) {
        for (auto& p : weldPath(k, s, weld).pieces) out.push_back(std::move(p.points));
        return out;
    }
    if (!weld.contains("edges")) return out;
    std::vector<int> entries;
    for (const auto& ref : weld["edges"])
        for (int idx : naming::resolvedIndices(ref.get<std::string>(), naming::EntityKind::Edge, s.names, true)) entries.push_back(idx);
    return edgePolylines(k, s, entries);
}

namespace {

double curveDist(const Point2& p, const kernel::ViewCurve& c) {
    switch (c.kind) {
        case kernel::ViewCurve::Kind::Line: return geom2::distToSegment(p, c.p1, c.p2);
        case kernel::ViewCurve::Kind::Circle: return std::abs((p - c.center).norm() - c.radius);
        case kernel::ViewCurve::Kind::Arc: {
            const double a = std::atan2(p.y() - c.center.y(), p.x() - c.center.x());
            if (geom2::ccwSweep(c.start, a) <= c.end - c.start) return std::abs((p - c.center).norm() - c.radius);
            const Point2 s = c.center + c.radius * Point2(std::cos(c.start), std::sin(c.start));
            const Point2 e = c.center + c.radius * Point2(std::cos(c.end), std::sin(c.end));
            return std::min((p - s).norm(), (p - e).norm());
        }
        case kernel::ViewCurve::Kind::Polyline: {
            double best = 1e300;
            for (size_t i = 0; i + 1 < c.points.size(); ++i) best = std::min(best, geom2::distToSegment(p, c.points[i], c.points[i + 1]));
            return best;
        }
    }
    return 1e300;
}

bool nearCurve(const Point2& p, const std::vector<kernel::ViewCurve>& curves, double tol) {
    return std::any_of(curves.begin(), curves.end(), [&](const kernel::ViewCurve& c) { return curveDist(p, c) <= tol; });
}

struct Run {
    bool visible = true;
    std::vector<Point2> points;
    double length() const {
        double l = 0;
        for (size_t i = 0; i + 1 < points.size(); ++i) l += (points[i + 1] - points[i]).norm();
        return l;
    }
};

std::vector<Run> imageRuns(const std::vector<std::vector<Point3>>& polys, const ViewMapping& m, const kernel::HlrProjection& pr) {
    std::vector<Run> runs;
    const double step = WELD_SAMPLE_MM / m.scale, tol = WELD_MATCH_MM / m.scale;
    for (const auto& pl : polys) {
        Run cur;
        bool open = false;
        for (size_t i = 0; i + 1 < pl.size(); ++i) {
            const Point2 a = m.toView(pl[i]), b = m.toView(pl[i + 1]);
            const double len = (b - a).norm();
            if (len < 1e-12) continue;
            const int n = std::max(1, int(std::ceil(len / step - 1e-9)));
            for (int j = 0; j < n; ++j) {
                const Point2 p0 = a + (b - a) * (double(j) / n), p1 = a + (b - a) * (double(j + 1) / n);
                const Point2 mid = (p0 + p1) / 2;
                bool vis = true;
                if (!nearCurve(mid, pr.visible, tol) && !nearCurve(mid, pr.visibleSmooth, tol) && (nearCurve(mid, pr.hidden, tol) || nearCurve(mid, pr.hiddenSmooth, tol)))
                    vis = false;
                if (!open || cur.visible != vis) {
                    if (open) runs.push_back(std::move(cur));
                    cur = Run{vis, {m.toSheet(p0)}};
                    open = true;
                }
                cur.points.push_back(m.toSheet(p1));
            }
        }
        if (open) runs.push_back(std::move(cur));
    }
    return runs;
}

std::vector<std::vector<Point2>> spotCross(const Point2& p, const ViewMapping& m) {
    const Point2 c = m.toSheet(p);
    return {{c - Point2(WELD_SPOT_MM, 0), c + Point2(WELD_SPOT_MM, 0)}, {c - Point2(0, WELD_SPOT_MM), c + Point2(0, WELD_SPOT_MM)}};
}

std::vector<Run> spotRuns(const std::vector<Point3>& spots, const ViewMapping& m, const kernel::HlrProjection& pr);

Primitive polylinePrim(std::vector<Point2> pts, LineType lt, Weight w, const std::string& role, bool closed = false, bool filled = false) {
    Primitive p;
    p.kind = PrimitiveKind::Polyline;
    p.points = std::move(pts);
    p.closed = closed;
    p.filled = filled;
    p.lineType = lt;
    p.weight = w;
    p.role = role;
    return p;
}

void appendGlyph(const pmi::Glyph& g, const Point2& origin, double h, const std::string& role, std::vector<Primitive>& out) {
    for (const auto& pl : g.polylines) {
        std::vector<Point2> pts;
        for (const auto& q : pl) pts.push_back(origin + h * q);
        out.push_back(polylinePrim(std::move(pts), LineType::Solid, Weight::Thin, role));
    }
    for (const auto& c : g.circles) {
        Primitive p;
        p.kind = PrimitiveKind::Circle;
        p.center = origin + h * c.center;
        p.radius = h * c.r;
        p.role = role;
        out.push_back(std::move(p));
    }
    for (const auto& f : g.filled) {
        std::vector<Point2> pts;
        for (const auto& q : f) pts.push_back(origin + h * q);
        out.push_back(polylinePrim(std::move(pts), LineType::Solid, Weight::Thin, role, true, true));
    }
}

Primitive sameWeldHeadText(const SameWeld& same, const Point2& S, const Point2& E, const Point2& o, const std::string& role) {
    Point2 along = o;
    if (along.x() < 0 || (along.x() == 0 && along.y() < 0)) along = -along;
    const Point2 up(-along.y(), along.x());
    return makeText(Point2((S + E) / 2 + WELD_TEXT_GAP_MM * up), std::to_string(same.count) + "№" + std::to_string(same.number), WELD_TEXT_MM,
                    "center bottom", role, std::atan2(along.y(), along.x()));
}

Primitive circlePrim(const Point2& c, double r, const std::string& role) {
    Primitive p;
    p.kind = PrimitiveKind::Circle;
    p.center = c;
    p.radius = r;
    p.role = role;
    return p;
}

void appendGlyphMirrored(const pmi::Glyph& g, const Point2& origin, double h, double sx, double sy, const std::string& role,
                         std::vector<Primitive>& out) {
    pmi::Glyph m = g;
    for (auto* set : {&m.polylines, &m.filled})
        for (auto& pl : *set)
            for (auto& q : pl) q = Point2(sx * q.x(), sy * q.y());
    for (auto& c : m.circles) c.center = Point2(sx * c.center.x(), sy * c.center.y());
    appendGlyph(m, origin, h, role, out);
}

void appendIsoDesignation(const Json& w, const pmi::WeldIso& iso, const Point2& S, const Point2& E, bool back, const std::string& role,
                          std::vector<Primitive>& out, const std::optional<SameWeld>& same) {
    const double h = WELD_TEXT_MM, gap = WELD_TEXT_GAP_MM;
    const Point2 o = (E - S).norm() > 0 ? Point2((E - S).normalized()) : Point2(std::cos(std::numbers::pi / 4), std::sin(std::numbers::pi / 4));
    const Point2 t(-o.y(), o.x());
    const Point2 B = S + ARROW_HEAD_LEN_MM * o;
    out.push_back(polylinePrim({S, B + WELD_ARROW_HALF_MM * t, B - WELD_ARROW_HALF_MM * t}, LineType::Solid, Weight::Thin, role, true, true));
    out.push_back(makeLine(S, E, LineType::Solid, Weight::Thin, role));
    const bool numberOnly = same.has_value() && !same->head;
    auto textW = [&](const std::string& x) { return x.empty() ? 0.0 : textWidthOrEstimate(x, h); };
    auto symbolsW = [&](const pmi::WeldIsoSide& sd) {
        double x = 0;
        for (const auto& k : sd.symbols) x += pmi::weldIsoGlyph(k).advance * h;
        return x;
    };
    const pmi::WeldIsoSide* sides[2] = {&iso.arrow, iso.other ? &*iso.other : nullptr};
    double sizeW = 0, symW = 0, restW = 0;
    for (const auto* sd : sides) {
        if (!sd) continue;
        sizeW = std::max(sizeW, textW(sd->size));
        symW = std::max(symW, symbolsW(*sd));
        double r = sd->length.empty() ? 0 : gap + textW(sd->length);
        if (iso.staggered) r += gap + pmi::weldIsoGlyph("stagger").advance * h;
        if (sd->roughness) r += gap + pmi::weldGlyph("roughness").advance * h + textW(*sd->roughness);
        restW = std::max(restW, r);
    }
    const double rowW = numberOnly ? textW("№" + std::to_string(same->number)) : (sizeW > 0 ? sizeW + gap : 0) + symW + restW;
    const bool left = E.x() < S.x();
    const double x0 = left ? E.x() - gap - rowW : E.x() + gap;
    const double xEnd = left ? x0 - gap : x0 + rowW + gap;
    out.push_back(makeLine(E, Point2(xEnd, E.y()), LineType::Solid, Weight::Thin, role));
    const bool dashed = !numberOnly && !iso.centered && !iso.other;
    const double yDash = E.y() - WELD_ISO_DASH_MM;
    if (dashed) out.push_back(makeLine(Point2(E.x(), yDash), Point2(xEnd, yDash), LineType::Dashed, Weight::Thin, role));
    auto placeSide = [&](const pmi::WeldIsoSide& sd, double y0, double sy) {
        const char* align = sy > 0 ? "left bottom" : "left top";
        const double ty = y0 + sy * gap;
        double x = x0;
        if (!sd.size.empty()) out.push_back(makeText(Point2(x0 + sizeW - textW(sd.size), ty), sd.size, h, align, role));
        x = x0 + (sizeW > 0 ? sizeW + gap : 0);
        const double xSym = x;
        for (const auto& k : sd.symbols) {
            const auto g = pmi::weldIsoGlyph(k);
            appendGlyphMirrored(g.glyph, Point2(x, y0), h, 1, sy, role, out);
            x += g.advance * h;
        }
        for (size_t i = 0; i < sd.contour.size(); ++i)
            appendGlyphMirrored(pmi::weldIsoGlyph(sd.contour[i]).glyph, Point2(xSym, y0 + sy * (1.3 + 1.3 * double(i)) * h), h, 1, sy, role, out);
        x = x0 + (sizeW > 0 ? sizeW + gap : 0) + symW;
        if (!sd.length.empty()) {
            x += gap;
            out.push_back(makeText(Point2(x, ty), sd.length, h, align, role));
            x += textW(sd.length);
        }
        if (iso.staggered && sy > 0) {
            x += gap;
            appendGlyph(pmi::weldIsoGlyph("stagger").glyph, Point2(x, y0), h, role, out);
            x += pmi::weldIsoGlyph("stagger").advance * h;
        }
        if (sd.roughness) {
            x += gap;
            auto g = pmi::weldGlyph("roughness");
            appendGlyphMirrored(g.glyph, Point2(x, sy > 0 ? y0 + gap : y0 - gap - h), h, 1, 1, role, out);
            x += g.advance * h;
            out.push_back(makeText(Point2(x, ty), *sd.roughness, h, align, role));
        }
    };
    if (numberOnly) {
        const double y0 = back ? (dashed ? yDash : E.y()) : E.y();
        out.push_back(makeText(Point2(x0, back ? y0 - gap : y0 + gap), "№" + std::to_string(same->number), h, back ? "left top" : "left bottom", role));
    } else if (iso.centered) {
        placeSide(iso.arrow, E.y(), 1);
    } else if (iso.other) {
        placeSide(iso.arrow, E.y(), 1);
        placeSide(*iso.other, E.y(), -1);
    } else if (back) {
        placeSide(iso.arrow, yDash, -1);
    } else {
        placeSide(iso.arrow, E.y(), 1);
    }
    if (!numberOnly && !iso.tail.empty()) {
        appendGlyphMirrored(pmi::weldIsoGlyph("tail").glyph, Point2(xEnd, E.y()), h, left ? -1 : 1, 1, role, out);
        out.push_back(makeText(Point2(left ? xEnd - h : xEnd + h, E.y()), iso.tail, h, left ? "right middle" : "left middle", role));
    }
    if (w.value("allAround", false)) out.push_back(circlePrim(E, pmi::WELD_CIRCLE_R * h, role));
    if (w.value("field", false)) appendGlyph(pmi::weldIsoGlyph("flag").glyph, E, h, role, out);
    if (same && same->head) out.push_back(sameWeldHeadText(*same, S, E, o, role));
}

}

void appendWeldDesignation(const Json& w, const pmi::WeldTexts& texts, const Point2& S, const Point2& E, bool fromHidden,
                           const std::string& role, std::vector<Primitive>& out, const std::optional<SameWeld>& same, bool iso) {
    const bool back = fromHidden || w.value("side", std::string()) == "back";
    if (iso)
        if (auto d = pmi::weldIso(w, texts)) return appendIsoDesignation(w, *d, S, E, back, role, out, same);
    const double h = WELD_TEXT_MM;
    const Point2 o = (E - S).norm() > 0 ? Point2((E - S).normalized()) : Point2(std::cos(std::numbers::pi / 4), std::sin(std::numbers::pi / 4));
    const Point2 t(-o.y(), o.x());
    const Point2 B = S + ARROW_HEAD_LEN_MM * o;
    out.push_back(polylinePrim({S, B, B + WELD_ARROW_HALF_MM * t}, LineType::Solid, Weight::Thin, role, true, true));
    out.push_back(makeLine(S, E, LineType::Solid, Weight::Thin, role));
    if (const std::string j = pmi::weldJoining(w); !j.empty()) appendGlyph(pmi::weldGlyph(j).glyph, (S + E) / 2, h, role, out);
    if (same && same->unnumbered && !same->head) return;
    const bool numberOnly = same && !same->head;
    const auto items = numberOnly ? std::vector<pmi::WeldLabelItem>{{pmi::WeldLabelItem::Kind::Text, "№" + std::to_string(same->number), {}}}
                                  : pmi::weldLabel(w, texts);
    const auto reverse = numberOnly ? std::vector<pmi::WeldLabelItem>{} : pmi::weldReverseLabel(w, texts);
    auto widthOf = [&](const std::vector<pmi::WeldLabelItem>& line) {
        double width = 0;
        for (const auto& it : line) width += it.kind == pmi::WeldLabelItem::Kind::Text ? textWidthOrEstimate(it.text, h) : pmi::weldGlyph(it.glyph).advance * h;
        return width;
    };
    const double width = std::max(widthOf(items), widthOf(reverse));
    const bool left = E.x() < S.x();
    const double x0 = left ? E.x() - WELD_TEXT_GAP_MM - width : E.x() + WELD_TEXT_GAP_MM;
    std::vector<Primitive> label;
    auto place = [&](const std::vector<pmi::WeldLabelItem>& line, bool below) {
        double x = x0;
        for (const auto& it : line) {
            if (it.kind == pmi::WeldLabelItem::Kind::Text) {
                const Point2 at(x, below ? E.y() - WELD_TEXT_GAP_MM : E.y() + WELD_TEXT_GAP_MM);
                label.push_back(makeText(at, it.text, h, below ? "left top" : "left bottom", role));
                x += textWidthOrEstimate(it.text, h);
            } else {
                auto g = pmi::weldGlyph(it.glyph);
                if (below && (it.glyph == "roughness" || it.glyph == "removeReinforcement" || it.glyph == "smooth")) {
                    for (auto& pl : g.glyph.polylines)
                        for (auto& q : pl) q.y() = 1 - q.y();
                    for (auto& c : g.glyph.circles) c.center.y() = 1 - c.center.y();
                }
                appendGlyph(g.glyph, Point2(x, below ? E.y() - WELD_TEXT_GAP_MM - h : E.y() + WELD_TEXT_GAP_MM), h, role, label);
                x += g.advance * h;
            }
        }
    };
    place(items, back);
    place(reverse, !back);
    const double x = x0 + width;
    if (left) out.push_back(makeLine(Point2(x0 - WELD_TEXT_GAP_MM, E.y()), E, LineType::Solid, Weight::Thin, role));
    else out.push_back(makeLine(E, Point2(x + WELD_TEXT_GAP_MM, E.y()), LineType::Solid, Weight::Thin, role));
    const bool around = w.value("allAround", false);
    if (around) out.push_back(circlePrim(E, pmi::WELD_CIRCLE_R * h, role));
    if (w.value("field", false)) appendGlyph(pmi::weldFlagGlyph(around), E, h, role, out);
    for (auto& p : label) out.push_back(std::move(p));
    if (same && same->head && !same->unnumbered) out.push_back(sameWeldHeadText(*same, S, E, o, role));
}

namespace {

bool imageView(const doc::DrawingView& v) { return v.kind() == "base" || v.kind() == "projected"; }
bool cutView(const doc::DrawingView& v) { return v.kind() == "section" || v.kind() == "detail"; }

}

CutClip cutClip(const doc::Sheet& sheet, const doc::DrawingView& v, const ViewMapping& m, const ModelProvider& models) {
    CutClip c;
    c.origin = m.cutOrigin;
    c.n = m.n;
    c.sectionOnly = v.kind() == "section" && v.sectionOnly();
    c.circles = detailCircles(sheet, v.id(), &models);
    c.tol = WELD_MATCH_MM / m.scale;
    return c;
}

bool keptBy(const CutClip& c, const ViewMapping& m, const Point3& P) {
    if (c.origin) {
        const double s = (P - *c.origin).dot(c.n);
        if (s > c.tol || (c.sectionOnly && s < -c.tol)) return false;
    }
    const Point2 q = m.toView(P);
    for (const auto& [center, r] : c.circles)
        if ((q - center).norm() > r + DETAIL_CIRCLE_EPS_MM) return false;
    return true;
}

std::vector<std::vector<Point3>> keptPolylines(const std::vector<std::vector<Point3>>& polys, const CutClip& c, const ViewMapping& m) {
    std::vector<std::vector<Point3>> out;
    const double step = WELD_SAMPLE_MM / m.scale;
    for (const auto& pl : polys) {
        std::vector<Point3> cur;
        for (size_t i = 0; i + 1 < pl.size(); ++i) {
            const Point3 a = pl[i], b = pl[i + 1];
            const double len = (b - a).norm();
            if (len < 1e-12) continue;
            const int n = std::max(1, int(std::ceil(len / step - 1e-9)));
            for (int j = 0; j < n; ++j) {
                const Point3 p0 = a + (b - a) * (double(j) / n), p1 = a + (b - a) * (double(j + 1) / n);
                if (!keptBy(c, m, Point3((p0 + p1) / 2))) {
                    if (cur.size() >= 2) out.push_back(std::move(cur));
                    cur.clear();
                    continue;
                }
                if (cur.empty()) cur.push_back(p0);
                cur.push_back(p1);
            }
        }
        if (cur.size() >= 2) out.push_back(std::move(cur));
    }
    return out;
}

namespace {

double primitiveDist(const Point2& p, const Primitive& q) {
    switch (q.kind) {
        case PrimitiveKind::Line: return q.points.size() >= 2 ? geom2::distToSegment(p, q.points[0], q.points[1]) : 1e300;
        case PrimitiveKind::Polyline: {
            double best = 1e300;
            for (size_t i = 0; i + 1 < q.points.size(); ++i) best = std::min(best, geom2::distToSegment(p, q.points[i], q.points[i + 1]));
            if (q.closed && q.points.size() >= 2) best = std::min(best, geom2::distToSegment(p, q.points.back(), q.points.front()));
            return best;
        }
        case PrimitiveKind::Circle: return std::abs((p - q.center).norm() - q.radius);
        case PrimitiveKind::Arc: {
            const double a = std::atan2(p.y() - q.center.y(), p.x() - q.center.x());
            if (geom2::ccwSweep(q.start, a) <= geom2::ccwSweep(q.start, q.end)) return std::abs((p - q.center).norm() - q.radius);
            const Point2 s = q.center + q.radius * Point2(std::cos(q.start), std::sin(q.start));
            const Point2 e = q.center + q.radius * Point2(std::cos(q.end), std::sin(q.end));
            return std::min((p - s).norm(), (p - e).norm());
        }
        default: return 1e300;
    }
}

}

bool visibleByLines(const Point2& p, const std::vector<Primitive>& lines) {
    bool nearHidden = false;
    for (const auto& q : lines) {
        if (primitiveDist(p, q) > WELD_MATCH_MM) continue;
        if (q.lineType == LineType::Solid) return true;
        nearHidden = nearHidden || q.lineType == LineType::Dashed;
    }
    return !nearHidden;
}

namespace {

std::optional<std::vector<Primitive>> drawnLinesWithHidden(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet,
                                                           const std::string& viewId, const ModelProvider& models) {
    doc::Sheet copy = sheet;
    std::string id = viewId;
    for (int guard = 0; !id.empty() && guard < 64; ++guard) {
        const int vi = copy.viewIndex(id);
        if (vi < 0) break;
        copy.views()[size_t(vi)].hiddenLines() = true;
        id = copy.views()[size_t(vi)].parent();
    }
    return viewDrawnLines(d, drawing, copy, viewId, models);
}

std::vector<Run> cutRuns(const std::vector<std::vector<Point3>>& kept, const ViewMapping& m, const std::vector<Primitive>& lines) {
    std::vector<Run> runs;
    const double step = WELD_SAMPLE_MM / m.scale;
    for (const auto& pl : kept) {
        Run cur;
        bool open = false;
        for (size_t i = 0; i + 1 < pl.size(); ++i) {
            const Point2 a = m.toView(pl[i]), b = m.toView(pl[i + 1]);
            const double len = (b - a).norm();
            if (len < 1e-12) continue;
            const int n = std::max(1, int(std::ceil(len / step - 1e-9)));
            for (int j = 0; j < n; ++j) {
                const Point2 p0 = a + (b - a) * (double(j) / n), p1 = a + (b - a) * (double(j + 1) / n);
                const bool vis = visibleByLines(m.toSheet((p0 + p1) / 2), lines);
                if (!open || cur.visible != vis) {
                    if (open) runs.push_back(std::move(cur));
                    cur = Run{vis, {m.toSheet(p0)}};
                    open = true;
                }
                cur.points.push_back(m.toSheet(p1));
            }
        }
        if (open) runs.push_back(std::move(cur));
    }
    return runs;
}

Json shownEdges(const doc::Element& asmEl, const Json& w) {
    auto shown = [&](const std::string& ref) {
        const std::string top = regen::refTopInstance(ref);
        for (const auto& in : asmEl.instances())
            if (in.id() == top && (in.hidden() || in.suppressed())) return false;
        return true;
    };
    const char* hostKey = pmi::weldRefKey(w);
    const Json* host = w.contains(hostKey) && w[hostKey].is_array() && !w[hostKey].empty() ? &w[hostKey][0] : nullptr;
    if (host && host->is_object()) host = host->contains("face") ? &(*host)["face"] : nullptr;
    const bool hostShown = !(host && host->is_string()) || shown(host->get<std::string>());
    Json out = w;
    for (const char* key : {"edges", "faces", "points"}) {
        if (!w.contains(key)) continue;
        out[key] = Json::array();
        if (hostShown)
            for (const auto& e : w[key])
                if (shown(e.get<std::string>())) out[key].push_back(e);
    }
    if (w.contains("facePoints")) {
        out["facePoints"] = Json::array();
        if (hostShown)
            for (const auto& e : w["facePoints"])
                if (e.is_object() && shown(e.value("face", std::string()))) out["facePoints"].push_back(e);
    }
    return out;
}

}

namespace {

std::pair<const doc::Sheet*, std::string> weldView(const doc::Document& d, const ModelProvider& models, const doc::Element& drawing,
                                                   const doc::Sheet& sheet, const doc::Element& el,
                                                   const std::vector<std::vector<Point3>>& polys, bool spots,
                                                   const std::vector<std::string>& selected, const std::vector<Point3>& spotCenters) {
    double L3 = 0;
    for (const auto& pl : polys)
        for (size_t i = 0; i + 1 < pl.size(); ++i) L3 += (pl[i + 1] - pl[i]).norm();
    const doc::Sheet* bestSheet = nullptr;
    std::string bestView;
    double bestL = 0;
    for (const auto& v : sheet.views()) {
        if ((!imageView(v) && !cutView(v)) || std::find(selected.begin(), selected.end(), v.id()) == selected.end()) continue;
        auto tr = viewTriad(sheet, v.id());
        if (!tr || tr->base->refElement() != el.id() || !viewShows(*tr->base, ViewObject::Weld) || viewModelElement(d, *tr->base, &models) != &el)
            continue;
        double L = 0;
        if (cutView(v)) {
            auto m = viewMapping(sheet, v.id(), models);
            if (!m) continue;
            const CutClip clip = cutClip(sheet, v, *m, models);
            if (spots) {
                if (std::any_of(spotCenters.begin(), spotCenters.end(), [&](const Point3& P) { return keptBy(clip, *m, P); })) return {&sheet, v.id()};
                continue;
            }
            for (const auto& pl : keptPolylines(polys, clip, *m))
                for (size_t i = 0; i + 1 < pl.size(); ++i) L += (m->toView(pl[i + 1]) - m->toView(pl[i])).norm();
        } else {
            if (spots) return {&sheet, v.id()};
            for (const auto& pl : polys)
                for (size_t i = 0; i + 1 < pl.size(); ++i) {
                    const Vec3 dv = pl[i + 1] - pl[i];
                    L += Point2(dv.dot(tr->r), dv.dot(tr->u)).norm();
                }
        }
        if (L > 0) return {&sheet, v.id()};
    }
    for (const auto& sh0 : drawing.sheets()) {
        const doc::Sheet& sh = sh0.id() == sheet.id() ? sheet : sh0;
        for (const auto& v : sh.views()) {
            if (!imageView(v) && !cutView(v)) continue;
            auto tr = viewTriad(sh, v.id());
            if (!tr || tr->base->refElement() != el.id() || !viewShows(*tr->base, ViewObject::Weld) ||
                viewModelElement(d, *tr->base, &models) != &el)
                continue;
            double L = 0;
            if (cutView(v)) {
                auto m = viewMapping(sh, v.id(), models);
                if (!m) continue;
                const CutClip clip = cutClip(sh, v, *m, models);
                if (spots) {
                    if (std::any_of(spotCenters.begin(), spotCenters.end(), [&](const Point3& P) { return keptBy(clip, *m, P); })) return {&sh, v.id()};
                    continue;
                }
                for (const auto& pl : keptPolylines(polys, clip, *m))
                    for (size_t i = 0; i + 1 < pl.size(); ++i) L += (m->toView(pl[i + 1]) - m->toView(pl[i])).norm();
            } else {
                if (spots) return {&sh, v.id()};
                for (const auto& pl : polys)
                    for (size_t i = 0; i + 1 < pl.size(); ++i) {
                        const Vec3 dv = pl[i + 1] - pl[i];
                        L += Point2(dv.dot(tr->r), dv.dot(tr->u)).norm();
                    }
            }
            if (L >= WELD_FACING_RATIO * L3 && L > 0) return {&sh, v.id()};
            if (L > bestL) bestSheet = &sh, bestView = v.id(), bestL = L;
        }
    }
    return {bestSheet, bestView};
}

}

namespace {

std::optional<std::string> sameWeldKey(const doc::Document& d, const doc::Element& el, const Json& w) {
    const auto v = weldValues(d, w);
    if (v.error) return std::nullopt;
    return el.id() + '\x1f' + pmi::weldLineText(w, weldTexts(v)) + '\x1f' + (w.value("allAround", false) ? "a" : "") +
           (w.value("openLine", false) ? "o" : "") + (w.value("field", false) ? "f" : "");
}

std::map<std::string, SameWeld> sameWeldGroups(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet,
                                               const ModelProvider& models) {
    std::map<std::string, SameWeld> out;
    if (!drawing.sameWelds()) return out;
    std::map<std::string, std::pair<int, int>> groups;
    std::map<std::string, int> counts;
    std::set<const doc::Element*> counted;
    int next = 0, designated = 0;
    for (const auto& sh0 : drawing.sheets()) {
        const doc::Sheet& sh = sh0.id() == sheet.id() ? sheet : sh0;
        for (const auto& m : sh.marks()) {
            if (m.kind != "weld") continue;
            const auto tr = viewTriad(sh, m.view);
            if (!tr) continue;
            const doc::Element* me = viewModelElement(d, *tr->base, &models);
            const doc::Document* md = viewModelDocument(d, *tr->base, &models);
            if (!me || !me->isAssembly()) continue;
            const doc::Element& el = *me;
            if (counted.insert(&el).second)
                for (const auto& w : el.welds())
                    if (auto k = sameWeldKey(*md, el, w)) ++counts[tr->base->refFile() + '\x1f' + *k];
            const Json* weld = nullptr;
            for (const auto& w : el.welds())
                if (w.value("id", std::string()) == m.source) weld = &w;
            if (!weld) continue;
            auto key = sameWeldKey(*md, el, *weld);
            if (!key) continue;
            ++designated;
            *key = tr->base->refFile() + '\x1f' + *key;
            if (counts[*key] < 2) continue;
            auto& g = groups[*key];
            const bool head = g.first == 0;
            if (head) g = {++next, counts[*key]};
            out[m.id] = {g.first, g.second, head};
        }
    }
    if (drawing.weldsUnnumbered() && next == 1 && out.size() == size_t(designated))
        for (auto& [id, s] : out) s.unnumbered = true;
    return out;
}

}

std::optional<WeldStandardNote> weldStandardNote(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet,
                                                 const ModelProvider& models) {
    if (!drawing.weldStandardInNotes() || drawingKind(drawing) != DrawingKind::Gost) return std::nullopt;
    std::set<std::string> standards;
    for (const auto& sh0 : drawing.sheets()) {
        const doc::Sheet& sh = sh0.id() == sheet.id() ? sheet : sh0;
        for (const auto& m : sh.marks()) {
            if (m.kind != "weld") continue;
            const auto tr = viewTriad(sh, m.view);
            if (!tr) continue;
            const doc::Element* me = viewModelElement(d, *tr->base, &models);
            if (!me || !me->isAssembly()) continue;
            const doc::Document& md = *viewModelDocument(d, *tr->base, &models);
            for (const auto& w : me->welds())
                if (w.value("id", std::string()) == m.source && !weldValues(md, w).error) {
                    standards.insert(w.value("standard", std::string()));
                }
        }
    }
    if (standards.size() != 1) return std::nullopt;
    const Json* s = pmi::weldStandard(*standards.begin());
    if (!s) return std::nullopt;
    const std::string head = drawing.sheets().empty() ? sheet.id() : drawing.sheets().front().id();
    return WeldStandardNote{"Сварные швы по " + (*s)["designation"].get<std::string>() + ".", head == sheet.id()};
}

std::optional<WeldStandardNote> weldsNote(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet,
                                         const ModelProvider& models) {
    if (!drawing.weldsInNotes() || drawingKind(drawing) != DrawingKind::Gost) return std::nullopt;
    std::set<std::string> lines;
    for (const auto& sh0 : drawing.sheets()) {
        const doc::Sheet& sh = sh0.id() == sheet.id() ? sheet : sh0;
        for (const auto& m : sh.marks()) {
            if (m.kind != "weld") continue;
            const auto tr = viewTriad(sh, m.view);
            if (!tr) continue;
            const doc::Element* me = viewModelElement(d, *tr->base, &models);
            if (!me || !me->isAssembly()) continue;
            const doc::Document& md = *viewModelDocument(d, *tr->base, &models);
            for (const auto& w : me->welds())
                if (w.value("id", std::string()) == m.source)
                    if (auto k = sameWeldKey(md, *me, w)) lines.insert(*k);
        }
    }
    if (lines.size() != 1) return std::nullopt;
    const std::string& key = *lines.begin();
    if (key.back() != '\x1f') return std::nullopt;
    const size_t a = key.find('\x1f'), b = key.find('\x1f', a + 1);
    const std::string head = drawing.sheets().empty() ? sheet.id() : drawing.sheets().front().id();
    return WeldStandardNote{"Сварные швы " + key.substr(a + 1, b - a - 1) + ".", head == sheet.id()};
}

void appendWelds(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet, const ModelProvider& models,
                 SheetGraphics& out) {
    struct Item {
        const doc::SheetMark* mark;
        const doc::Element* el;
        const Json* weld;
        const doc::DrawingView* base;
        pmi::WeldTexts texts;
        std::vector<Run> runs;
        std::optional<double> pitch;
    };
    std::vector<Item> items;
    forEachViewMark(sheet, "weld", out, [&](const doc::SheetMark& m, const ViewTriad& tr, const ViewPlacement* pl) {
        const int vi = sheet.viewIndex(m.view);
        const doc::Element* el = viewModelElement(d, *tr.base, &models);
        if (el && !el->isAssembly()) el = nullptr;
        const Json* weld = nullptr;
        if (el)
            for (const auto& w : el->welds())
                if (w.value("id", std::string()) == m.source) weld = &w;
        if (!weld) return markLost(out, m, m.source);
        const auto values = weldValues(*viewModelDocument(d, *tr.base, &models), *weld);
        const auto& view = sheet.views()[size_t(vi)];
        if (values.error || !(imageView(view) || cutView(view)) || !viewShows(*tr.base, ViewObject::Weld)) return;
        if (!pl) return;
        items.push_back({&m, el, weld, tr.base, weldTexts(values), {}, values.pitch});
    });
    if (weldStandardNote(d, drawing, sheet, models))
        for (auto& it : items) it.texts.noStandard = true;
    const bool iso = drawingKind(drawing) == DrawingKind::Iso;
    if (iso)
        for (const auto& it : items)
            if (!pmi::weldIso(*it.weld, it.texts))
                out.warnings.push_back({it.mark->view, Error("WELD_ISO_SYMBOL")
                                                           .with("name", it.weld->value("name", std::string()))
                                                           .with("type", it.weld->value("type", std::string()))});
    if (items.empty()) return;
    const kernel::Kernel& k = models.kernel();
    std::map<std::string, std::shared_ptr<const kernel::HlrProjection>> projections;
    std::map<std::string, std::optional<std::vector<Primitive>>> drawn;
    for (auto& it : items) {
        const auto& view = sheet.views()[size_t(sheet.viewIndex(it.mark->view))];
        if (cutView(view)) {
            auto st = viewModel(models, *it.base);
            auto m = viewMapping(sheet, it.mark->view, models);
            if (!st || !*st || !m) continue;
            auto dl = drawn.find(it.mark->view);
            if (dl == drawn.end()) dl = drawn.emplace(it.mark->view, drawnLinesWithHidden(d, drawing, sheet, it.mark->view, models)).first;
            if (!dl->second) continue;
            const CutClip clip = cutClip(sheet, view, *m, models);
            if (weldIsSpot(*it.weld)) {
                for (const Point3& P : weldSpotCenters(k, **st, shownEdges(*it.el, *it.weld), it.pitch))
                    if (keptBy(clip, *m, P) && visibleByLines(m->toSheet(m->toView(P)), *dl->second))
                        for (auto& seg : spotCross(m->toView(P), *m)) it.runs.push_back(Run{true, std::move(seg)});
            } else {
                it.runs = cutRuns(keptPolylines(weldPolylines(k, **st, shownEdges(*it.el, *it.weld)), clip, *m), *m, *dl->second);
            }
            continue;
        }
        auto st = viewModel(models, *it.base);
        if (!st || !*st) continue;
        auto bodies = viewModelBodies(models, *it.base, doc::viewSectionsList(sheet, it.mark->view));
        auto m = viewMapping(sheet, it.mark->view, models);
        if (!bodies || !m) continue;
        if (const auto rims = detail::conventionalRims(**st); !rims.empty()) *bodies = detail::gearConventionalBodies(k, *bodies, rims);
        auto& pr = projections[it.mark->view];
        if (!pr) {
            if (bodies->empty()) {
                pr = std::make_shared<const kernel::HlrProjection>();
            } else {
                const double chordTol = std::clamp(DRAWING_CURVE_TOL / m->scale, kernel::KERNEL_MIN_CHORD, kernel::KERNEL_MAX_CHORD);
                auto r = models.projection(*bodies, kernel::ViewDirection{m->n, m->u}, {chordTol});
                if (!r) continue;
                pr = *r;
            }
        }
        if (weldIsSpot(*it.weld))
            it.runs = spotRuns(weldSpotCenters(k, **st, shownEdges(*it.el, *it.weld), it.pitch), *m, *pr);
        else
            it.runs = imageRuns(weldPolylines(k, **st, shownEdges(*it.el, *it.weld)), *m, *pr);
    }
    for (const auto& it : items) {
        const std::string role = "view:" + it.mark->view + ":weld:" + it.mark->source;
        for (const auto& r : it.runs)
            out.primitives.push_back(polylinePrim(r.points, r.visible ? LineType::Solid : LineType::Dashed,
                                                  !r.visible ? Weight::Thin : pmi::weldJoining(*it.weld).empty() ? Weight::Thick : Weight::Double, role));
    }
    if (weldsNote(d, drawing, sheet, models)) return;
    const auto same = sameWeldGroups(d, drawing, sheet, models);
    auto sameOf = [&](const doc::SheetMark& m) -> std::optional<SameWeld> {
        auto it = same.find(m.id);
        return it == same.end() ? std::nullopt : std::optional<SameWeld>(it->second);
    };
    std::optional<SheetRoom> room;
    std::vector<SheetBox> placedSigns;
    std::vector<LeaderSegment> placedLeaders;
    for (const auto& it : items) {
        if (it.runs.empty()) continue;
        const Point2 o45(std::cos(std::numbers::pi / 4), std::sin(std::numbers::pi / 4));
        Point2 S(0, 0), E(0, 0);
        bool hidden = false;
        std::vector<std::vector<Point2>> polys;
        for (const auto& r : it.runs) polys.push_back(r.points);
        std::optional<std::pair<Point2, size_t>> hit;
        if (it.mark->target) {
            const ViewPlacement* pl = findPlacement(out, it.mark->view);
            const Point2 Tq = pl->toSheet(Point2((*it.mark->target)[0], (*it.mark->target)[1]));
            hit = nearestOnPolylines(polys, Tq);
            if (hit && (hit->first - Tq).norm() > MARK_TARGET_SNAP_MM) hit.reset();
        }
        if (hit) {
            S = hit->first;
            hidden = !it.runs[hit->second].visible;
            E = it.mark->position ? Point2((*it.mark->position)[0], (*it.mark->position)[1]) : Point2(S + WELD_LEADER_MM * o45);
            if ((E - S).norm() < MARK_MIN_LEADER_MM) E = S + MARK_MIN_LEADER_MM * o45;
        } else if (it.mark->position) {
            E = Point2((*it.mark->position)[0], (*it.mark->position)[1]);
            const auto near = nearestOnPolylines(polys, E);
            if (!near) continue;
            S = near->first;
            hidden = !it.runs[near->second].visible;
            if ((E - S).norm() < MARK_MIN_LEADER_MM) E = S + MARK_MIN_LEADER_MM * o45;
        } else {
            const Run* best = nullptr;
            for (bool vis : {true, false}) {
                for (const auto& r : it.runs)
                    if (r.visible == vis && (!best || r.length() > best->length())) best = &r;
                if (best) break;
            }
            const double half = best->length() / 2;
            S = best->points.front();
            double acc = 0;
            for (size_t i = 0; i + 1 < best->points.size(); ++i) {
                const double l = (best->points[i + 1] - best->points[i]).norm();
                if (acc + l >= half && l > 0) {
                    S = best->points[i] + (best->points[i + 1] - best->points[i]) * ((half - acc) / l);
                    break;
                }
                acc += l;
            }
            hidden = !best->visible;
            if (!room) room = sheetRoomDuringBuild(drawing, sheet, out, &models, &d);
            auto signBox = [&](const Point2& e) {
                std::vector<Primitive> probe;
                appendWeldDesignation(*it.weld, it.texts, S, e, hidden, "probe", probe, sameOf(*it.mark), iso);
                return primitivesExtent(probe);
            };
            E = freeLeaderEnd(*room, it.mark->view, S, WELD_LEADER_MM, signBox, placedSigns, placedLeaders);
        }
        const std::string role = "view:" + it.mark->view + ":weldmark:" + it.mark->source;
        {
            std::vector<Primitive> sign;
            appendWeldDesignation(*it.weld, it.texts, S, E, hidden, role, sign, sameOf(*it.mark), iso);
            placedSigns.push_back(primitivesExtent(sign));
            placedLeaders.push_back({S, E});
        }
        appendWeldDesignation(*it.weld, it.texts, S, E, hidden, role, out.primitives, sameOf(*it.mark), iso);
        out.marks.push_back({it.mark->id, E, {role, "view:" + it.mark->view + ":weld:" + it.mark->source}, S});
    }
}

bool contract::weldTargetOnSeam(const doc::Document& d, const doc::Sheet& sheet, const doc::SheetMark& m, const Point2& target,
                      const ModelProvider& models) {
    const int vi = m.kind == "weld" ? sheet.viewIndex(m.view) : -1;
    if (vi < 0 || !(imageView(sheet.views()[size_t(vi)]) || cutView(sheet.views()[size_t(vi)]))) return false;
    const auto tr = viewTriad(sheet, m.view);
    if (!tr || !viewShows(*tr->base, ViewObject::Weld)) return false;
    const doc::Element* me = viewModelElement(d, *tr->base, &models);
    if (!me || !me->isAssembly()) return false;
    const doc::Element& el = *me;
    const Json* weld = nullptr;
    for (const auto& w : el.welds())
        if (w.value("id", std::string()) == m.source) weld = &w;
    if (!weld) return false;
    const auto wv = weldValues(*viewModelDocument(d, *tr->base, &models), *weld);
    if (wv.error) return false;
    auto st = models.model(tr->base->refFile(), el.id());
    auto map = viewMapping(sheet, m.view, models);
    if (!st || !*st || !map) return false;
    std::vector<std::vector<Point2>> polys;
    const bool spotWeld = weldIsSpot(*weld);
    const auto& view = sheet.views()[size_t(vi)];
    const std::optional<CutClip> clip = cutView(view) ? std::optional<CutClip>(cutClip(sheet, view, *map, models)) : std::nullopt;
    if (spotWeld)
        for (const Point3& P : weldSpotCenters(models.kernel(), **st, shownEdges(el, *weld), wv.pitch))
            if (!clip || keptBy(*clip, *map, P))
                for (auto& seg : spotCross(map->toView(P), *map)) polys.push_back(std::move(seg));
    auto lines = weldPolylines(models.kernel(), **st, shownEdges(el, *weld));
    if (clip) lines = keptPolylines(lines, *clip, *map);
    if (!spotWeld)
    for (const auto& p3 : lines) {
        std::vector<Point2> q;
        for (const auto& P : p3) q.push_back(map->toSheet(map->toView(P)));
        polys.push_back(std::move(q));
    }
    if (!insideDetailCircles(sheet, m.view, target, &models)) return false;
    const Point2 Tq = map->toSheet(target);
    const auto near = nearestOnPolylines(polys, Tq);
    return near && (near->first - Tq).norm() <= MARK_TARGET_SNAP_MM;
}

std::vector<doc::SheetMark> weldMarks(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet,
                                      const ModelProvider& models, const std::vector<std::string>& views) {
    std::vector<doc::SheetMark> out;
    struct Asm {
        const doc::Element* el;
        const doc::Document* doc;
        std::string file;
    };
    std::vector<Asm> asms;
    for (const auto& v : sheet.views()) {
        auto tr = viewTriad(sheet, v.id());
        if (!tr) continue;
        const doc::Element* el = viewModelElement(d, *tr->base, &models);
        if (!el) continue;
        if (el->isAssembly() && !el->welds().empty() && std::none_of(asms.begin(), asms.end(), [&](const Asm& a) { return a.el == el; }))
            asms.push_back({el, viewModelDocument(d, *tr->base, &models), tr->base->refFile()});
    }
    if (asms.empty()) return out;
    const kernel::Kernel& k = models.kernel();
    for (const Asm& a : asms) {
        const doc::Element* el = a.el;
        auto st = models.model(a.file, el->id());
        if (!st || !*st) continue;
        for (const auto& w : el->welds()) {
            const auto wv = weldValues(*a.doc, w);
            if (wv.error) continue;
            const bool spots = weldIsSpot(w);
            const auto polys = weldPolylines(k, **st, shownEdges(*el, w));
            const auto centers = spots ? weldSpotCenters(k, **st, shownEdges(*el, w), wv.pitch) : std::vector<Point3>{};
            if (spots ? centers.empty() : polys.empty()) continue;
            const auto [where, view] = weldView(d, models, drawing, sheet, *el, polys, spots, views, centers);
            if (where != &sheet) continue;
            doc::SheetMark m;
            m.kind = "weld";
            m.view = view;
            m.source = w.value("id", std::string());
            out.push_back(std::move(m));
        }
    }
    return out;
}

std::vector<std::vector<Point2>> weldSpotSigns(const std::vector<Point3>& spots, const ViewMapping& m, const kernel::HlrProjection& pr) {
    std::vector<std::vector<Point2>> out;
    const double tol = WELD_MATCH_MM / m.scale;
    for (const Point3& P : spots) {
        const Point2 p = m.toView(P);
        const bool visible = nearCurve(p, pr.visible, tol) || nearCurve(p, pr.visibleSmooth, tol) ||
                             !(nearCurve(p, pr.hidden, tol) || nearCurve(p, pr.hiddenSmooth, tol));
        if (!visible) continue;
        for (auto& seg : spotCross(p, m)) out.push_back(std::move(seg));
    }
    return out;
}

namespace {

std::vector<Run> spotRuns(const std::vector<Point3>& spots, const ViewMapping& m, const kernel::HlrProjection& pr) {
    std::vector<Run> runs;
    for (auto& seg : weldSpotSigns(spots, m, pr)) runs.push_back(Run{true, std::move(seg)});
    return runs;
}

}

}
