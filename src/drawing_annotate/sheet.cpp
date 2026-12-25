// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_annotate/sheet.h"
#include "drawing_annotate/sheet_marks.h"
#include "drawing_annotate/sheet_parts.h"
#include "drawing_annotate/sheet_signs.h"
#include "base_geom/constants.h"
#include "base_util/number_format.h"
#include "drawing_annotate/weld_annotations.h"

#include "drawing_annotate/cut_plan.h"
#include "drawing_annotate/dimensions.h"
#include "drawing_views/primitive_builders.h"
#include "drawing_views/standard.h"
#include "doc/model.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <optional>
#include <utility>

namespace construe::drawing {

namespace {

void warnViewsOutsideFrame(const doc::Element& drawing, const doc::Sheet& sheet, SheetGraphics& g) {
    const Rect2 f = sheetField(drawing, sheet, 0).frame;
    constexpr double eps = 1e-6;
    for (const auto& pl : g.placements) {
        const std::string prefix = "view:" + pl.view + ":";
        bool any = false, outside = false;
        auto check = [&](const Point2& q) {
            any = true;
            if (q.x() < f.min.x() - eps || q.x() > f.max.x() + eps || q.y() < f.min.y() - eps || q.y() > f.max.y() + eps) outside = true;
        };
        for (const auto& p : g.primitives) {
            if (p.role.compare(0, prefix.size(), prefix) != 0) continue;
            switch (p.kind) {
                case PrimitiveKind::Arc:
                case PrimitiveKind::Circle:
                    check(p.center - Point2(p.radius, p.radius));
                    check(p.center + Point2(p.radius, p.radius));
                    break;
                case PrimitiveKind::Text: check(p.position); break;
                default:
                    for (const auto& q : p.points) check(q);
            }
            if (outside) break;
        }
        if (any && outside) g.warnings.push_back({pl.view, Error("DRAWING_VIEW_OUTSIDE").with("id", pl.view)});
    }
}

}

SheetGraphics contract::composeSheet(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet, const ModelProvider& models) {
    const ScopedDecimalSeparator separatorScope(drawingDecimalSeparator(drawing));
    const ScopedInchDimensions inchScope(drawingInchDimensions(d, drawing));
    if (isCutPlan(drawing)) return composeCutSheet(d, drawing, sheet, models);
    SheetGraphics g;
    const std::string font = drawingFont(drawing);
    const DrawingFontScope fontScope(font);
    const auto size = sheetSize(drawing, sheet).value_or(SheetSize{});
    g.width = size.width;
    g.height = size.height;
    Primitive trim;
    trim.kind = PrimitiveKind::Polyline;
    trim.points = {Point2(0, 0), Point2(g.width, 0), Point2(g.width, g.height), Point2(0, g.height)};
    trim.closed = true;
    trim.role = "trim";
    g.primitives.push_back(std::move(trim));
    appendFrame(d, drawing, sheet, models, g);
    appendViews(d, drawing, sheet, models, g,
                [&](const std::string& element) { return partItemNumber(d, sheet, element, models); });
    warnViewsOutsideFrame(drawing, sheet, g);
    appendGearTables(d, drawing, sheet, models, g);
    appendSpringDiagrams(d, drawing, sheet, models, g);
    appendAnnotations(d, drawing, sheet, models, g);
    appendWelds(d, drawing, sheet, models, g);
    appendBalloons(d, drawing, sheet, models, g);
    appendViewSigns(d, drawing, sheet, models, g);
    appendPartsLists(d, drawing, sheet, models, g);
    appendConstructions(d, drawing, sheet, models, g);
    appendDimensions(d, drawing, sheet, models, g);
    appendDimensionRoughness(d, drawing, sheet, models, g);
    appendGeneralTolerances(d, drawing, sheet, models, g);
    breakUnderDimensionNumbers(g);
    appendTexts(sheet, g, &models);
    appendTables(drawing, sheet, models, g, &d);
    applyDrawingFont(g.primitives, font);
    return g;
}

namespace {

std::optional<std::pair<double, double>> insideTextBox(const Point2& a, const Point2& b, const Point2& at, double angle, double l,
                                                       double r, double bt, double tp) {
    const Point2 u(std::cos(angle), std::sin(angle)), v(-std::sin(angle), std::cos(angle));
    const Point2 A((a - at).dot(u), (a - at).dot(v)), D((b - a).dot(u), (b - a).dot(v));
    double t0 = 0, t1 = 1;
    auto clip = [&](double p, double q) {
        if (std::abs(p) < 1e-15) return q >= 0;
        const double t = q / p;
        if (p < 0) t0 = std::max(t0, t);
        else t1 = std::min(t1, t);
        return t0 <= t1;
    };
    if (!clip(-D.x(), A.x() - l) || !clip(D.x(), r - A.x()) || !clip(-D.y(), A.y() - bt) || !clip(D.y(), tp - A.y())) return std::nullopt;
    if (t1 - t0 <= 1e-12) return std::nullopt;
    return std::make_pair(t0, t1);
}

}

void breakUnderDimensionNumbers(SheetGraphics& g) {
    struct Box {
        Point2 at;
        double angle, l, r, b, t;
    };
    std::vector<Box> boxes;
    for (const auto& p : g.primitives) {
        if (p.kind != PrimitiveKind::Text || p.role.rfind("dim:", 0) != 0 || p.text.empty()) continue;
        const double w = textWidthOrEstimate(p.text, p.height), h = p.height;
        const double x0 = p.align.rfind("left", 0) == 0 ? 0 : p.align.rfind("right", 0) == 0 ? -w : -w / 2;
        const double y0 = p.align.find("bottom") != std::string::npos ? 0 : p.align.find("top") != std::string::npos ? -h : -h / 2;
        boxes.push_back({p.position, p.angle, x0 - DIM_NUMBER_CLEAR_MM, x0 + w + DIM_NUMBER_CLEAR_MM, y0 - DIM_NUMBER_CLEAR_MM,
                         y0 + h + DIM_NUMBER_CLEAR_MM});
    }
    if (boxes.empty()) return;
    auto breakable = [](const Primitive& p) {
        if (p.kind != PrimitiveKind::Line || p.points.size() != 2) return false;
        if (p.role.rfind("cons:", 0) == 0) return p.lineType == LineType::DashDot || p.lineType == LineType::DashDotDot;
        if (p.role.rfind("view:", 0) != 0) return false;
        const size_t c = p.role.rfind(':');
        const std::string cls = c == std::string::npos ? std::string() : p.role.substr(c + 1);
        return cls == "hatch" || cls == "center";
    };
    std::vector<Primitive> out;
    out.reserve(g.primitives.size());
    for (auto& p : g.primitives) {
        if (!breakable(p)) {
            out.push_back(std::move(p));
            continue;
        }
        std::vector<std::pair<double, double>> pieces{{0.0, 1.0}};
        for (const auto& bx : boxes) {
            const auto in = insideTextBox(p.points[0], p.points[1], bx.at, bx.angle, bx.l, bx.r, bx.b, bx.t);
            if (!in) continue;
            std::vector<std::pair<double, double>> next;
            for (const auto& [s0, s1] : pieces) {
                if (in->second <= s0 || in->first >= s1) {
                    next.push_back({s0, s1});
                    continue;
                }
                if (in->first > s0) next.push_back({s0, in->first});
                if (in->second < s1) next.push_back({in->second, s1});
            }
            pieces = std::move(next);
        }
        const Point2 a = p.points[0], d = p.points[1] - p.points[0];
        for (const auto& [s0, s1] : pieces) {
            if ((s1 - s0) * d.norm() <= 1e-9) continue;
            Primitive q = p;
            q.points = {a + s0 * d, a + s1 * d};
            out.push_back(std::move(q));
        }
    }
    g.primitives = std::move(out);
}

void contract::mirrorProjectedViews(doc::Element& drawing) {
    for (auto& sh : drawing.sheets()) {
        const doc::Sheet old = sh;
        std::map<std::string, Point2> done;
        std::function<Point2(const doc::DrawingView&, int)> newPos = [&](const doc::DrawingView& v, int depth) -> Point2 {
            if (const auto it = done.find(v.id()); it != done.end()) return it->second;
            Point2 out(v.position()[0], v.position()[1]);
            if (v.kind() == "projected" && depth <= int(old.views().size())) {
                const auto q = effectiveViewPosition(old, v.parent());
                const auto e = effectiveViewPosition(old, v.id());
                const int pi = old.viewIndex(v.parent());
                if (q && e && pi >= 0) {
                    const Point2 qn = newPos(old.views()[size_t(pi)], depth + 1);
                    out = v.direction() == "top" || v.direction() == "bottom" ? Point2(qn.x(), qn.y() - (e->y() - q->y()))
                                                                          : Point2(qn.x() - (e->x() - q->x()), qn.y());
                }
            }
            done[v.id()] = out;
            return out;
        };
        for (size_t i = 0; i < old.views().size(); ++i) {
            if (old.views()[i].kind() != "projected") continue;
            const Point2 p = newPos(old.views()[i], 0);
            sh.views()[i].position() = {p.x(), p.y()};
        }
        carryViewMarks(old, sh);
    }
}

}
