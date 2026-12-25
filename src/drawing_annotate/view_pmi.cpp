// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_annotate/view_pmi.h"
#include "drawing_views/primitive_builders.h"

#include "drawing_annotate/dimensions.h"
#include "drawing_views/render.h"
#include "drawing_annotate/sheet_marks.h"
#include "drawing_annotate/sheet_parts.h"
#include "drawing_annotate/weld_annotations.h"
#include "drawing_views/sheet_views.h"
#include "drawing_views/standard.h"
#include "pmi/pmi.h"
#include "regen/names.h"
#include "base_geom/constants.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_measure.h"
#include "doc/model.h"

#include <algorithm>
#include <functional>
#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <memory>
#include <utility>

namespace construe::drawing {

namespace {

constexpr double PMI_TEXT_MM = 3.5;
constexpr double PMI_EDGE_ON_DEG = 1;
constexpr double PMI_LEADER_MM = 7;
constexpr double PMI_STACK_MM = 12;
constexpr double PMI_DOT_MM = 0.5;
constexpr double PMI_HATCH_ON_OUTLINE_MM = 0.01;
constexpr double PMI_SHELF_PAD = 1, PMI_SHELF_GAP = 1;
constexpr double PMI_EPS = 1e-6;
constexpr double PMI_FRAME_TEXT_GAP = 1;
constexpr int PMI_TARGET_GRID = 9;
constexpr double PMI_TARGET_CLEAR_MM = 1.5;
constexpr double PMI_FACE_HIT_TOL = 1e-4;
constexpr double PMI_VISIBLE_LIFT = 1e-3;
constexpr double PMI_CONTOUR_LIFT = 1e-2;
constexpr double REST_TEXT_MM = 1.5 * PMI_TEXT_MM;
constexpr double REST_MARGIN_MM = 5;
constexpr double REST_STACK_GAP_MM = 3;
constexpr double REST_GAP = 1;
constexpr double REST_PAD = 0.5;
constexpr double REST_BRACKET_R = 3.5;
constexpr double REST_BRACKET_HALF = 1.75;
constexpr double TT_TEXT_MM = 5;
constexpr double TT_WIDTH_MM = 185;
constexpr double TT_GAP_MM = 10;
constexpr double TT_LINE_MM = 8;

bool partLike(const doc::Element& el) { return !el.isAssembly() && !el.isDrawing() && !el.isSpecification(); }
bool annotatable(const doc::Element& el) { return !el.isDrawing() && !el.isSpecification(); }

double widthOf(const std::string& t, double h) { return textWidthOrEstimate(t, h); }

struct Candidate {
    const doc::Sheet* sheet = nullptr;
    const doc::DrawingView* view = nullptr;
    ViewTriad triad;
};

enum class ViewClass { None, Contour, Front };
enum class ContourKind { EdgeOn, CylinderSide, CylinderEnd };

struct Classified {
    ViewClass cls = ViewClass::None;
    ContourKind kind = ContourKind::EdgeOn;
};

Classified classify(const detail::AnnotationFace& af, const ViewTriad& t) {
    const double s = std::sin(PMI_EDGE_ON_DEG * PI / 180), c = std::cos(PMI_EDGE_ON_DEG * PI / 180);
    if (af.surface.kind == kernel::SurfaceInfo::Kind::Cylinder) {
        const double an = std::abs(af.surface.dir.normalized().dot(t.n));
        if (an <= s) return {ViewClass::Contour, ContourKind::CylinderSide};
        if (an >= c) return {ViewClass::Contour, ContourKind::CylinderEnd};
    } else if (std::abs(af.normal.dot(t.n)) <= s) {
        return {ViewClass::Contour, ContourKind::EdgeOn};
    }
    if (af.normal.dot(t.n) >= s) return {ViewClass::Front, ContourKind::EdgeOn};
    return {};
}

struct Out {
    std::string role;
    std::vector<Primitive>& prims;
    void line(const Point2& a, const Point2& b) {
        Primitive p;
        p.kind = PrimitiveKind::Line;
        p.points = {a, b};
        p.role = role;
        prims.push_back(std::move(p));
    }
    void poly(std::vector<Point2> pts, bool closed, bool filled) {
        Primitive p;
        p.kind = PrimitiveKind::Polyline;
        p.points = std::move(pts);
        p.closed = closed;
        p.filled = filled;
        p.role = role;
        prims.push_back(std::move(p));
    }
    void styled(std::vector<Point2> pts, LineType lt, Weight w) {
        Primitive p;
        p.kind = PrimitiveKind::Polyline;
        p.points = std::move(pts);
        p.lineType = lt;
        p.weight = w;
        p.role = role;
        prims.push_back(std::move(p));
    }
    void arc(const Point2& c, double r, double start, double end) {
        Primitive p;
        p.kind = PrimitiveKind::Arc;
        p.center = c;
        p.radius = r;
        p.start = start;
        p.end = end;
        p.role = role;
        prims.push_back(std::move(p));
    }
    void circle(const Point2& c, double r) {
        Primitive p;
        p.kind = PrimitiveKind::Circle;
        p.center = c;
        p.radius = r;
        p.role = role;
        prims.push_back(std::move(p));
    }
    void text(const std::string& t, const Point2& at, double height, const char* align) {
        if (t.empty()) return;
        Primitive p;
        p.kind = PrimitiveKind::Text;
        p.position = at;
        p.height = height;
        p.text = t;
        p.align = align;
        p.role = role;
        prims.push_back(std::move(p));
    }
    void arrow(const Point2& tip, const Point2& b) {
        const double hh = DIM_ARROW_LEN * std::tan(DIM_ARROW_ANGLE_DEG * PI / 180 / 2);
        const Point2 n(-b.y(), b.x());
        poly({tip, tip + DIM_ARROW_LEN * b + hh * n, tip + DIM_ARROW_LEN * b - hh * n}, true, true);
    }
    void dot(const Point2& c) {
        std::vector<Point2> pts;
        for (int i = 0; i < 12; ++i) pts.push_back(c + PMI_DOT_MM * Point2(std::cos(i * PI / 6), std::sin(i * PI / 6)));
        poly(std::move(pts), true, true);
    }
    void glyph(const pmi::Glyph& g, const Point2& origin, double scale) {
        for (const auto& pl : g.polylines) {
            std::vector<Point2> pts;
            for (const auto& q : pl) pts.push_back(origin + scale * q);
            poly(std::move(pts), false, false);
        }
        for (const auto& c : g.circles) circle(origin + scale * c.center, scale * c.r);
        for (const auto& f : g.filled) {
            std::vector<Point2> pts;
            for (const auto& q : f) pts.push_back(origin + scale * q);
            poly(std::move(pts), true, true);
        }
    }
};

std::optional<Point2> outlineDirectionAt(const std::vector<std::vector<Point2>>& polys, const Point2& S) {
    std::optional<Point2> best;
    double bestD = 0;
    for (const auto& pl : polys)
        for (size_t j = 0; j + 1 < pl.size(); ++j) {
            const Point2 a = pl[j], dv = pl[j + 1] - a;
            const double l2 = dv.squaredNorm();
            if (!(l2 > 0)) continue;
            const double t = std::clamp((S - a).dot(dv) / l2, 0.0, 1.0);
            const double dd = (S - (a + t * dv)).norm();
            if (!best || dd < bestD) best = dv / std::sqrt(l2), bestD = dd;
        }
    return best;
}

bool outlineBordersHatch(const std::vector<Primitive>& prims, const std::string& hatchRole, const std::vector<std::vector<Point2>>& img,
                         const Point2& S) {
    const auto dir = outlineDirectionAt(img, S);
    if (!dir) return false;
    for (const auto& h : prims) {
        if (h.role != hatchRole || h.kind != PrimitiveKind::Line) continue;
        for (const auto& q : h.points) {
            const Point2 w = q - S;
            if (std::abs(w.x() * dir->y() - w.y() * dir->x()) <= PMI_HATCH_ON_OUTLINE_MM && std::abs(w.dot(*dir)) <= HATCH_MAX_MM) return true;
        }
    }
    return false;
}

void leader(Out& out, const Point2& S, const Point2& E, const Point2& o, bool contour) {
    if (contour) out.arrow(S, o);
    else out.dot(S);
    out.line(S, E);
}

struct Place {
    Point2 S{0, 0}, o{0, 1}, E{0, 0};
    bool contour = false, free = false;
    std::optional<Point2> across;
    std::optional<Point2> kink;
};

void axisDimensionLine(Out& out, const Place& p, double D, bool withNumber) {
    const Point2 o = p.o;
    out.line(*p.across, p.S);
    out.arrow(*p.across, o);
    out.arrow(p.S, -o);
    if (!withNumber) return;
    double th = std::atan2(o.y(), o.x());
    while (th > PI / 2 + 1e-12) th -= PI;
    while (th <= -PI / 2 + 1e-12) th += PI;
    const Point2 nrm(-std::sin(th), std::cos(th));
    Primitive t;
    t.kind = PrimitiveKind::Text;
    t.position = (*p.across + p.S) / 2 + DIM_TEXT_GAP * nrm;
    t.height = DIM_TEXT_HEIGHT;
    t.angle = th;
    t.text = "\xC3\x98" + formatDimensionLength(D);
    t.align = "center bottom";
    t.role = out.role;
    out.prims.push_back(std::move(t));
}

Point2 roughness(Out& out, const Json& a, const Place& p, bool shelfOnly = false) {
    const double h = PMI_TEXT_MM;
    const std::string letter = a.value("letter", std::string());
    const auto rows = letter.empty() ? pmi::roughnessRows(a) : std::vector<pmi::RoughnessRow>{};
    const int n = std::max(int(rows.size()), 1);
    double leadW = 0, valueW = 0;
    for (const auto& r : rows) leadW = std::max(leadW, widthOf(r.lead, h)), valueW = std::max(valueW, widthOf(r.value, h));
    const std::string method = letter.empty() ? a.value("method", std::string()) : std::string();
    const std::string lay = letter.empty() ? pmi::laySymbol(a.value("lay", std::string())) : std::string();
    const bool shelf = a.contains("parameter") || a.contains("method") || a.contains("lay");
    const double tw = letter.empty() ? std::max(leadW + valueW, widthOf(method, h)) / h : widthOf(letter, h) / h;
    const pmi::Glyph g = pmi::roughnessGlyph(a.value("sign", std::string("any")), tw, shelf, n);
    const double H = pmi::roughnessLongLeg(n), dx = (H - pmi::ROUGHNESS_LONG_H) / std::tan(pmi::ROUGHNESS_LEG_DEG * PI / 180);
    Point2 V = p.S, anchor = p.S;
    if (p.free || shelfOnly || !(p.contour && p.o.y() >= std::cos(PMI_EDGE_ON_DEG * PI / 180))) {
        leader(out, p.S, p.E, p.o, p.contour);
        const Point2& E = p.E;
        anchor = E;
        const double xl = -0.577, xr = 1.732 + dx + (shelf ? tw + 0.4 : 0);
        if (p.o.x() >= 0) {
            V = E + h * Point2(0.5 - xl, 0);
            out.line(E, Point2(V.x() + h * xr, E.y()));
        } else {
            V = E - h * Point2(0.5 + xr, 0);
            out.line(Point2(V.x() + h * xl, E.y()), E);
        }
    }
    out.glyph(g, V, h);
    if (a.contains("allAround")) out.circle(V + h * Point2(1.732 + dx, H), 0.4 * h);
    out.text(letter, V + h * Point2(1.9, 1.8), h, "left bottom");
    if (rows.size() == 1) {
        out.text(rows[0].lead + rows[0].value, V + h * Point2(1.9, 1.8), h, "left bottom");
    } else {
        for (int i = 0; i < int(rows.size()); ++i) {
            const double y = 1.8 + pmi::ROUGHNESS_ROW_STEP * double(n - 1 - i);
            out.text(rows[size_t(i)].lead, V + h * Point2(1.9 + dx, y), h, "left bottom");
            out.text(rows[size_t(i)].value, V + Point2(h * (1.9 + dx) + leadW, h * y), h, "left bottom");
        }
    }
    out.text(method, V + h * Point2(1.9 + dx, H + 0.3), h, "left bottom");
    out.text(lay, V + h * Point2(0.9, 0.1), h, "left bottom");
    return anchor;
}

struct FrameBox {
    double x0 = 0, y0 = 0, W = 0, H = 0;
};

Point2 geometric(Out& out, const Json& a, const Place& p, const std::optional<Point2>& top = std::nullopt, FrameBox* box = nullptr) {
    const double h = PMI_TEXT_MM;
    Point2 o = p.o;
    if (top) {
    } else if (p.kink) {
        out.arrow(p.S, (*p.kink - p.S).normalized());
        out.line(p.S, *p.kink);
        out.line(*p.kink, p.E);
        if ((p.E - *p.kink).norm() > 1e-9) o = (p.E - *p.kink).normalized();
    } else {
        leader(out, p.S, p.E, p.o, p.contour);
    }
    const Point2& E = p.E;
    const auto rows = pmi::frameValueRows(a);
    const std::string ch = a.value("characteristic", std::string());
    const double sc = 2 * h * double(pmi::characteristicCells(ch));
    const double H = rows.size() > 1 ? 3 * h : 2 * h;
    const std::string mat = a.value("material", std::string());
    const auto cells = pmi::datumCells(a);
    std::vector<double> cw, content;
    for (const auto& cell : cells) {
        double wc = 0;
        for (const auto& r : cell) wc += widthOf(r.letter, h) + (r.material.empty() ? 0 : 1.4 * h);
        content.push_back(wc);
        cw.push_back(std::max(2 * h, wc + h));
    }
    double wd = 0;
    for (double x : cw) wd += x;
    double wv = 0;
    for (const auto& r : rows) wv = std::max(wv, widthOf(r, h));
    const std::string proj = a.contains("projected") ? pmi::formatNumber(a["projected"].get<double>(), pmi::SIZE_DECIMALS) : std::string();
    const double cv = wv + h + (mat.empty() ? 0 : 1.4 * h) + (proj.empty() ? 0 : 1.4 * h + widthOf(proj, h) + 0.3 * h);
    const double W = sc + cv + wd;
    double x0 = 0, y0 = 0;
    if (top) {
        x0 = top->x();
        y0 = top->y() - H;
    } else if (std::abs(o.y()) >= std::abs(o.x())) {
        x0 = E.x() - h;
        y0 = o.y() > 0 ? E.y() : E.y() - H;
    } else {
        x0 = o.x() > 0 ? E.x() : E.x() - W;
        y0 = E.y() - H / 2;
    }
    out.poly({Point2(x0, y0), Point2(x0 + W, y0), Point2(x0 + W, y0 + H), Point2(x0, y0 + H)}, true, false);
    auto sep = [&](double x) { out.line(Point2(x, y0), Point2(x, y0 + H)); };
    sep(x0 + sc);
    {
        double xs = x0 + sc + cv;
        for (double x : cw) sep(xs), xs += x;
    }
    out.glyph(pmi::characteristicGlyph(ch), Point2(x0, y0 + (H - 2 * h) / 2), 2 * h);
    const double yTop = rows.size() > 1 ? y0 + 2.25 * h : y0 + h;
    out.text(rows[0], Point2(x0 + sc + h / 2, yTop), h, "left middle");
    if (rows.size() > 1) out.text(rows[1], Point2(x0 + sc + h / 2, y0 + 0.75 * h), h, "left middle");
    double xm = x0 + sc + h / 2 + widthOf(rows[0], h);
    if (!mat.empty()) {
        const Point2 mc(xm + 0.8 * h, yTop);
        out.circle(mc, 0.6 * h);
        out.text(mat, mc, 0.8 * h, "center middle");
        xm += 1.4 * h;
    }
    if (!proj.empty()) {
        const Point2 pc(xm + 0.8 * h, yTop);
        out.circle(pc, 0.6 * h);
        out.text("P", pc, 0.8 * h, "center middle");
        out.text(proj, Point2(xm + 1.7 * h, yTop), h, "left middle");
    }
    out.text(a.value("textAbove", std::string()), Point2(x0, y0 + H + PMI_FRAME_TEXT_GAP), h, "left bottom");
    out.text(a.value("textBelow", std::string()), Point2(x0, y0 - PMI_FRAME_TEXT_GAP), h, "left top");
    if (box) *box = {x0, y0, W, H};
    double xc = x0 + sc + cv;
    for (size_t i = 0; i < cells.size(); ++i) {
        if (cells[i].size() == 1 && cells[i][0].material.empty()) {
            out.text(cells[i][0].letter, Point2(xc + cw[i] / 2, y0 + H / 2), h, "center middle");
        } else {
            double x = xc + (cw[i] - content[i]) / 2;
            for (const auto& r : cells[i]) {
                out.text(r.letter, Point2(x, y0 + H / 2), h, "left middle");
                x += widthOf(r.letter, h);
                if (!r.material.empty()) {
                    const Point2 mc(x + 0.7 * h, y0 + H / 2);
                    out.circle(mc, 0.6 * h);
                    out.text(r.material, mc, 0.8 * h, "center middle");
                    x += 1.4 * h;
                }
            }
        }
        xc += cw[i];
    }
    return E;
}

Point2 datum(Out& out, const Json& a, const Place& p0) {
    const double h = PMI_TEXT_MM, side = 1.2 * h;
    Place p = p0;
    std::optional<Point2> leaderEnd;
    if (!p0.contour) {
        const Point2 e45(std::sqrt(0.5), std::sqrt(0.5));
        const Point2 B = p0.free ? p0.E : Point2(p0.S + PMI_LEADER_MM * e45);
        const double sg = (B - p0.S).x() >= 0 ? 1.0 : -1.0, L = side + 2 * PMI_SHELF_PAD;
        out.dot(p0.S);
        out.line(p0.S, B);
        out.line(B, B + Point2(sg * L, 0));
        leaderEnd = B;
        p.S = B + Point2(sg * L / 2, 0);
        p.o = Point2(0, 1);
        p.contour = true;
        p.free = false;
    }
    const Point2& S = p.S;
    const Point2& o = p.o;
    const Point2 t(o.y(), -o.x());
    const Point2 Ap = S + (side * std::sqrt(3.0) / 2) * o;
    out.poly({S + (side / 2) * t, S - (side / 2) * t, Ap}, true, true);
    const Point2 E = p.free && (p.E - S).norm() > side * std::sqrt(3.0) / 2 + h ? p.E : Point2(Ap + h * o);
    out.line(Ap, E);
    const Point2 C = E + h * o / std::max(std::abs(o.x()), std::abs(o.y()));
    out.poly({C + Point2(-h, -h), C + Point2(h, -h), C + Point2(h, h), C + Point2(-h, h)}, true, false);
    out.text(a.value("letter", std::string()), C, h, "center middle");
    if (a.contains("centers")) out.text("Ось центров", C + Point2(h + PMI_FRAME_TEXT_GAP, 0), h, "left middle");
    return leaderEnd ? *leaderEnd : E;
}

Point2 fitSign(Out& out, const Json& a, const Place& p, double D) {
    const double h = PMI_TEXT_MM;
    leader(out, p.S, p.E, p.o, p.contour);
    const std::string t = "\xC3\x98" + formatDimensionLength(D) + detail::toleranceText(a, D, std::nullopt);
    const double w = widthOf(t, h) + 2 * PMI_SHELF_PAD;
    const Point2& E = p.E;
    const double x0 = p.o.x() >= 0 ? E.x() : E.x() - w;
    out.line(Point2(x0, E.y()), Point2(x0 + w, E.y()));
    out.text(t, Point2(x0 + PMI_SHELF_PAD, E.y() + PMI_SHELF_GAP), h, "left bottom");
    return E;
}

bool faceShown(const doc::Document& d, const doc::DrawingView& base, const ModelProvider& models, const doc::Element& el,
               const std::string& face) {
    if (!el.isAssembly()) return true;
    const doc::Document* md = viewModelDocument(d, base, &models);
    return !md || instancePathShown(*md, el, face, [&models](const std::string& f) { return models.linkedDocument(f); });
}

const doc::Element* sourceModel(const doc::Document& d, const ModelProvider& models, const std::string& source) {
    const size_t hash = source.rfind('#');
    const doc::Document* D = hash == std::string::npos ? &d : models.linkedDocument(source.substr(0, hash));
    const std::string id = hash == std::string::npos ? source : source.substr(hash + 1);
    const int ei = D ? D->elementIndex(id) : -1;
    return ei < 0 ? nullptr : &D->elements()[size_t(ei)];
}

template <class Has>
const doc::Element* propertyModel(const doc::Document& d, const ModelProvider& models, const std::vector<const doc::Sheet*>& sheets,
                                  const doc::Sheet** where, std::string* view, Has has) {
    for (const doc::Sheet* sh : sheets) {
        for (const auto& v : sh->views()) {
            if (!v.pmi()) continue;
            const auto t = viewTriad(*sh, v.id());
            if (!t || t->base->flat()) continue;
            const doc::Element* me = viewModelElement(d, *t->base, &models);
            if (!me) continue;
            const doc::Element& el = *me;
            if (!partLike(el) || !has(el)) continue;
            *where = sh;
            *view = v.id();
            return &el;
        }
    }
    return nullptr;
}

std::string sourceKey(const doc::Document& d, const ModelProvider& models, const std::vector<const doc::Sheet*>& sheets,
                      const doc::Element& gm) {
    for (const doc::Sheet* sh : sheets)
        for (const auto& v : sh->views())
            if (v.kind() == "base" && !v.refFile().empty() && viewModelElement(d, v, &models) == &gm) return v.refFile() + "#" + gm.id();
    return gm.id();
}

struct RestPlace {
    const doc::Element* model;
    const doc::Sheet* sheet;
    std::string view;
};
std::vector<RestPlace> restModels(const doc::Document& d, const ModelProvider& models, const std::vector<const doc::Sheet*>& sheets,
                                  const std::set<std::string>* selected = nullptr, const doc::Sheet* selectedSheet = nullptr) {
    std::vector<RestPlace> out;
    if (selected && selectedSheet)
        for (const auto& v : selectedSheet->views()) {
            if (!v.pmi() || !selected->count(v.id())) continue;
            const auto t = viewTriad(*selectedSheet, v.id());
            if (!t || t->base->flat()) continue;
            const doc::Element* me = viewModelElement(d, *t->base, &models);
            if (!me || !partLike(*me) || !me->restRoughness()) continue;
            if (std::none_of(out.begin(), out.end(), [&](const RestPlace& p) { return p.model == me; })) out.push_back({me, selectedSheet, v.id()});
        }
    for (const doc::Sheet* sh : sheets)
        for (const auto& v : sh->views()) {
            if (!v.pmi()) continue;
            const auto t = viewTriad(*sh, v.id());
            if (!t || t->base->flat()) continue;
            const doc::Element* me = viewModelElement(d, *t->base, &models);
            if (!me) continue;
            const doc::Element& el = *me;
            if (!partLike(el) || !el.restRoughness()) continue;
            if (std::any_of(out.begin(), out.end(), [&](const RestPlace& p) { return p.model == &el; })) continue;
            out.push_back({&el, sh, v.id()});
        }
    return out;
}

void appendRestRoughness(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet, const ModelProvider& models, double shift,
                         SheetGraphics& out) {
    const int stacked = int(std::count_if(sheet.marks().begin(), sheet.marks().end(),
                                          [](const doc::SheetMark& m) { return m.kind == "restRoughness" && !m.position; }));
    double drop = 0;
    forEachViewMark(sheet, "restRoughness", out, [&](const doc::SheetMark& m, const ViewTriad& tr, const ViewPlacement*) {
        const ViewTriad* t = &tr;
        const doc::Element* model = viewModelElement(d, *t->base, &models);
        const bool local = m.local && m.def;
        if (!local && (!model || !partLike(*model) || !model->restRoughness())) return markLost(out, m, t->base->refElement());
        const Json& rr = local ? *m.def : *model->restRoughness();
        const bool brackets =
            (model && partLike(*model) &&
             std::any_of(model->annotations().begin(), model->annotations().end(),
                         [](const Json& a) { return a.value("type", std::string()) == "roughness"; })) ||
            (local && std::any_of(sheet.marks().begin(), sheet.marks().end(), [](const doc::SheetMark& o) {
                 return o.kind == "annotation" && o.local && o.def && o.def->value("type", std::string()) == "roughness";
             }));
        const double h = REST_TEXT_MM;
        const std::string param = pmi::roughnessText(rr);
        const std::string method = rr.value("method", std::string());
        const std::string lay = pmi::laySymbol(rr.value("lay", std::string()));
        const bool shelf = rr.contains("parameter") || rr.contains("method") || rr.contains("lay");
        const double tw = std::max(widthOf(param, h), widthOf(method, h)) / h;
        const double xr = 1.732 + (shelf ? tw + 0.4 : 0);
        const double alpha = std::asin(REST_BRACKET_HALF / REST_BRACKET_R), c = REST_BRACKET_R * std::cos(alpha), g = REST_BRACKET_R - c;
        const double hb = PMI_TEXT_MM, k = hb / h, xb = xr + REST_GAP;
        const double xL = xb + k * g, xR = xL + k * (2 * REST_PAD + 0.577 + 1.732);
        const double xmax = brackets ? xR + k * g : xr;
        const double ytop = std::max({3.0, brackets ? k * (1.5 + REST_BRACKET_HALF) : 0.0, method.empty() ? 0.0 : 4.3});
        const FrameMargins fm = frameMargins(drawing, sheet, out.width, out.height);
        const Point2 V = m.position ? Point2((*m.position)[0], (*m.position)[1])
                                    : Point2(out.width - fm.right - shift - REST_MARGIN_MM - h * xmax, out.height - fm.top - REST_MARGIN_MM - h * ytop - drop);
        if (!m.position) drop += h * ytop + REST_STACK_GAP_MM;
        Out o{"pmi:rest:" + (model ? model->id() : m.id), out.primitives};
        out.marks.push_back({m.id, V, {o.role}});
        const size_t firstPrim = out.primitives.size();
        o.glyph(pmi::roughnessGlyph(rr.value("sign", std::string("any")), tw, shelf), V, h);
        o.text(param, V + h * Point2(1.9, 1.8), h, "left bottom");
        o.text(method, V + h * Point2(1.9, 3.3), h, "left bottom");
        o.text(lay, V + h * Point2(0.9, 0.1), h, "left bottom");
        if (stacked > 1 && !m.position && model)
            o.text(model->designation().value_or(model->name()), V + h * Point2(-1.2, 0.5), h, "right bottom");
        const size_t mainEnd = out.primitives.size();
        if (brackets) {
            o.arc(V + h * Point2(xL + k * c, k * 1.5), hb * REST_BRACKET_R, PI - alpha, PI + alpha);
            o.glyph(pmi::roughnessGlyph("any", 0, false), V + h * Point2(xL + k * (REST_PAD + 0.577), 0), hb);
            o.arc(V + h * Point2(xR - k * c, k * 1.5), hb * REST_BRACKET_R, -alpha, alpha);
        }
        for (size_t i = firstPrim; i < out.primitives.size(); ++i) {
            if (out.primitives[i].kind != PrimitiveKind::Text && i < mainEnd) out.primitives[i].weight = Weight::Medium;
            if (local) out.primitives[i].local = true;
        }
    });
}

Point2 technicalRequirementsAnchor(const doc::Element& drawing, const doc::Sheet& sheet, const SheetGraphics& out) {
    Point2 V(out.width - 5 - TT_WIDTH_MM, PARTS_LIST_BOTTOM_MM + TT_GAP_MM);
    if (const SheetField f = sheetField(drawing, sheet, 0.0); f.frame.max.x() > f.frame.min.x() && !f.blocked.empty())
        V = Point2(std::max(f.frame.min.x(), f.frame.max.x() - TT_WIDTH_MM), f.blocked.front().max.y() + TT_GAP_MM);
    for (const auto& pl : sheet.marks())
        if (pl.kind == "partsList" && !pl.position)
            for (const auto& mp : out.marks)
                if (mp.mark == pl.id) V.y() = std::max(V.y(), mp.anchor.y() + TT_GAP_MM);
    return V;
}

void generalTolerancesLines(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet, const ModelProvider& models,
                            SheetGraphics& out, const std::string& number) {
    forEachViewMark(sheet, "generalTolerances", out, [&](const doc::SheetMark& m, const ViewTriad& t, const ViewPlacement*) {
        const doc::Element* model = viewModelElement(d, *t.base, &models);
        if (!model || !partLike(*model) || !model->generalTolerances() || !model->generalTolerances()->is_object())
            return markLost(out, m, t.base->refElement());
        const Json& g = *model->generalTolerances();
        const std::string note = pmi::generalToleranceNote(g.value("linear", std::string()), g.value("geometric", std::string()));
        Point2 V = technicalRequirementsAnchor(drawing, sheet, out);
        if (m.position) V = Point2((*m.position)[0], (*m.position)[1]);
        Out o{"pmi:tt:" + model->id(), out.primitives};
        out.marks.push_back({m.id, V, {o.role}});
        o.text(number + note, V, TT_TEXT_MM, "left bottom");
    }, true);
    for (const auto& m : sheet.marks()) {
        if (m.kind != "generalTolerances" || !m.view.empty()) continue;
        const doc::Element* model = sourceModel(d, models, m.source);
        if (!model || !partLike(*model) || !model->generalTolerances() || !model->generalTolerances()->is_object()) {
            markLost(out, m, m.source);
            continue;
        }
        const Json& g = *model->generalTolerances();
        const std::string note = pmi::generalToleranceNote(g.value("linear", std::string()), g.value("geometric", std::string()));
        Point2 V = technicalRequirementsAnchor(drawing, sheet, out);
        if (m.position) V = Point2((*m.position)[0], (*m.position)[1]);
        Out o{"pmi:tt:" + model->id(), out.primitives};
        out.marks.push_back({m.id, V, {o.role}});
        o.text(number + note, V, TT_TEXT_MM, "left bottom");
    }
}

std::vector<const doc::Sheet*> drawingSheets(const doc::Element& drawing, const doc::Sheet& sheet) {
    std::vector<const doc::Sheet*> sheets;
    for (const auto& sh : drawing.sheets()) sheets.push_back(sh.id() == sheet.id() ? &sheet : &sh);
    if (std::none_of(sheets.begin(), sheets.end(), [&](const doc::Sheet* s) { return s == &sheet; })) sheets = {&sheet};
    return sheets;
}

std::vector<Candidate> candidatesOf(const doc::Document& d, const ModelProvider& models, const std::vector<const doc::Sheet*>& sheets,
                                    const doc::Element& el, const std::set<std::string>* selected = nullptr,
                                    const doc::Sheet* selectedSheet = nullptr) {
    std::vector<Candidate> cands;
    for (const doc::Sheet* sh : sheets)
        for (const auto& v : sh->views()) {
            if (!v.pmi()) continue;
            const bool chosen = selected && sh == selectedSheet && selected->count(v.id()) > 0;
            auto t = viewTriad(*sh, v.id());
            if (!t || t->base->refElement() != el.id() || t->base->flat() || (!chosen && t->sectionOnly) ||
                viewModelElement(d, *t->base, &models) != &el)
                continue;
            cands.push_back({sh, &v, *t});
        }
    std::vector<Candidate> ordered;
    std::vector<bool> taken(cands.size(), false);
    std::function<void(size_t)> put = [&](size_t i) {
        for (size_t j = 0; j < cands.size(); ++j)
            if (!taken[j] && cands[j].view->kind() == "detail" && cands[j].sheet == cands[i].sheet && cands[j].view->parent() == cands[i].view->id()) {
                taken[j] = true;
                put(j);
            }
        ordered.push_back(cands[i]);
    };
    for (size_t i = 0; i < cands.size(); ++i)
        if (!taken[i]) {
            taken[i] = true;
            put(i);
        }
    return ordered;
}

bool isometric(const Candidate& c) { return c.triad.base && c.triad.base->orientation() == "iso"; }

Place autoPlace(const detail::AnnotationFace& af, const ViewTriad& t, const ViewPlacement& pl, const std::string& type) {
    Classified cl = classify(af, t);
    if (cl.cls == ViewClass::None) cl = {ViewClass::Front, ContourKind::EdgeOn};
    auto pi = [&](const Vec3& X) { return Point2(X.dot(t.r), X.dot(t.u)); };
    auto T = [&](const Point2& q) { return pl.toSheet(q); };
    const Point2 e45(std::sqrt(0.5), std::sqrt(0.5));
    Place p;
    p.contour = cl.cls == ViewClass::Contour;
    if (!p.contour) {
        p.S = T(pi(af.anchor));
        p.o = type == "datum" ? Point2(0, 1) : e45;
    } else if (cl.kind == ContourKind::EdgeOn) {
        p.S = T(pi(af.anchor));
        const Point2 pn = pi(af.normal);
        p.o = pn.norm() > 0 ? Point2(pn.normalized()) : Point2(0, 1);
    } else {
        const Vec3 ax = af.surface.dir.normalized();
        const Point3 A = af.surface.point;
        const double rho = af.surface.radius;
        if (cl.kind == ContourKind::CylinderEnd) {
            p.S = T(pi(A)) + pl.scale * rho * e45;
            p.o = e45;
        } else {
            const Point3 F = A + (af.anchor - A).dot(ax) * ax;
            const Point2 ah = pi(ax).normalized();
            const Point2 m(-ah.y(), ah.x());
            const double sg = pi(af.anchor - F).dot(m) >= 0 ? 1.0 : -1.0;
            p.S = T(pi(F) + sg * rho * m);
            p.o = af.surface.convex ? Point2(sg * m) : Point2(-sg * m);
            p.across = T(pi(F) - sg * rho * m);
        }
    }
    return p;
}

std::vector<std::vector<Point2>> faceImage(const kernel::Kernel& k, const regen::PartState& S, const detail::AnnotationFace& af,
                                           const ViewTriad& t, const ViewPlacement& pl) {
    std::vector<int> entries;
    for (size_t i = 0; i < S.names.edges.size(); ++i)
        if (S.names.edges[i].f1 == af.entry || S.names.edges[i].f2 == af.entry) entries.push_back(int(i));
    const auto polys = edgePolylines(k, S, entries);
    auto pi = [&](const Vec3& X) { return Point2(X.dot(t.r), X.dot(t.u)); };
    auto T = [&](const Point2& q) { return pl.toSheet(q); };
    std::vector<std::vector<Point2>> out;
    for (const auto& pl3 : polys) {
        std::vector<Point2> q;
        for (const auto& P : pl3) q.push_back(T(pi(P)));
        out.push_back(std::move(q));
    }
    if (af.surface.kind == kernel::SurfaceInfo::Kind::Cylinder && !polys.empty()) {
        const Vec3 a = af.surface.dir.normalized();
        if (std::abs(a.dot(t.n)) < std::cos(PMI_EDGE_ON_DEG * PI / 180)) {
            const Point3 A = af.surface.point;
            double tmin = 1e300, tmax = -1e300;
            for (const auto& pl3 : polys)
                for (const auto& P : pl3) {
                    const double v = (P - A).dot(a);
                    tmin = std::min(tmin, v);
                    tmax = std::max(tmax, v);
                }
            const Point2 ah = pi(a).normalized();
            const Point2 m(-ah.y(), ah.x());
            for (double sg : {1.0, -1.0})
                out.push_back({T(pi(A + tmin * a) + sg * af.surface.radius * m), T(pi(A + tmax * a) + sg * af.surface.radius * m)});
        }
    }
    return out;
}

std::optional<Point3> facePointAt(const kernel::Kernel& k, const regen::PartState& S, const detail::AnnotationFace& af,
                                  const ViewTriad& t, const Point2& q) {
    const auto& fe = S.names.faces.at(size_t(af.entry));
    const kernel::Shape& shape = S.bodies.at(size_t(fe.body)).shape;
    const Point3 base = q.x() * t.r + q.y() * t.u;
    auto onFace = [&](const Point3& Y) {
        return kernel::geometry(k).distanceToFace(shape, fe.face, Y) <= PMI_FACE_HIT_TOL &&
               (Point2(Y.dot(t.r), Y.dot(t.u)) - q).norm() <= 10 * PMI_FACE_HIT_TOL;
    };
    if (af.surface.kind == kernel::SurfaceInfo::Kind::Plane) {
        const Vec3 N = af.surface.dir.normalized();
        const double nn = t.n.dot(N);
        if (std::abs(nn) < 1e-9) return std::nullopt;
        const Point3 Y = base + ((af.surface.point - base).dot(N) / nn) * t.n;
        return onFace(Y) ? std::optional<Point3>(Y) : std::nullopt;
    }
    Point3 X = base + af.anchor.dot(t.n) * t.n;
    for (int i = 0; i < 40; ++i) {
        const Point3 Y = kernel::geometry(k).closestPointOnFace(shape, fe.face, X);
        if (onFace(Y)) return Y;
        X = base + Y.dot(t.n) * t.n;
    }
    return std::nullopt;
}

bool visibleFromView(const kernel::Kernel& k, const regen::PartState& S, const Point3& Y, const ViewTriad& t) {
    if (t.cutOrigin) return true;
    const Point3 P = Y + PMI_VISIBLE_LIFT * t.n;
    for (const auto& b : S.bodies)
        if (kernel::geometry(k).rayHitsShape(b.shape, P, t.n, 0.0)) return false;
    return true;
}

bool contourVisible(const kernel::Kernel& k, const regen::PartState& S, const detail::AnnotationFace& af, const ViewTriad& t) {
    if (t.cutOrigin) return true;
    const Classified cl = classify(af, t);
    if (cl.cls != ViewClass::Contour) return true;
    Point3 P = af.anchor;
    Vec3 out = af.normal;
    if (cl.kind != ContourKind::EdgeOn) {
        const Vec3 a = af.surface.dir.normalized();
        const Point3 F = af.surface.point + (af.anchor - af.surface.point).dot(a) * a;
        Vec3 w;
        if (cl.kind == ContourKind::CylinderSide) {
            w = t.n.cross(a).normalized();
            if ((af.anchor - F).dot(w) < 0) w = -w;
        } else {
            w = (std::cos(PI / 4) * t.r + std::sin(PI / 4) * t.u).normalized();
        }
        P = F + af.surface.radius * w;
        out = af.surface.convex ? w : Vec3(-w);
    }
    return visibleFromView(k, S, P + PMI_CONTOUR_LIFT * out, t);
}

double distToPolylines(const std::vector<std::vector<Point2>>& polys, const Point2& p) {
    const auto near = nearestOnPolylines(polys, p);
    return near ? (near->first - p).norm() : 1e300;
}

Point2 frontTarget(const kernel::Kernel& k, const regen::PartState& S, const detail::AnnotationFace& af, const ViewTriad& t,
                   const ViewPlacement& pl, const std::vector<std::vector<Point2>>& img) {
    auto T = [&](const Point2& q) { return pl.toSheet(q); };
    const Point2 p0 = Point2(af.anchor.dot(t.r), af.anchor.dot(t.u));
    double x0 = 1e300, x1 = -1e300, y0 = 1e300, y1 = -1e300;
    for (const auto& l : img)
        for (const auto& q : l) {
            x0 = std::min(x0, q.x()), x1 = std::max(x1, q.x());
            y0 = std::min(y0, q.y()), y1 = std::max(y1, q.y());
        }
    if (x1 < x0 || pl.scale <= 0) return T(p0);
    const double clear = std::min(PMI_TARGET_CLEAR_MM, 0.25 * std::min(x1 - x0, y1 - y0));
    if (visibleFromView(k, S, af.anchor, t) && distToPolylines(img, T(p0)) >= clear) return T(p0);
    std::vector<Point2> cand;
    for (int i = 0; i < PMI_TARGET_GRID; ++i)
        for (int j = 0; j < PMI_TARGET_GRID; ++j)
            cand.push_back(Point2(x0 + (x1 - x0) * (i + 0.5) / PMI_TARGET_GRID, y0 + (y1 - y0) * (j + 0.5) / PMI_TARGET_GRID));
    const Point2 c = T(p0);
    std::sort(cand.begin(), cand.end(), [&](const Point2& a, const Point2& b) {
        const double da = (a - c).squaredNorm(), db = (b - c).squaredNorm();
        return da != db ? da < db : (a.x() != b.x() ? a.x() < b.x() : a.y() < b.y());
    });
    std::optional<Point2> visible;
    if (visibleFromView(k, S, af.anchor, t)) visible = c;
    for (const auto& p : cand) {
        const auto Y = facePointAt(k, S, af, t, pl.toView(p));
        if (!Y || !visibleFromView(k, S, *Y, t)) continue;
        if (distToPolylines(img, p) >= clear) return p;
        if (!visible) visible = p;
    }
    return visible.value_or(c);
}

struct TargetHit {
    Point2 S{0, 0};
    bool contour = false;
};
std::optional<TargetHit> annotationTargetHit(const kernel::Kernel& k, const regen::PartState& S, const detail::AnnotationFace& af,
                                             const ViewTriad& t, const ViewPlacement& pl, const std::vector<std::vector<Point2>>& img,
                                             const Point2& q) {
    const Point2 Tq = pl.toSheet(q);
    if (const auto near = nearestOnPolylines(img, Tq); near && (near->first - Tq).norm() <= MARK_TARGET_SNAP_MM)
        return TargetHit{near->first, true};
    if (facePointAt(k, S, af, t, q)) return TargetHit{Tq, false};
    return std::nullopt;
}

const Json* modelAnnotation(const doc::Element& el, const std::string& id) {
    for (const auto& a : el.annotations())
        if (a.value("id", std::string()) == id) return &a;
    return nullptr;
}

bool drawable(const Json& a) {
    const std::string type = a.value("type", std::string());
    return (type == "roughness" || type == "geometric" || type == "datum" || type == "fit") && a.contains("face") && a["face"].is_string();
}

bool fitShownByDimension(const std::vector<const doc::Sheet*>& sheets, const std::string& face) {
    for (const doc::Sheet* sh : sheets)
        for (const auto& dm : sh->dimensions())
            for (const auto& r : dm.refs)
                if (r.name == face || r.name.find("{" + face + "|") != std::string::npos || r.name.find("|" + face + "}") != std::string::npos)
                    return true;
    return false;
}

const doc::SheetDimension* dimensionOfFace(const doc::Sheet& sheet, const std::string& view, const std::string& face) {
    for (const auto& dm : sheet.dimensions())
        if (dm.view == view)
            for (const auto& r : dm.refs)
                if (r.name == face || r.name.find("{" + face + "|") != std::string::npos || r.name.find("|" + face + "}") != std::string::npos)
                    return &dm;
    return nullptr;
}

bool threadedFace(const regen::PartState& S, const detail::AnnotationFace& af) {
    using K = kernel::SurfaceInfo::Kind;
    if (af.surface.kind != K::Cylinder && af.surface.kind != K::Cone) return false;
    for (const auto& th : S.threads) {
        const Vec3 a = th.dir.normalized(), b = af.surface.dir.normalized();
        if (a.cross(b).norm() > PMI_EPS) continue;
        const Vec3 w = af.surface.point - th.origin;
        if ((w - w.dot(a) * a).norm() > PMI_EPS) continue;
        if (af.surface.kind == K::Cylinder && th.taper == 0 && std::abs(af.surface.radius - th.radius) > PMI_EPS) continue;
        return true;
    }
    return false;
}

bool toothFace(const regen::PartState& S, const detail::AnnotationFace& af) {
    for (const auto& g : S.gears) {
        const Vec3 a = g.dir.normalized();
        const Vec3 w = af.anchor - g.origin;
        const double t = w.dot(a), r = (w - t * a).norm();
        const double r0 = std::min(g.df, g.da) / 2, r1 = std::max(g.df, g.da) / 2;
        if (t >= -PMI_EPS && t <= g.width + PMI_EPS && r >= r0 - PMI_EPS && r <= r1 + PMI_EPS) return true;
    }
    return false;
}

std::optional<Point2> nearestOnPitchLines(const std::vector<Primitive>& prims, const std::string& role, const Point2& q) {
    std::optional<Point2> best;
    double bd = 0;
    auto take = [&](const Point2& c) {
        const double dd = (c - q).norm();
        if (!best || dd < bd) best = c, bd = dd;
    };
    for (const auto& pr : prims) {
        if (pr.role != role || pr.lineType != LineType::DashDot) continue;
        if (pr.kind == PrimitiveKind::Line && pr.points.size() == 2) {
            const Point2 a = pr.points[0], b = pr.points[1], ab = b - a;
            const double L2 = ab.squaredNorm();
            const double t = L2 > 0 ? std::clamp((q - a).dot(ab) / L2, 0.0, 1.0) : 0.0;
            take(a + t * ab);
        } else if ((pr.kind == PrimitiveKind::Circle || pr.kind == PrimitiveKind::Arc) && pr.radius > 0) {
            const Point2 v = q - pr.center;
            double ang = v.norm() > 0 ? std::atan2(v.y(), v.x()) : 0.0;
            if (pr.kind == PrimitiveKind::Arc) {
                auto norm = [](double x) { return std::fmod(std::fmod(x, 2 * PI) + 2 * PI, 2 * PI); };
                const double span = norm(pr.end - pr.start);
                if (norm(ang - pr.start) > span) {
                    const Point2 e0 = pr.center + pr.radius * Point2(std::cos(pr.start), std::sin(pr.start));
                    const Point2 e1 = pr.center + pr.radius * Point2(std::cos(pr.end), std::sin(pr.end));
                    take((e0 - q).norm() <= (e1 - q).norm() ? e0 : e1);
                    continue;
                }
            }
            take(pr.center + pr.radius * Point2(std::cos(ang), std::sin(ang)));
        }
    }
    return best;
}

std::optional<std::pair<Point2, Point2>> dimensionLineEnd(const std::vector<Primitive>& prims, const std::string& role) {
    const Primitive* num = nullptr;
    for (const auto& pr : prims)
        if (pr.role == role && pr.kind == PrimitiveKind::Text) {
            num = &pr;
            break;
        }
    if (!num) return std::nullopt;
    const Point2 u(std::cos(num->angle), std::sin(num->angle));
    std::optional<std::pair<Point2, Point2>> best;
    double bd = 0;
    for (const auto& pr : prims) {
        if (pr.role != role || pr.kind != PrimitiveKind::Line || pr.points.size() != 2) continue;
        const Point2 ab = pr.points[1] - pr.points[0];
        if (ab.norm() < 1e-9 || std::abs(ab.normalized().x() * u.y() - ab.normalized().y() * u.x()) > 1e-6) continue;
        const double L2 = ab.squaredNorm();
        const double t = std::clamp((num->position - pr.points[0]).dot(ab) / L2, 0.0, 1.0);
        const double dd = (pr.points[0] + t * ab - num->position).norm();
        if (best && dd >= bd) continue;
        bd = dd;
        best = std::make_pair(pr.points[1].dot(u) >= pr.points[0].dot(u) ? pr.points[1] : pr.points[0], u);
    }
    return best;
}

}

namespace detail {

const doc::Element* annotatedModel(const doc::Document& d, const doc::DrawingView& base, const ModelProvider* models) {
    const doc::Element* me = viewModelElement(d, base, models);
    if (!me) return nullptr;
    const doc::Element& el = *me;
    const bool featureTols = std::any_of(el.features().begin(), el.features().end(),
                                         [](const doc::FeaturePtr& f) { return f->tolerances() && !f->tolerances()->empty(); });
    return annotatable(el) && (!el.annotations().empty() || featureTols) ? &el : nullptr;
}

const Json* holeWallTolerance(const doc::Element& el, const std::string& faceBase) {
    const auto dot = faceBase.find(".side(s1/");
    if (dot == std::string::npos) return nullptr;
    const auto f = el.find(faceBase.substr(0, dot));
    if (!f || f->type() != doc::FeatureType::Hole || f->suppressed()) return nullptr;
    return doc::featureTolerance(*f, "diameter");
}

std::optional<ModelFit> faceFit(const doc::Element& el, const kernel::Kernel& k, const regen::PartState& s, const std::vector<int>& faces,
                                double radius) {
    for (int fi : faces) {
        if (fi < 0 || size_t(fi) >= s.names.faces.size()) continue;
        const auto& fe = s.names.faces[size_t(fi)];
        const Json* t = holeWallTolerance(el, fe.base);
        if (!t) continue;
        const auto surf = kernel::geometry(k).faceSurface(s.bodies.at(size_t(fe.body)).shape, fe.face);
        if (surf.kind != kernel::SurfaceInfo::Kind::Cylinder || std::abs(surf.radius - radius) > DIM_EPS) continue;
        return ModelFit{t, 2 * surf.radius};
    }
    for (const auto& a : el.annotations()) {
        if (a.value("type", std::string()) != "fit" || !a.contains("face")) continue;
        const auto af = resolveAnnotationFace(k, s, a["face"].get<std::string>());
        if (!af || std::find(faces.begin(), faces.end(), af->entry) == faces.end()) continue;
        if (af->surface.kind != kernel::SurfaceInfo::Kind::Cylinder || std::abs(af->surface.radius - radius) > DIM_EPS) continue;
        ModelFit mf{&a, 2 * af->surface.radius};
        mf.mate = fitMate(el, k, s, a, *af);
        return mf;
    }
    return std::nullopt;
}

const Json* fitMate(const doc::Element& el, const kernel::Kernel& k, const regen::PartState& s, const Json& a,
                         const AnnotationFace& af) {
    if (!el.isAssembly() || !a.contains("field")) return nullptr;
    const auto pa = pmi::parseField(a["field"].get<std::string>());
    if (!pa) return nullptr;
    const int bodyA = s.names.faces.at(size_t(af.entry)).body;
    const Vec3 da = af.surface.dir.normalized();
    for (const auto& b : el.annotations()) {
        if (&b == &a || b.value("type", std::string()) != "fit" || !b.contains("face") || !b.contains("field")) continue;
        const auto pb = pmi::parseField(b["field"].get<std::string>());
        if (!pb || pb->hole == pa->hole) continue;
        const auto bf = resolveAnnotationFace(k, s, b["face"].get<std::string>());
        if (!bf || bf->surface.kind != kernel::SurfaceInfo::Kind::Cylinder) continue;
        if (s.names.faces.at(size_t(bf->entry)).body == bodyA) continue;
        if (std::abs(bf->surface.radius - af.surface.radius) > DIM_EPS) continue;
        const Vec3 db = bf->surface.dir.normalized();
        const Vec3 off = bf->surface.point - af.surface.point;
        if (da.cross(db).norm() > DIM_EPS || (off - off.dot(da) * da).norm() > DIM_EPS) continue;
        return &b;
    }
    return nullptr;
}

std::string fitPairText(const Json& a, const Json& b, double nominal, const std::optional<std::string>& mode) {
    const std::string m = mode.value_or("fieldDeviations");
    if (m == "hide") return {};
    const bool aHole = pmi::parseField(a["field"].get<std::string>()) && pmi::parseField(a["field"].get<std::string>())->hole;
    const Json& hole = aHole ? a : b;
    const Json& shaft = aHole ? b : a;
    if (m == "field") return hole["field"].get<std::string>() + "/" + shaft["field"].get<std::string>();
    auto one = [&](const Json& f) {
        const std::string t = toleranceText(f, nominal, std::string("fieldDeviations"));
        return t.empty() ? f["field"].get<std::string>() : t;
    };
    return one(hole) + "/" + one(shaft);
}

std::string toleranceText(const Json& fit, double nominal, const std::optional<std::string>& mode, bool angular) {
    const bool hasField = fit.contains("field") && !angular;
    std::optional<pmi::Deviations> dv;
    if (hasField) {
        if (auto r = pmi::fieldDeviations(fit["field"].get<std::string>(), nominal)) dv = *r;
    } else if (fit.contains("upper") && fit.contains("lower")) {
        dv = pmi::Deviations{fit["upper"].get<double>(), fit["lower"].get<double>()};
    }
    const std::string m = mode.value_or("fieldDeviations");
    if (m == "hide") return {};
    auto devText = [angular](const pmi::Deviations& d) {
        if (angular) return pmi::angleDeviationsText(d);
        if (!inchDimensions()) return pmi::deviationsText(d);
        auto one = [](double v) {
            const std::string b = formatInch(std::abs(v) / MM_PER_INCH, DIM_INCH_DEV_DECIMALS, 0);
            return b == "0" ? b : (v > 0 ? "+" : "\xE2\x88\x92") + b;
        };
        if (std::abs(d.upper + d.lower) <= 1e-9 && std::abs(d.upper) > 1e-9)
            return "\xC2\xB1" + formatInch(std::abs(d.upper) / MM_PER_INCH, DIM_INCH_DEV_DECIMALS, 0);
        const std::string u = one(d.upper), l = one(d.lower);
        if (u != "0" && l != "0") return pmi::alignDeviationDecimals(u, l);
        return u != "0" ? u : l;
    };
    if (!hasField) return dv ? " " + devText(*dv) : std::string();
    const std::string field = fit["field"].get<std::string>();
    if (m == "field" || !dv) return field;
    if (m == "fieldDeviations") return field + "(" + devText(*dv) + ")";
    return " " + devText(*dv);
}

}

bool contract::annotationTargetOnFace(const doc::Document& d, const doc::Sheet& sheet, const doc::SheetMark& m, const Point2& target,
                            const ModelProvider& models) {
    if (m.kind != "annotation") return false;
    const auto t = viewTriad(sheet, m.view);
    if (!t || t->base->flat()) return false;
    const doc::Element* el = viewModelElement(d, *t->base, &models);
    if (el && !annotatable(*el)) el = nullptr;
    const Json* a = m.local ? (m.def ? &*m.def : nullptr) : el ? modelAnnotation(*el, m.source) : nullptr;
    if (!el || !a || !drawable(*a)) return false;
    const auto map = viewMapping(sheet, m.view, models);
    if (!map) return false;
    auto st = viewModelState(sheet, m.view, models);
    if (!st || !*st) return false;
    const kernel::Kernel& k = models.kernel();
    const auto af = detail::resolveAnnotationFace(k, **st, (*a)["face"].get<std::string>());
    if (!af) return false;
    const ViewPlacement pl{m.view, map->offset, map->scale, map->breaks};
    if (!insideDetailCircles(sheet, m.view, target, &models)) return false;
    return annotationTargetHit(k, **st, *af, *t, pl, faceImage(k, **st, *af, *t, pl), target).has_value();
}

bool contract::annotationViewAllowed(const doc::Document& d, const doc::Sheet& sheet, const doc::SheetMark& m, const std::string& view,
                           const ModelProvider& models) {
    if (m.kind != "annotation" || sheet.viewIndex(view) < 0) return false;
    const auto from = viewTriad(sheet, m.view);
    const doc::Element* me = from ? viewModelElement(d, *from->base, &models) : nullptr;
    if (!me || !annotatable(*me)) return false;
    const doc::Element& el = *me;
    const std::vector<const doc::Sheet*> one{&sheet};
    const auto cands = candidatesOf(d, models, one, el);
    if (std::none_of(cands.begin(), cands.end(), [&](const Candidate& c) { return c.view->id() == view; })) return false;
    const Json* a = m.local ? (m.def ? &*m.def : nullptr) : modelAnnotation(el, m.source);
    if (!a || !drawable(*a)) return false;
    auto st = viewModelState(sheet, view, models);
    if (!st || !*st) return false;
    return detail::resolveAnnotationFace(models.kernel(), **st, (*a)["face"].get<std::string>()).has_value();
}

std::string referenceDimensionsNote(int references, bool allReference) {
    if (references <= 0) return {};
    if (allReference) return "Размеры для справок.";
    return references == 1 ? "* Размер для справок." : "* Размеры для справок.";
}

void appendGeneralTolerances(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet, const ModelProvider& models,
                             SheetGraphics& out) {
    const bool allReference = !sheet.dimensions().empty() &&
                              std::all_of(sheet.dimensions().begin(), sheet.dimensions().end(), [](const doc::SheetDimension& a) { return a.reference; });
    const std::string note =
        drawingKind(drawing) == DrawingKind::Gost ? referenceDimensionsNote(out.referenceDimensions, allReference) : std::string();
    auto welds = weldsNote(d, drawing, sheet, models);
    if (!welds) welds = weldStandardNote(d, drawing, sheet, models);
    const std::string weld = welds && welds->here ? welds->text : std::string();
    const std::string weldMass = weldMassNote(d, drawing, sheet, models).value_or(std::string());
    const std::vector<std::string> springs = drawingKind(drawing) == DrawingKind::Gost && !drawing.sheets().empty() && &sheet == &drawing.sheets().front()
                                                 ? springRequirements(drawing, models)
                                                 : std::vector<std::string>();
    std::vector<const Json*> letters;
    {
        std::set<std::string> seen;
        for (const auto& m : sheet.marks()) {
            if (m.kind != "annotation") continue;
            const Json* a = nullptr;
            if (m.local) {
                a = m.def ? &*m.def : nullptr;
            } else if (const auto t = viewTriad(sheet, m.view)) {
                if (const doc::Element* el = viewModelElement(d, *t->base, &models)) a = modelAnnotation(*el, m.source);
            }
            if (!a || a->value("type", std::string()) != "roughness" || !a->contains("letter") || !a->contains("parameter")) continue;
            if (seen.insert((*a)["letter"].get<std::string>()).second) letters.push_back(a);
        }
    }
    const int above = int(!note.empty()) + int(!weldMass.empty()) + int(!weld.empty()) + int(letters.size()) + int(springs.size());
    const size_t firstMark = out.marks.size();
    generalTolerancesLines(d, drawing, sheet, models, out, above > 0 ? std::to_string(above + 1) + ". " : std::string());
    if (above == 0) return;
    std::optional<Point2> tolerances;
    for (size_t i = firstMark; i < out.marks.size() && !tolerances; ++i)
        if (!out.marks[i].roles.empty() && out.marks[i].roles.front().rfind("pmi:tt:", 0) == 0) tolerances = out.marks[i].anchor;
    const int total = above + int(tolerances.has_value());
    int number = above;
    Point2 at = tolerances ? *tolerances + Point2(0, TT_LINE_MM) : technicalRequirementsAnchor(drawing, sheet, out);
    auto item = [&](const std::string& role, const std::string& text) {
        Out o{role, out.primitives};
        o.text(total > 1 ? std::to_string(number) + ". " + text : text, at, TT_TEXT_MM, "left bottom");
        at += Point2(0, TT_LINE_MM);
        --number;
    };
    if (!note.empty()) item("pmi:tt:reference", note);
    if (!weldMass.empty()) item("pmi:tt:weldMass", weldMass);
    if (!weld.empty()) item("pmi:tt:weld", weld);
    for (auto it = letters.rbegin(); it != letters.rend(); ++it) {
        const Json& a = **it;
        const std::string letter = a["letter"].get<std::string>();
        Out o{"pmi:tt:roughness:" + letter, out.primitives};
        const double g = TT_TEXT_MM / 2;
        const pmi::Glyph sign = pmi::roughnessGlyph(a.value("sign", std::string("any")), 0, false);
        const std::string prefix = total > 1 ? std::to_string(number) + ". " : std::string();
        double x = at.x();
        o.text(prefix, at, TT_TEXT_MM, "left bottom");
        x += widthOf(prefix, TT_TEXT_MM);
        auto glyphAt = [&]() {
            o.glyph(sign, Point2(x - pmi::ROUGHNESS_SHORT_LEG_X * g, at.y()), g);
            x += (pmi::ROUGHNESS_LONG_LEG_X - pmi::ROUGHNESS_SHORT_LEG_X) * g + 0.3 * g;
        };
        glyphAt();
        const std::string mid = letter + " = ";
        o.text(mid, Point2(x, at.y()), TT_TEXT_MM, "left bottom");
        x += widthOf(mid, TT_TEXT_MM);
        glyphAt();
        o.text(pmi::roughnessText(a), Point2(x, at.y()), TT_TEXT_MM, "left bottom");
        at += Point2(0, TT_LINE_MM);
        --number;
    }
    for (auto it = springs.rbegin(); it != springs.rend(); ++it) item("pmi:tt:spring", *it);
}

static void drawAnnotationMarks(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet, const ModelProvider& models,
                                SheetGraphics& out, bool afterDimensions) {
    const size_t errors0 = out.errors.size();
    std::map<std::pair<std::string, int>, int> stack;
    forEachViewMark(sheet, "annotation", out, [&](const doc::SheetMark& m, const ViewTriad& tr, const ViewPlacement* pl) {
        const ViewTriad* t = &tr;
        if (!sheet.views()[size_t(sheet.viewIndex(m.view))].pmi()) return;
        const doc::Element* el = viewModelElement(d, *t->base, &models);
        if (el && !annotatable(*el)) el = nullptr;
        const Json* a = m.local ? (m.def ? &*m.def : nullptr) : el ? modelAnnotation(*el, m.source) : nullptr;
        if (!el || (!m.local && (!a || !drawable(*a)))) return markLost(out, m, m.source);
        if (!a || !drawable(*a)) return;
        if (!pl) return;
        if (!m.local && a->contains("joinedTo")) {
            const std::string host = (*a)["joinedTo"].get<std::string>();
            const Json* ha = modelAnnotation(*el, host);
            if (ha && ha->value("type", std::string()) == "geometric" && drawable(*ha))
                for (const auto& hm : sheet.marks())
                    if (hm.kind == "annotation" && !hm.local && hm.source == host && sheet.viewIndex(hm.view) >= 0) return;
        }
        if (!faceShown(d, *t->base, models, *el, (*a)["face"].get<std::string>())) return;
        if (!viewShows(*t->base, ViewObject::Annotation)) return;
        auto st = viewModelState(sheet, m.view, models);
        if (!st || !*st) return;
        const kernel::Kernel& k = models.kernel();
        const regen::PartState& S = **st;
        const auto af = detail::resolveAnnotationFace(k, S, (*a)["face"].get<std::string>());
        if (!af) return;
        const std::string type = a->value("type", std::string());
        const doc::SheetDimension* threadDim = type == "roughness" && !m.position && !m.target && threadedFace(S, *af)
                                                   ? dimensionOfFace(sheet, m.view, (*a)["face"].get<std::string>())
                                                   : nullptr;
        if (afterDimensions != (threadDim != nullptr)) return;
        const auto dimLine = threadDim ? dimensionLineEnd(out.primitives, "dim:" + threadDim->id) : std::nullopt;
        Place p = autoPlace(*af, *t, *pl, type);
        const bool onAxis = p.across && (type == "datum" || (type == "geometric" && pmi::axisTolerance(*a)));
        if (onAxis) p.o = (p.S - *p.across).normalized();
        const auto img = faceImage(k, S, *af, *t, *pl);
        const auto hit = m.target ? annotationTargetHit(k, S, *af, *t, *pl, img, Point2((*m.target)[0], (*m.target)[1]))
                                  : std::nullopt;
        if (hit) {
            p.S = hit->S;
            p.contour = hit->contour;
            p.free = true;
            if (m.position) {
                const Point2 E((*m.position)[0], (*m.position)[1]);
                if ((E - p.S).norm() >= MARK_MIN_LEADER_MM) p.o = (E - p.S).normalized();
                p.E = (E - p.S).norm() >= MARK_MIN_LEADER_MM ? E : Point2(p.S + MARK_MIN_LEADER_MM * p.o);
            } else {
                p.E = p.S + PMI_LEADER_MM * p.o;
            }
        } else if (m.position) {
            const Point2 E((*m.position)[0], (*m.position)[1]);
            const auto near = nearestOnPolylines(img, E);
            if (!near) return;
            p.S = near->first;
            p.free = true;
            p.contour = true;
            if ((E - p.S).norm() >= MARK_MIN_LEADER_MM) {
                p.o = (E - p.S).normalized();
                p.E = E;
            } else {
                p.E = p.S + MARK_MIN_LEADER_MM * p.o;
            }
        } else {
            if (!p.contour) p.S = frontTarget(k, S, *af, *t, *pl, img);
            if (dimLine) {
                const Point2 u = dimLine->second;
                Point2 nrm(-u.y(), u.x());
                if (nrm.y() < 0) nrm = -nrm;
                p.S = dimLine->first + PMI_LEADER_MM * u;
                p.o = nrm;
                p.contour = true;
                p.across.reset();
            } else if (type == "roughness" && toothFace(S, *af)) {
                if (const auto q = nearestOnPitchLines(out.primitives, "view:" + m.view + ":gear", p.S)) {
                    p.S = *q;
                    p.contour = true;
                    p.across.reset();
                }
            }
            const int j = dimLine ? 0 : stack[{m.view, af->entry}]++;
            const Point2 shift = double(j) * PMI_STACK_MM * Point2(p.o.y(), -p.o.x());
            p.S += shift;
            if (p.across) *p.across += shift;
            p.E = p.S + PMI_LEADER_MM * p.o;
        }
        if (type == "geometric" && p.free && p.contour)
            if (const auto dir = outlineDirectionAt(img, p.S)) {
                Point2 nrm(-dir->y(), dir->x());
                if (nrm.dot(p.E - p.S) < 0) nrm = -nrm;
                if (std::abs(nrm.dot(p.o)) < std::cos(PMI_EDGE_ON_DEG * PI / 180) && (p.E - p.S).dot(nrm) > MARK_MIN_LEADER_MM)
                    p.kink = p.S + MARK_MIN_LEADER_MM * nrm;
            }
        Out o2{"view:" + m.view + ":pmi:" + (m.source.empty() ? m.id : m.source), out.primitives};
        if (dimLine) o2.line(dimLine->first, p.S);
        Point2 anchor(0, 0);
        auto moreFaces = [&]() {
            if (!a->contains("faces")) return;
            for (const auto& fj : (*a)["faces"]) {
                const auto bf = detail::resolveAnnotationFace(k, S, fj.get<std::string>());
                if (!bf) continue;
                const auto bimg = faceImage(k, S, *bf, *t, *pl);
                if (bimg.empty()) continue;
                Place q = autoPlace(*bf, *t, *pl, type);
                if (!q.contour) q.S = frontTarget(k, S, *bf, *t, *pl, bimg);
                if ((anchor - q.S).norm() < MARK_MIN_LEADER_MM) continue;
                leader(o2, q.S, anchor, (anchor - q.S).normalized(), q.contour);
            }
        };
        if (type == "roughness") {
            anchor = roughness(o2, *a, p, p.contour && outlineBordersHatch(out.primitives, "view:" + m.view + ":hatch", img, p.S));
            moreFaces();
            if (a->contains("boundary"))
                if (const auto bf = detail::resolveAnnotationFace(k, S, (*a)["boundary"].get<std::string>())) {
                    const auto bimg = faceImage(k, S, *bf, *t, *pl);
                    for (const auto& poly : img)
                        for (size_t i = 0; !bimg.empty() && i + 1 < poly.size(); ++i)
                            if (distToPolylines(bimg, poly[i]) <= PMI_HATCH_ON_OUTLINE_MM && distToPolylines(bimg, poly[i + 1]) <= PMI_HATCH_ON_OUTLINE_MM)
                                o2.line(poly[i], poly[i + 1]);
                }
        } else if (type == "geometric") {
            FrameBox box;
            anchor = geometric(o2, *a, p, std::nullopt, &box);
            moreFaces();
            if (a->contains("arrowTo"))
                if (const auto bf = detail::resolveAnnotationFace(k, S, (*a)["arrowTo"].get<std::string>())) {
                    const auto bimg = faceImage(k, S, *bf, *t, *pl);
                    if (!bimg.empty()) {
                        Place q = autoPlace(*bf, *t, *pl, type);
                        if (!q.contour) q.S = frontTarget(k, S, *bf, *t, *pl, bimg);
                        const Point2 R(box.x0 + box.W, box.y0 + box.H / 2), R1 = R + Point2(PMI_TEXT_MM, 0);
                        o2.line(R, R1);
                        if ((R1 - q.S).norm() > 1e-9) leader(o2, q.S, R1, (R1 - q.S).normalized(), q.contour);
                    }
                }
            if (!m.local) {
                std::set<std::string> seen{m.source};
                std::string host = m.source;
                const Json* ha = a;
                for (bool more = true; more;) {
                    more = false;
                    for (const auto& j : el->annotations()) {
                        if (j.value("type", std::string()) != "geometric" || j.value("joinedTo", std::string()) != host || !drawable(j)) continue;
                        const std::string jid = j.value("id", std::string());
                        if (!seen.insert(jid).second) break;
                        const double below = ha->contains("textBelow") ? PMI_TEXT_MM + PMI_FRAME_TEXT_GAP : 0;
                        geometric(o2, j, p, Point2(box.x0, box.y0 - below), &box);
                        host = jid;
                        ha = &j;
                        more = true;
                        break;
                    }
                }
            }
        } else if (type == "fit") {
            if (af->surface.kind != kernel::SurfaceInfo::Kind::Cylinder) return;
            if (fitShownByDimension(drawingSheets(drawing, sheet), (*a)["face"].get<std::string>())) return;
            anchor = fitSign(o2, *a, p, 2 * af->surface.radius);
        } else {
            anchor = datum(o2, *a, p);
            if (a->contains("area"))
                for (const auto& poly : img) o2.styled(poly, LineType::DashDotThick, Weight::Medium);
        }
        if (onAxis && !p.free)
            axisDimensionLine(o2, p, 2 * af->surface.radius, !fitShownByDimension(drawingSheets(drawing, sheet), (*a)["face"].get<std::string>()));
        if (m.local)
            for (auto& pr : out.primitives)
                if (pr.role == o2.role) pr.local = true;
        std::optional<Point2> end;
        if ((anchor - p.S).norm() > 1e-9) end = p.S;
        out.marks.push_back({m.id, anchor, {o2.role}, end});
    });
    if (afterDimensions) out.errors.erase(out.errors.begin() + std::ptrdiff_t(errors0), out.errors.end());
}

void appendAnnotations(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet, const ModelProvider& models,
                       SheetGraphics& out) {
    drawAnnotationMarks(d, drawing, sheet, models, out, false);
    appendRestRoughness(d, drawing, sheet, models, gearTablesWidth(drawing, sheet, models), out);
}

void appendDimensionRoughness(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet, const ModelProvider& models,
                              SheetGraphics& out) {
    drawAnnotationMarks(d, drawing, sheet, models, out, true);
}

namespace {

struct ViewChooser {
    const doc::Document& d;
    const doc::Element& drawing;
    const doc::Sheet& sheet;
    const ModelProvider& models;
    std::set<std::string> selected;
    std::map<const doc::Sheet*, std::unique_ptr<MarkRoom>> rooms;
    std::vector<doc::SheetMark> placed;
    std::map<size_t, SheetBox> placedBoxes;

    std::function<const regen::PartState*(const Candidate&)> stateOf;
    bool checkVisibility = true;

    bool suits(const detail::AnnotationFace* afp, const Candidate& c, ViewClass want) const {
        if (!afp) return false;
        const detail::AnnotationFace& af = *afp;
        if (c.triad.cutOrigin && (af.anchor - *c.triad.cutOrigin).dot(c.triad.n) > PMI_EPS) return false;
        if (c.view->kind() == "detail" &&
            (Point2(af.anchor.dot(c.triad.r), af.anchor.dot(c.triad.u)) - Point2(c.view->center()[0], c.view->center()[1])).norm() > c.view->radius())
            return false;
        if (stateOf)
            if (const regen::PartState* S = stateOf(c); S && toothFace(*S, af)) {
                bool lines = false;
                for (const auto& g : S->gears) {
                    const double an = std::abs(g.dir.normalized().dot(c.triad.n));
                    lines = lines || an <= PMI_EPS || 1 - an <= PMI_EPS;
                }
                return lines && want == ViewClass::Contour;
            }
        if (classify(af, c.triad).cls != want) return false;
        if (want == ViewClass::Contour && stateOf && checkVisibility)
            if (const regen::PartState* S = stateOf(c); S && !contourVisible(models.kernel(), *S, af, c.triad)) return false;
        return true;
    }

    MarkRoom& roomOf(const doc::Sheet* sh) {
        auto& r = rooms[sh];
        if (!r) r = std::make_unique<MarkRoom>(markRoom(d, drawing, *sh, models));
        return *r;
    }

    std::optional<SheetBox> imageBox(const doc::Sheet* sh, const doc::SheetMark& m, size_t placedBefore) {
        MarkRoom& room = roomOf(sh);
        doc::Sheet tmp = *sh;
        tmp.marks().clear();
        tmp.dimensions().clear();
        for (const auto& o : sh->marks())
            if (o.kind == "annotation" && o.view == m.view && !o.position) tmp.marks().push_back(o);
        if (sh == &sheet)
            for (size_t i = 0; i < placedBefore && i < placed.size(); ++i)
                if (placed[i].view == m.view) {
                    doc::SheetMark o = placed[i];
                    o.id = "placed:" + std::to_string(i);
                    tmp.marks().push_back(std::move(o));
                }
        doc::SheetMark probe = m;
        probe.id = "probe:";
        probe.position.reset();
        tmp.marks().push_back(std::move(probe));
        SheetGraphics g;
        g.width = room.graphics.width;
        g.height = room.graphics.height;
        g.placements = room.graphics.placements;
        const std::string font = drawingFont(drawing);
        const DrawingFontScope scope(font);
        appendAnnotations(d, drawing, tmp, models, g);
        const auto it = std::find_if(g.marks.begin(), g.marks.end(), [](const MarkPlacement& p) { return p.mark == "probe:"; });
        if (it == g.marks.end()) return std::nullopt;
        std::vector<Primitive> prims;
        for (const auto& p : g.primitives)
            if (std::find(it->roles.begin(), it->roles.end(), p.role) != it->roles.end()) prims.push_back(p);
        if (prims.empty()) return std::nullopt;
        applyDrawingFont(prims, font);
        return primitivesExtent(prims);
    }

    int interference(const Candidate& c, const doc::SheetMark& m) {
        const auto box = imageBox(c.sheet, m, placed.size());
        if (!box) return 1;
        std::vector<SheetBox> extra;
        if (c.sheet == &sheet)
            for (size_t i = 0; i < placed.size(); ++i) {
                auto it = placedBoxes.find(i);
                if (it == placedBoxes.end()) {
                    const auto b = imageBox(&sheet, placed[i], i);
                    it = placedBoxes.emplace(i, b.value_or(SheetBox{})).first;
                }
                if (!it->second.empty()) extra.push_back(it->second);
            }
        return markInterference(roomOf(c.sheet), *box, c.view->id(), extra);
    }

    template <class AfOf>
    const Candidate* choose(const AfOf& afOf, const std::vector<Candidate>& cands, const doc::SheetMark& m) {
        checkVisibility = true;
        if (const Candidate* c = chooseOnce(afOf, cands, m)) return c;
        checkVisibility = false;
        const Candidate* c = chooseOnce(afOf, cands, m);
        checkVisibility = true;
        return c;
    }
    template <class AfOf>
    const Candidate* chooseOnce(const AfOf& afOf, const std::vector<Candidate>& cands, const doc::SheetMark& m) {
        if (!selected.empty())
            for (ViewClass want : {ViewClass::Contour, ViewClass::Front})
                for (const auto& c : cands)
                    if (c.sheet == &sheet && selected.count(c.view->id()) && suits(afOf(c), c, want)) return &c;
        std::vector<const Candidate*> order;
        for (bool iso : {false, true}) {
            for (ViewClass want : {ViewClass::Contour, ViewClass::Front})
                for (const auto& c : cands)
                    if (isometric(c) == iso && suits(afOf(c), c, want)) order.push_back(&c);
            if (!order.empty()) break;
        }
        if (order.size() <= 1) return order.empty() ? nullptr : order.front();
        const Candidate* best = nullptr;
        int bestN = 0;
        for (const Candidate* c : order) {
            doc::SheetMark probe = m;
            probe.view = c->view->id();
            const int n = interference(*c, probe);
            if (n == 0) return c;
            if (!best || n < bestN) best = c, bestN = n;
        }
        return best;
    }
};

}

std::vector<doc::SheetMark> annotationMarks(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet,
                                            const ModelProvider& models, const std::vector<std::string>& views) {
    std::vector<doc::SheetMark> out;
    const auto sheets = drawingSheets(drawing, sheet);
    ViewChooser chooser{d, drawing, sheet, models, {}, {}, {}, {}};
    for (const auto& v : views)
        if (sheet.viewIndex(v) >= 0) chooser.selected.insert(v);
    std::vector<const doc::Element*> elems;
    for (const auto& v : sheet.views()) {
        const auto t = viewTriad(sheet, v.id());
        if (!t) continue;
        const doc::Element* el = detail::annotatedModel(d, *t->base, &models);
        if (el && std::find(elems.begin(), elems.end(), el) == elems.end()) elems.push_back(el);
    }
    for (const doc::Element* el : elems) {
        const kernel::Kernel& k = models.kernel();
        const auto cands = candidatesOf(d, models, sheets, *el, &chooser.selected, &sheet);
        regen::StatePtr plain, exploded;
        for (const auto& c : cands) {
            regen::StatePtr& slot = c.triad.base->exploded() ? exploded : plain;
            if (!slot && viewShows(*c.triad.base, ViewObject::Annotation))
                if (auto st = viewModel(models, *c.triad.base); st && *st) slot = *st;
        }
        if (!plain && !exploded) continue;
        chooser.stateOf = [&](const Candidate& c) -> const regen::PartState* {
            const regen::StatePtr& st = c.triad.base->exploded() ? exploded : plain;
            return st ? st.get() : nullptr;
        };
        const doc::DrawingView* elBase = nullptr;
        for (const auto& c : cands) elBase = elBase ? elBase : c.triad.base;
        for (const auto& a : el->annotations()) {
            if (!drawable(a)) continue;
            const std::string face = a["face"].get<std::string>();
            if (elBase && !faceShown(d, *elBase, models, *el, face)) continue;
            if (a.value("type", std::string()) == "fit" && fitShownByDimension(sheets, face)) continue;
            std::optional<detail::AnnotationFace> af;
            if (plain) af = detail::resolveAnnotationFace(k, *plain, face);
            std::optional<detail::AnnotationFace> afEx;
            if (exploded) afEx = detail::resolveAnnotationFace(k, *exploded, face);
            if (!af && !afEx) continue;
            auto afOf = [&](const Candidate& c) -> const detail::AnnotationFace* {
                const auto& f = c.triad.base->exploded() ? afEx : af;
                return f ? &*f : nullptr;
            };
            doc::SheetMark m;
            m.kind = "annotation";
            m.source = a.value("id", std::string());
            const Candidate* c = chooser.choose(afOf, cands, m);
            if (!c || c->sheet != &sheet) continue;
            m.view = c->view->id();
            chooser.placed.push_back(m);
            out.push_back(std::move(m));
        }
    }
    for (const auto& rp : restModels(d, models, sheets, &chooser.selected, &sheet)) {
        if (rp.sheet != &sheet) continue;
        doc::SheetMark m;
        m.kind = "restRoughness";
        m.view = rp.view;
        out.push_back(std::move(m));
    }
    const doc::Sheet* where = nullptr;
    std::string view;
    where = nullptr;
    view.clear();
    if (const doc::Element* gm = propertyModel(d, models, sheets, &where, &view, [](const doc::Element& el) { return el.generalTolerances().has_value(); })) {
        const bool firstSheet = !sheets.empty() && sheets.front() == &sheet;
        doc::SheetMark m;
        m.kind = "generalTolerances";
        if (where == &sheet && (firstSheet || drawingKind(drawing) != DrawingKind::Gost)) {
            m.view = view;
            out.push_back(std::move(m));
        } else if (firstSheet && where != &sheet && drawingKind(drawing) == DrawingKind::Gost) {
            m.source = sourceKey(d, models, sheets, *gm);
            out.push_back(std::move(m));
        }
    }
    return out;
}

}
