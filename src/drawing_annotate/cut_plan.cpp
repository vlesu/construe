// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_annotate/cut_plan.h"
#include "regen/sheet_part.h"

#include "drawing_cut/cut_nesting.h"
#include "drawing_views/primitive_builders.h"

#include "base_geom/constants.h"
#include "base_geom/geom2.h"
#include "base_util/number_format.h"
#include "base_geom/spline.h"
#include "drawing_views/render.h"
#include "drawing_views/standard.h"
#include "sheet/model.h"
#include "sheet/features.h"
#include "sheet/bodies.h"
#include "sheet/layouts.h"
#include "base_ids/ids.h"
#include "doc/model.h"
#include "sketch/data.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>
#include <set>

namespace construe::drawing {

namespace {

void extendBox(const Primitive& p, Point2& lo, Point2& hi) {
    auto ext = [&](const Point2& q) { lo = lo.cwiseMin(q), hi = hi.cwiseMax(q); };
    switch (p.kind) {
        case PrimitiveKind::Line:
        case PrimitiveKind::Polyline:
            for (const auto& q : p.points) ext(q);
            break;
        case PrimitiveKind::Circle:
            ext(p.center - Point2(p.radius, p.radius));
            ext(p.center + Point2(p.radius, p.radius));
            break;
        case PrimitiveKind::Arc: {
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
        case PrimitiveKind::Text: ext(p.position); break;
        default: break;
    }
}

const doc::Element* partElement(const doc::Document& d, const ModelProvider& models, const doc::DrawingView& v) {
    const doc::Document* D = v.refFile().empty() ? &d : models.linkedDocument(v.refFile());
    if (!D) return nullptr;
    const int ei = D->elementIndex(v.refElement());
    return ei < 0 ? nullptr : &D->elements()[size_t(ei)];
}

std::string materialName(const doc::Element* el) {
    if (!el || !el->material() || !el->material()->is_object()) return {};
    const auto it = el->material()->find("name");
    return it != el->material()->end() && it->is_string() ? it->get<std::string>() : std::string();
}

}

void contract::cutExtendBox(const Primitive& p, Point2& lo, Point2& hi) { extendBox(p, lo, hi); }

Primitive cutPrimitive(const CutCurve& c) {
    Primitive p;
    switch (c.kind) {
        case CutCurve::Kind::Line: p.kind = PrimitiveKind::Line; break;
        case CutCurve::Kind::Polyline: p.kind = PrimitiveKind::Polyline; break;
        case CutCurve::Kind::Arc: p.kind = PrimitiveKind::Arc; break;
        case CutCurve::Kind::Circle: p.kind = PrimitiveKind::Circle; break;
    }
    p.points = c.points;
    p.closed = c.closed;
    p.center = c.center;
    p.radius = c.radius;
    p.start = c.start;
    p.end = c.end;
    return p;
}

std::optional<double> contract::cutSheetThickness(const doc::Document& d, const doc::Sheet& sheet, const ModelProvider& models) {
    for (const auto& v : sheet.views()) {
        if (v.kind() != "base") continue;
        auto st = models.model(v.refFile(), v.refElement());
        if (!st) continue;
        if (auto as = models.modelAssembly(v.refFile(), v.refElement())) {
            if (v.cutThickness()) return *v.cutThickness();
            auto c = cutAssemblyItems(d, sheet, v, *as, models);
            if (c && !c->items.empty()) return c->items.front().part.thickness;
            continue;
        }
        auto p = cutPart(models.kernel(), *st, nullptr, v.refElement(), v.refFile());
        if (p) return p->thickness;
    }
    return std::nullopt;
}

Point2 contract::cutRowPosition(const doc::Sheet& sheet, const SheetGraphics& g, double w, double h) {
    double xmax = CUT_SHEET_MARGIN_MM - CUT_LAYOUT_GAP_MM;
    for (const auto& p : g.primitives) {
        bool part = false;
        for (const auto& v : sheet.views())
            if (p.role.rfind("view:" + v.id() + ":", 0) == 0) part = true;
        if (!part) continue;
        Point2 lo(1e300, 1e300), hi(-1e300, -1e300);
        extendBox(p, lo, hi);
        if (p.kind == PrimitiveKind::Text)
            if (auto tw = textWidth(p.text, p.height, p.font); tw) hi.x() = std::max(hi.x(), p.position.x() + *tw / 2);
        if (lo.x() <= hi.x()) xmax = std::max(xmax, hi.x());
    }
    return Point2(xmax + CUT_LAYOUT_GAP_MM + w / 2, CUT_SHEET_MARGIN_MM + h / 2);
}

SheetGraphics composeCutSheet(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet, const ModelProvider& models) {
    (void)drawing;
    SheetGraphics g;
    const std::string font = drawingFontFor(font::DrawingStandard::Gost);
    const DrawingFontScope fontScope(font);
    std::optional<double> sheetT;
    struct Queued {
        std::string view;
        CutAssemblyItem item;
    };
    std::vector<Queued> queued;
    for (const auto& v : sheet.views()) {
        if (v.kind() != "base") {
            g.errors.push_back({v.id(), Error("DRAWING_CUT_VIEW_KIND").with("id", v.id())});
            continue;
        }
        auto st = models.model(v.refFile(), v.refElement());
        if (!st) {
            if (st.error().code == VIEW_PENDING) g.pending.push_back(v.id());
            else g.errors.push_back({v.id(), st.error()});
            continue;
        }
        if (auto as = models.modelAssembly(v.refFile(), v.refElement())) {
            auto c = cutAssemblyItems(d, sheet, v, *as, models);
            if (!c) {
                g.errors.push_back({v.id(), c.error()});
                continue;
            }
            if (c->items.empty()) {
                Error e("DRAWING_CUT_NOT_SHEET_METAL");
                e.with("element", v.refElement());
                if (!v.refFile().empty()) e.with("file", v.refFile());
                g.errors.push_back({v.id(), e});
                continue;
            }
            const double Tv = v.cutThickness() ? *v.cutThickness() : sheetT ? *sheetT : c->items.front().part.thickness;
            if (!sheetT) sheetT = Tv;
            else if (std::abs(Tv - *sheetT) > CUT_THICKNESS_TOL) {
                Error e("DRAWING_CUT_THICKNESS");
                e.with("element", v.refElement()).with("thickness", Tv).with("sheet", *sheetT);
                g.errors.push_back({v.id(), e});
                continue;
            }
            int other = 0;
            bool overlapWarned = false;
            for (auto& it : c->items) {
                if (std::abs(it.part.thickness - Tv) > CUT_THICKNESS_TOL) {
                    other += it.count;
                    continue;
                }
                if (it.part.warning && !overlapWarned) {
                    g.warnings.push_back({v.id(), *it.part.warning});
                    overlapWarned = true;
                }
                const auto stored = std::find_if(v.cutItems().begin(), v.cutItems().end(), [&](const doc::CutItem& ci) { return ci.key() == it.key; });
                if (stored != v.cutItems().end()) cutDrawItem(v.id(), it, Point2(stored->position()[0], stored->position()[1]), g);
                else queued.push_back({v.id(), std::move(it)});
            }
            if (c->nonSheet + other > 0)
                g.warnings.push_back({v.id(), Error("DRAWING_CUT_SKIPPED").with("nonSheet", double(c->nonSheet)).with("otherThickness", double(other))});
            g.placements.push_back({v.id(), Point2(0, 0), 1.0});
            continue;
        }
        const doc::Element* el = partElement(d, models, v);
        auto part = cutPartEngraved(models.kernel(), *st, el, v.refElement(), v.refFile());
        if (!part) {
            g.errors.push_back({v.id(), part.error()});
            continue;
        }
        if (part->warning) g.warnings.push_back({v.id(), *part->warning});
        if (!sheetT) sheetT = part->thickness;
        else if (std::abs(part->thickness - *sheetT) > CUT_THICKNESS_TOL) {
            Error e("DRAWING_CUT_THICKNESS");
            e.with("element", v.refElement()).with("thickness", part->thickness).with("sheet", *sheetT);
            g.errors.push_back({v.id(), e});
            continue;
        }
        const Point2 anchor = (part->min + part->max) / 2;
        const Point2 pos(v.position()[0], v.position()[1]);
        const Point2 off = pos - anchor;
        const double turn = v.cutAngle() * PI / 180;
        const double ct = std::cos(turn), sn = std::sin(turn);
        const bool turned = v.cutAngle() != 0;
        auto toSheet = [&](const Point2& q) {
            if (!turned) return Point2(q + off);
            const Point2 d = q - anchor;
            return Point2(pos.x() + ct * d.x() - sn * d.y(), pos.y() + sn * d.x() + ct * d.y());
        };
        Point2 boxLo(1e300, 1e300), boxHi(-1e300, -1e300);
        auto place = [&](Primitive p, const std::string& cls, const char* color) {
            for (auto& q : p.points) q = toSheet(q);
            p.center = toSheet(p.center);
            if (p.kind == PrimitiveKind::Arc) {
                p.start += turn;
                p.end += turn;
            }
            extendBox(p, boxLo, boxHi);
            p.lineType = LineType::Solid;
            p.weight = Weight::Thin;
            p.role = "view:" + v.id() + ":" + cls;
            p.color = color;
            g.primitives.push_back(std::move(p));
        };
        for (const auto& p : part->contour) place(cutPrimitive(p), "cut", CUT_COLOR_CONTOUR);
        for (const auto& p : part->engraving) place(cutPrimitive(p), "engrave", CUT_COLOR_ENGRAVE);
        Primitive label;
        label.kind = PrimitiveKind::Text;
        const std::string stock = el && el->sheetStock() ? regen::sheetStockDesignation(*el->sheetStock(), part->thickness,
                                                                                    el->material() ? *el->material() : Json())
                                                       : std::string();
        label.text = stock.empty() ? cutLabel(materialName(el), part->thickness) : stock;
        label.position = toSheet(Point2(anchor.x(), part->min.y() - CUT_LABEL_GAP_MM));
        label.angle = turn;
        label.height = CUT_LABEL_MM;
        label.align = "center top";
        label.role = "view:" + v.id() + ":cutLabel";
        label.color = CUT_COLOR_LABEL;
        g.primitives.push_back(std::move(label));
        g.placements.push_back({v.id(), off, 1.0});
        if (sheet.cutSize()) {
            const bool box = turned && boxLo.x() <= boxHi.x();
            const Point2 lo = box ? boxLo : Point2(part->min + off), hi = box ? boxHi : Point2(part->max + off);
            const auto& [cw, ch] = *sheet.cutSize();
            if (lo.x() < -CUT_NEST_TOL || lo.y() < -CUT_NEST_TOL || hi.x() > cw + CUT_NEST_TOL || hi.y() > ch + CUT_NEST_TOL)
                g.warnings.push_back({v.id(), Error("DRAWING_CUT_OUTSIDE").with("name", el ? el->name() : v.refElement())});
        }
    }
    if (!queued.empty()) {
        auto occupied = cutOccupiedBoxes(g);
        std::set<std::string> full;
        for (const auto& q : queued) {
            bool overflow = false;
            const Point2 c = cutPlaceFree(q.item, occupied, &overflow);
            cutDrawItem(q.view, q.item, c, g);
            if (overflow && full.insert(q.view).second)
                g.warnings.push_back({q.view, Error("DRAWING_CUT_SHEET_FULL").with("width", CUT_SHEET_W).with("height", CUT_SHEET_H)});
        }
    }
    const size_t textsFrom = g.primitives.size();
    appendTexts(sheet, g);
    appendTables(drawing, sheet, g);
    for (size_t i = textsFrom; i < g.primitives.size(); ++i) g.primitives[i].color = CUT_COLOR_LABEL;
    applyDrawingFont(g.primitives, font);
    double X = 0, Y = 0;
    for (const auto& p : g.primitives) {
        Point2 lo(1e300, 1e300), hi(-1e300, -1e300);
        extendBox(p, lo, hi);
        if (p.kind == PrimitiveKind::Text) {
            if (auto tw = textWidth(p.text, p.height, p.font, p.styles); tw) {
                const std::string h = p.align.substr(0, p.align.find(' '));
                const double w = *tw * std::max(std::abs(std::cos(p.angle)), std::abs(std::sin(p.angle)));
                hi.x() = p.position.x() + (h == "center" ? w / 2 : h == "right" ? 0 : w);
            }
            if (p.align.find("top") == std::string::npos) hi.y() = p.position.y() + p.height;
        }
        if (lo.x() > hi.x()) continue;
        X = std::max(X, hi.x());
        Y = std::max(Y, hi.y());
    }
    if (sheet.cutSize()) {
        g.width = (*sheet.cutSize())[0];
        g.height = (*sheet.cutSize())[1];
        return g;
    }
    g.width = std::max(CUT_SHEET_W, X + CUT_SHEET_MARGIN_MM);
    g.height = std::max(CUT_SHEET_H, Y + CUT_SHEET_MARGIN_MM);
    return g;
}

}
