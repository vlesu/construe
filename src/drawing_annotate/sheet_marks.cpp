// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_annotate/sheet_marks.h"
#include "drawing_annotate/cut_plan.h"
#include "regen/assembly_model.h"
#include "doc/model.h"

#include <algorithm>

namespace construe::drawing {

std::string markModel(const doc::Sheet& sheet, const doc::SheetMark& m) {
    if (m.kind == "generalTolerances" && m.view.empty()) return m.source;
    const auto t = viewTriad(sheet, m.view);
    if (!t) return {};
    return t->base->refFile().empty() ? t->base->refElement() : t->base->refFile() + "#" + t->base->refElement();
}

doc::DismissedMark contract::markKey(const doc::Sheet& sheet, const doc::SheetMark& m) {
    return {m.kind, markModel(sheet, m), m.kind == "generalTolerances" ? std::string() : m.source};
}

std::vector<doc::SheetMark> contract::modelMarks(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet,
                                       const ModelProvider& models, const std::vector<std::string>& views) {
    if (isCutPlan(drawing)) return {};
    std::vector<doc::DismissedMark> taken;
    bool sheetSeen = false;
    for (const auto& sh : drawing.sheets()) {
        const doc::Sheet& s = sh.id() == sheet.id() ? sheet : sh;
        sheetSeen = sheetSeen || sh.id() == sheet.id();
        for (const auto& m : s.marks()) taken.push_back(markKey(s, m));
    }
    if (!sheetSeen)
        for (const auto& m : sheet.marks()) taken.push_back(markKey(sheet, m));
    std::vector<doc::SheetMark> out;
    auto add = [&](std::vector<doc::SheetMark> marks) {
        for (auto& m : marks) {
            const doc::DismissedMark k = markKey(sheet, m);
            if (std::find(taken.begin(), taken.end(), k) != taken.end()) continue;
            taken.push_back(k);
            out.push_back(std::move(m));
        }
    };
    add(annotationMarks(d, drawing, sheet, models, views));
    add(weldMarks(d, drawing, sheet, models, views));
    return out;
}

std::optional<std::pair<Point2, size_t>> nearestOnPolylines(const std::vector<std::vector<Point2>>& polys, const Point2& p) {
    std::optional<std::pair<Point2, size_t>> best;
    double bestD = 0;
    for (size_t i = 0; i < polys.size(); ++i) {
        const auto& pl = polys[i];
        for (size_t j = 0; j < pl.size(); ++j) {
            Point2 q = pl[j];
            if (j + 1 < pl.size()) {
                const Point2 a = pl[j], dv = pl[j + 1] - a;
                const double l2 = dv.squaredNorm();
                const double t = l2 > 0 ? std::clamp((p - a).dot(dv) / l2, 0.0, 1.0) : 0.0;
                q = a + t * dv;
            } else if (pl.size() > 1) {
                continue;
            }
            const double dd = (p - q).norm();
            if (!best || dd < bestD) {
                best = std::make_pair(q, i);
                bestD = dd;
            }
        }
    }
    return best;
}

}

namespace construe::drawing {

const ViewPlacement* findPlacement(const SheetGraphics& out, const std::string& view) {
    const auto it = std::find_if(out.placements.begin(), out.placements.end(), [&](const ViewPlacement& p) { return p.view == view; });
    return it == out.placements.end() ? nullptr : &*it;
}

void markLost(SheetGraphics& out, const doc::SheetMark& m, const std::string& source) {
    out.errors.push_back({m.id, Error("DRAWING_MARK_SOURCE_LOST").with("source", source)});
}

void forEachViewMark(const doc::Sheet& sheet, std::string_view kind, SheetGraphics& out, const ViewMarkFn& fn, bool withoutView) {
    for (const auto& m : sheet.marks()) {
        if (m.kind != kind) continue;
        if (withoutView && m.view.empty()) continue;
        if (sheet.viewIndex(m.view) < 0) {
            out.errors.push_back({m.id, Error("DRAWING_MARK_VIEW_NOT_FOUND").with("view", m.view)});
            continue;
        }
        const auto t = viewTriad(sheet, m.view);
        if (!t) continue;
        fn(m, *t, findPlacement(out, m.view));
    }
}

void contract::carryViewMarks(const doc::Sheet& before, doc::Sheet& after) {
    for (auto& m : after.marks()) {
        if (m.view.empty() || !m.position) continue;
        const auto a = viewPose(before, m.view), b = viewPose(after, m.view);
        if (!a || !b || a->scale <= 0) continue;
        const Point2 c0 = a->center.value_or(Point2(0, 0)), c1 = b->center.value_or(Point2(0, 0));
        if (a->pos == b->pos && a->scale == b->scale && c0 == c1) continue;
        const Point2 P((*m.position)[0], (*m.position)[1]);
        const Point2 q = (P - a->pos) / a->scale + c0 - c1;
        const Point2 Q = b->pos + b->scale * q;
        m.position = std::array<double, 2>{Q.x(), Q.y()};
    }
    for (auto& t : after.texts()) {
        if (t.view().empty()) continue;
        const auto a = viewPose(before, t.view()), b = viewPose(after, t.view());
        if (!a || !b || a->scale <= 0) continue;
        const Point2 c0 = a->center.value_or(Point2(0, 0)), c1 = b->center.value_or(Point2(0, 0));
        if (a->pos == b->pos && a->scale == b->scale && c0 == c1) continue;
        const Point2 P(t.position()[0], t.position()[1]);
        const Point2 Q = b->pos + b->scale * ((P - a->pos) / a->scale + c0 - c1);
        t.position() = {Q.x(), Q.y()};
    }
}

bool lostBinding(std::string_view code) {
    return code == "DRAWING_DIM_REF_LOST" || code == "DRAWING_CONS_REF_LOST" || code == "DRAWING_CONS_VIEW_NOT_FOUND" ||
           code == "DRAWING_MARK_SOURCE_LOST" || code == "DRAWING_MARK_VIEW_NOT_FOUND";
}

bool instanceSuppressed(const doc::Element& assembly, const std::string& ref) {
    std::string top = regen::topInstanceOf(ref);
    for (const auto& p : assembly.patterns())
        if (p.id() == top) {
            if (p.suppressed()) return true;
            top = p.source();
        }
    for (const auto& in : assembly.instances())
        if (in.id() == top) return in.suppressed();
    return false;
}

bool contract::instancePathShown(const doc::Document& d, const doc::Element& assembly, const std::string& ref,
                       const std::function<const doc::Document*(const std::string& file)>& linked) {
    const doc::Document* D = &d;
    const doc::Element* A = &assembly;
    std::string rest = ref;
    for (int depth = 0; A && A->isAssembly() && depth < 64; ++depth) {
        const size_t slash = rest.find('/');
        if (slash == std::string::npos) return true;
        std::string top = rest.substr(0, slash);
        rest = rest.substr(slash + 1);
        for (const auto& p : A->patterns())
            if (p.id() == top) {
                if (p.suppressed()) return false;
                top = p.source();
                const size_t k = rest.find('/');
                rest = k == std::string::npos ? std::string() : rest.substr(k + 1);
                break;
            }
        const doc::Instance* in = nullptr;
        for (const auto& x : A->instances())
            if (x.id() == top) in = &x;
        if (!in) return true;
        if (in->hidden() || in->suppressed()) return false;
        if (!in->refFile().empty()) D = linked ? linked(in->refFile()) : nullptr;
        const int ei = D ? D->elementIndex(in->refElement()) : -1;
        A = ei < 0 ? nullptr : &D->elements()[size_t(ei)];
    }
    return true;
}

bool onSuppressedInstance(const doc::Document& d, const doc::Sheet& sheet, const std::string& view, const std::string& ref) {
    if (ref.empty()) return false;
    const doc::DrawingView* base = doc::chainBaseView(sheet, view);
    if (!base || !base->refFile().empty()) return false;
    const int ei = d.elementIndex(base->refElement());
    return ei >= 0 && d.elements()[size_t(ei)].isAssembly() && instanceSuppressed(d.elements()[size_t(ei)], ref);
}

std::set<std::string> contract::lostObjects(const doc::Document& d, const doc::Sheet& sheet, const SheetGraphics& built) {
    auto viewOf = [&](const std::string& id) -> std::string {
        for (const auto& x : sheet.dimensions())
            if (x.id == id) return x.view;
        for (const auto& x : sheet.constructions())
            if (x.id == id) return x.view;
        for (const auto& x : sheet.marks())
            if (x.id == id) return x.view;
        for (const auto& x : sheet.texts())
            if (x.id() == id) return x.view();
        return {};
    };
    std::set<std::string> lost;
    for (const auto& e : built.errors) {
        if (!lostBinding(e.error.code)) continue;
        std::string ref;
        for (const char* key : {"name", "source"})
            if (const auto it = e.error.params.find(key); it != e.error.params.end())
                if (const auto* v = std::get_if<std::string>(&it->second)) ref = *v;
        if (onSuppressedInstance(d, sheet, viewOf(e.view), ref)) continue;
        lost.insert(e.view);
    }
    return lost;
}

}
