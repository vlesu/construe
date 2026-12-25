// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_annotate/cut_plan.h"
#include "regen/sheet_part.h"

#include "base_geom/constants.h"
#include "drawing_annotate/designation.h"
#include "drawing_views/primitive_builders.h"
#include "regen/assembly_model.h"
#include "doc/model.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_projection.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>

namespace construe::drawing {

namespace {

std::string materialOf(const doc::Element* el) {
    if (!el || !el->material() || !el->material()->is_object()) return {};
    const auto it = el->material()->find("name");
    return it != el->material()->end() && it->is_string() ? it->get<std::string>() : std::string();
}

CutCurve mirrored(CutCurve p) {
    for (auto& q : p.points) q.x() = -q.x();
    p.center.x() = -p.center.x();
    if (p.kind == CutCurve::Kind::Arc) {
        const double s = p.start, e = p.end;
        p.start = PI - e;
        p.end = PI - s;
    }
    return p;
}

std::vector<std::string> segments(const std::string& path) {
    std::vector<std::string> out;
    size_t from = 0;
    for (size_t p = path.find('/'); ; p = path.find('/', from)) {
        out.push_back(path.substr(from, p == std::string::npos ? std::string::npos : p - from));
        if (p == std::string::npos) break;
        from = p + 1;
    }
    return out;
}

std::optional<CutPart> platePart(const kernel::Kernel& k, const regen::PartState& st) {
    if (st.bodies.size() != 1) return std::nullopt;
    const BBox3 bb = kernel::measure(k).bbox(st.bodies[0].shape);
    const double t = bb.max().z() - bb.min().z();
    if (!(t > 0)) return std::nullopt;
    Plane mid;
    mid.origin = Point3(0, 0, (bb.min().z() + bb.max().z()) / 2);
    mid.x = Vec3::UnitX(), mid.y = Vec3::UnitY(), mid.normal = Vec3::UnitZ();
    auto curves = kernel::projection(k).planeSection(st.bodies[0].shape, mid);
    if (!curves || curves->empty()) return std::nullopt;
    CutPart p;
    p.thickness = t;
    for (const auto& c : *curves) {
        switch (c.kind) {
            case kernel::Curve2::Kind::Line:
                if ((c.p2 - c.p1).norm() > CUT_JOIN_TOL) cutAddCurve(p.contour, cutLine(c.p1, c.p2));
                break;
            case kernel::Curve2::Kind::Circle: cutAddCurve(p.contour, cutCircle(c.center, c.radius)); break;
            case kernel::Curve2::Kind::Arc: cutAddCurve(p.contour, cutArc(c.center, c.radius, c.start, c.end)); break;
            case kernel::Curve2::Kind::Spline:
                if (auto pts = cutSplinePoints(c.spline); pts.size() >= 2) cutAddCurve(p.contour, cutPolyline(std::move(pts), false));
                break;
            default: break;
        }
    }
    Point2 lo(1e300, 1e300), hi(-1e300, -1e300);
    for (const auto& q : p.contour) cutExtendCurveBox(q, lo, hi);
    if (lo.x() > hi.x()) return std::nullopt;
    p.min = lo, p.max = hi;
    return p;
}

}

void cutExtendPlace(const Primitive& p, Point2& lo, Point2& hi) {
    cutExtendBox(p, lo, hi);
    if (p.kind != PrimitiveKind::Text) return;
    const double w = textWidthOrEstimate(p.text, p.height);
    const std::string h = p.align.substr(0, p.align.find(' '));
    const double x0 = h == "center" ? p.position.x() - w / 2 : h == "right" ? p.position.x() - w : p.position.x();
    const bool top = p.align.find("top") != std::string::npos;
    lo = lo.cwiseMin(Point2(x0, top ? p.position.y() - p.height : p.position.y()));
    hi = hi.cwiseMax(Point2(x0 + w, top ? p.position.y() : p.position.y() + p.height));
}

Result<CutAssembly> contract::cutAssemblyItems(const doc::Document& d, const doc::Sheet& sheet, const doc::DrawingView& v,
                                     const regen::AssemblyState& as, const ModelProvider& models) {
    CutAssembly out;
    const doc::Document* asmDoc = v.refFile().empty() ? &d : models.linkedDocument(v.refFile());
    auto docOf = [&](const regen::InstanceEntry& e) -> const doc::Document* {
        if (e.file.empty()) return asmDoc;
        if (doc::isLibraryRef(e.file)) return nullptr;
        return models.linkedDocument(e.file);
    };
    auto elementOf = [](const doc::Document* D, const std::string& id) -> const doc::Element* {
        if (!D) return nullptr;
        const int i = D->elementIndex(id);
        return i < 0 ? nullptr : &D->elements()[size_t(i)];
    };
    const doc::Element* top = asmDoc ? elementOf(asmDoc, v.refElement()) : nullptr;
    std::vector<std::pair<const doc::Document*, std::string>> onSheet;
    for (const auto& w : sheet.views())
        if (w.kind() == "base" && w.id() != v.id()) onSheet.push_back({w.refFile().empty() ? &d : models.linkedDocument(w.refFile()), w.refElement()});
    std::map<std::string, int> parity;
    auto isMirror = [&](const regen::InstanceEntry& e) {
        if (e.pattern.empty()) return false;
        const auto seg = segments(e.path);
        for (size_t i = seg.size(); i-- > 0;) {
            if (seg[i] != e.pattern || i + 1 >= seg.size()) continue;
            std::string owner;
            for (size_t k = 0; k < i; ++k) owner += (k ? "/" : "") + seg[k];
            const doc::Element* O = top;
            if (!owner.empty()) {
                const regen::InstanceEntry* oe = as.find(owner);
                O = oe && oe->kind == "assembly" ? elementOf(docOf(*oe), oe->element) : nullptr;
            }
            if (!O) continue;
            for (const auto& p : O->patterns())
                if (p.id() == e.pattern) return p.mode() == "mirror";
        }
        return false;
    };
    struct Group {
        size_t first = 0;
        int count = 0;
    };
    std::map<std::tuple<const doc::Document*, std::string, uint64_t, int>, Group> groups;
    const bool label = v.cutQuantity() == "label";
    for (const auto& e : as.instances) {
        int par = isMirror(e) ? 1 : 0;
        if (!e.copyOf.empty())
            if (const auto it = parity.find(e.copyOf); it != parity.end()) par ^= it->second;
        parity[e.path] = par;
        if (e.kind != "part" || !e.state || e.error) continue;
        bool off = false;
        for (const std::string& p : regen::refSelfAndAncestors(e.path))
            if (const regen::InstanceEntry* a = as.find(p); a && (a->suppressed || a->hidden)) off = true;
        if (off) continue;
        if (!e.frame.empty() && e.instance.rfind('p', 0) == 0) {
            auto part = platePart(models.kernel(), *e.state);
            if (!part) {
                ++out.nonSheet;
                continue;
            }
            char gk[160];
            std::snprintf(gk, sizeof(gk), "plate %.4f %.4f %.4f %zu", part->thickness, part->max.x() - part->min.x(), part->max.y() - part->min.y(), part->contour.size());
            const auto key = std::make_tuple(asmDoc, std::string(gk), uint64_t(0), par);
            if (label)
                if (auto it = groups.find(key); it != groups.end()) {
                    out.items[it->second.first].count = ++it->second.count;
                    continue;
                }
            CutAssemblyItem it;
            it.key = e.path;
            it.part = std::move(*part);
            it.name = e.name;
            const std::string tail = e.frame + "/" + e.instance;
            const std::string prefix = e.path.size() > tail.size() ? e.path.substr(0, e.path.size() - tail.size() - 1) : std::string();
            const doc::Element* owner = top;
            const doc::Document* ownerDoc = asmDoc;
            if (!prefix.empty()) {
                const regen::InstanceEntry* pe = as.find(prefix);
                ownerDoc = pe ? docOf(*pe) : nullptr;
                owner = pe ? elementOf(ownerDoc, pe->element) : nullptr;
            }
            if (const auto f = owner ? owner->find(e.frame) : nullptr; f && f->pattern() && f->pattern()->def().contains("plates"))
                for (const auto& pl : f->pattern()->def()["plates"])
                    if (pl.value("id", std::string()) == e.instance && pl.contains("material") && pl["material"].is_object())
                        it.material = pl["material"].value("name", std::string());
            if (it.material.empty() && ownerDoc && doc::isLibraryRef(e.file))
                if (const doc::LibraryPart* lp = ownerDoc->libraryPart(doc::libraryRefId(e.file)); lp && lp->document)
                    it.material = materialOf(elementOf(lp->document.get(), e.element));
            groups[key] = {out.items.size(), 1};
            if (std::none_of(out.thicknesses.begin(), out.thicknesses.end(),
                             [&](double t) { return std::abs(t - it.part.thickness) <= CUT_THICKNESS_TOL; }))
                out.thicknesses.push_back(it.part.thickness);
            out.items.push_back(std::move(it));
            continue;
        }
        const doc::Document* D = docOf(e);
        if (!D || !e.connection.empty() || !regen::hasFlatPattern(*e.state)) {
            ++out.nonSheet;
            continue;
        }
        if (std::any_of(onSheet.begin(), onSheet.end(), [&](const auto& o) { return o.first == D && o.second == e.element; })) continue;
        const auto key = std::make_tuple(D, e.element, e.stateKey, par);
        if (label)
            if (auto it = groups.find(key); it != groups.end()) {
                out.items[it->second.first].count = ++it->second.count;
                continue;
            }
        const doc::Element* el = elementOf(D, e.element);
        auto part = cutPartEngraved(models.kernel(), e.state, el, e.element, e.file);
        if (!part) {
            ++out.nonSheet;
            continue;
        }
        if (par) {
            for (auto& p : part->contour) p = mirrored(p);
            for (auto& p : part->engraving) p = mirrored(p);
            const Point2 lo = part->min, hi = part->max;
            part->min = Point2(-hi.x(), lo.y());
            part->max = Point2(-lo.x(), hi.y());
        }
        CutAssemblyItem it;
        it.key = e.path;
        it.part = std::move(*part);
        it.mirrored = par != 0;
        if (el) {
            it.name = el->name();
            if (const auto des = effectiveDesignation(*D, *el); des && !des->empty()) it.designation = *des;
        }
        it.material = materialOf(el);
        if (el && el->sheetStock())
            it.stock = regen::sheetStockDesignation(*el->sheetStock(), it.part.thickness, el->material() ? *el->material() : Json());
        groups[key] = {out.items.size(), 1};
        if (std::none_of(out.thicknesses.begin(), out.thicknesses.end(),
                         [&](double t) { return std::abs(t - it.part.thickness) <= CUT_THICKNESS_TOL; }))
            out.thicknesses.push_back(it.part.thickness);
        out.items.push_back(std::move(it));
    }
    return out;
}

std::string cutItemTitle(const CutAssemblyItem& it) {
    std::string s = it.designation;
    if (!it.name.empty()) s += (s.empty() ? "" : " ") + it.name;
    if (it.count > 1) s += (s.empty() ? "×" : " ×") + std::to_string(it.count);
    return s;
}

void cutDrawItem(const std::string& viewId, const CutAssemblyItem& it, const Point2& center, SheetGraphics& g) {
    const Point2 anchor = (it.part.min + it.part.max) / 2;
    const Point2 off = center - anchor;
    auto place = [&](Primitive p, const std::string& cls, const char* color) {
        for (auto& q : p.points) q += off;
        p.center += off;
        p.lineType = LineType::Solid;
        p.weight = Weight::Thin;
        p.role = "view:" + viewId + ":@" + it.key + ":" + cls;
        p.color = color;
        g.primitives.push_back(std::move(p));
    };
    for (const auto& p : it.part.contour) place(cutPrimitive(p), "cut", CUT_COLOR_CONTOUR);
    for (const auto& p : it.part.engraving) place(cutPrimitive(p), "engrave", CUT_COLOR_ENGRAVE);
    const double y0 = it.part.min.y() + off.y() - CUT_LABEL_GAP_MM;
    auto text = [&](const std::string& s, double y, const std::string& cls) {
        Primitive t;
        t.kind = PrimitiveKind::Text;
        t.text = s;
        t.position = Point2(center.x(), y);
        t.height = CUT_LABEL_MM;
        t.align = "center top";
        t.role = "view:" + viewId + ":@" + it.key + ":" + cls;
        t.color = CUT_COLOR_LABEL;
        g.primitives.push_back(std::move(t));
    };
    const std::string title = cutItemTitle(it);
    if (!title.empty()) text(title, y0, "cutName");
    text(it.stock.empty() ? cutLabel(it.material, it.part.thickness) : it.stock, y0 - CUT_LABEL_LINE_MM, "cutLabel");
}

Eigen::AlignedBox2d cutItemPlace(const CutAssemblyItem& it, const Point2& center) {
    SheetGraphics g;
    cutDrawItem("x", it, center, g);
    Point2 lo(1e300, 1e300), hi(-1e300, -1e300);
    for (const auto& p : g.primitives) cutExtendPlace(p, lo, hi);
    if (lo.x() > hi.x()) return Eigen::AlignedBox2d(center, center);
    return Eigen::AlignedBox2d(lo, hi);
}

Point2 cutFreePosition(const std::vector<Eigen::AlignedBox2d>& occupied, double w, double h) {
    std::vector<Point2> cand = {Point2(CUT_SHEET_MARGIN_MM, CUT_SHEET_MARGIN_MM)};
    for (const auto& r : occupied) {
        cand.push_back(Point2(r.max().x() + CUT_LAYOUT_GAP_MM, r.min().y()));
        cand.push_back(Point2(r.min().x(), r.max().y() + CUT_LAYOUT_GAP_MM));
    }
    const double right = CUT_SHEET_W - CUT_SHEET_MARGIN_MM;
    auto fits = [&](const Point2& c) {
        if (c.x() < CUT_SHEET_MARGIN_MM - 1e-9 || c.y() < CUT_SHEET_MARGIN_MM - 1e-9) return false;
        if (c.x() + w > right + 1e-9 && std::abs(c.x() - CUT_SHEET_MARGIN_MM) > 1e-9) return false;
        for (const auto& r : occupied) {
            const double g = CUT_LAYOUT_GAP_MM - 1e-9;
            if (c.x() < r.max().x() + g && c.x() + w > r.min().x() - g && c.y() < r.max().y() + g && c.y() + h > r.min().y() - g) return false;
        }
        return true;
    };
    std::optional<Point2> best;
    for (const auto& c : cand)
        if (fits(c) && (!best || c.y() < best->y() - 1e-9 || (std::abs(c.y() - best->y()) <= 1e-9 && c.x() < best->x())))
            best = c;
    if (best) return *best;
    double ymax = CUT_SHEET_MARGIN_MM;
    for (const auto& r : occupied) ymax = std::max(ymax, r.max().y() + CUT_LAYOUT_GAP_MM);
    return Point2(CUT_SHEET_MARGIN_MM, ymax);
}

std::vector<Eigen::AlignedBox2d> cutOccupiedBoxes(const SheetGraphics& g) {
    std::vector<std::pair<std::string, Eigen::AlignedBox2d>> boxes;
    for (const auto& p : g.primitives) {
        if (p.role.rfind("view:", 0) != 0) continue;
        const size_t c1 = p.role.find(':', 5);
        std::string key = p.role.substr(0, c1);
        if (c1 != std::string::npos && p.role.compare(c1 + 1, 1, "@") == 0) key = p.role.substr(0, p.role.find(':', c1 + 1));
        Point2 lo(1e300, 1e300), hi(-1e300, -1e300);
        cutExtendPlace(p, lo, hi);
        if (lo.x() > hi.x()) continue;
        auto it = std::find_if(boxes.begin(), boxes.end(), [&](const auto& b) { return b.first == key; });
        if (it == boxes.end()) it = boxes.insert(boxes.end(), {key, Eigen::AlignedBox2d()});
        it->second.extend(lo);
        it->second.extend(hi);
    }
    std::vector<Eigen::AlignedBox2d> out;
    for (auto& b : boxes) out.push_back(b.second);
    return out;
}

Point2 cutPlaceFree(const CutAssemblyItem& it, std::vector<Eigen::AlignedBox2d>& occupied, bool* overflow) {
    const Eigen::AlignedBox2d at0 = cutItemPlace(it, Point2(0, 0));
    const Point2 corner = cutFreePosition(occupied, at0.sizes().x(), at0.sizes().y());
    const Point2 center = corner - at0.min();
    const Eigen::AlignedBox2d placed(at0.min() + center, at0.max() + center);
    occupied.push_back(placed);
    if (overflow && (placed.max().y() > CUT_SHEET_H - CUT_SHEET_MARGIN_MM + 1e-9 || placed.max().x() > CUT_SHEET_W - CUT_SHEET_MARGIN_MM + 1e-9))
        *overflow = true;
    return center;
}

}
