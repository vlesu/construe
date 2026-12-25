// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_views/view_moves.h"

#include "drawing_views/sheet_views.h"
#include "doc/model.h"

#include <algorithm>

namespace construe::drawing {

namespace {

const doc::DrawingView* viewOf(const doc::Sheet& sheet, const std::string& id) {
    const int i = sheet.viewIndex(id);
    return i < 0 ? nullptr : &sheet.views()[size_t(i)];
}

bool contains(const std::vector<std::string>& v, const std::string& id) { return std::find(v.begin(), v.end(), id) != v.end(); }

}

std::vector<std::string> dependentViews(const doc::Sheet& sheet, const std::string& viewId) {
    std::vector<std::string> out;
    std::vector<std::string> todo{viewId};
    while (!todo.empty()) {
        const std::string p = todo.back();
        todo.pop_back();
        for (const auto& v : sheet.views())
            if ((v.kind() == "projected" || v.kind() == "section" || v.kind() == "detail") && v.parent() == p && v.id() != viewId &&
                !contains(out, v.id())) {
                out.push_back(v.id());
                todo.push_back(v.id());
            }
    }
    std::vector<std::string> ordered;
    for (const auto& v : sheet.views())
        if (contains(out, v.id())) ordered.push_back(v.id());
    return ordered;
}

namespace {

std::vector<std::string> roots(const doc::Sheet& sheet, const std::vector<std::string>& dragged) {
    std::vector<std::string> taken;
    for (const auto& id : dragged) {
        const doc::DrawingView* v = viewOf(sheet, id);
        if (!v || v->kind() == "projected") continue;
        for (auto& d : dependentViews(sheet, id)) taken.push_back(std::move(d));
    }
    std::vector<std::string> out;
    for (const auto& id : dragged)
        if (viewOf(sheet, id) && !contains(taken, id) && !contains(out, id)) out.push_back(id);
    return out;
}

}

std::vector<std::string> contract::viewDragGroup(const doc::Sheet& sheet, const std::vector<std::string>& dragged) {
    std::vector<std::string> out;
    for (const auto& id : roots(sheet, dragged)) {
        out.push_back(id);
        if (viewOf(sheet, id)->kind() == "projected") continue;
        for (auto& d : dependentViews(sheet, id))
            if (!contains(out, d)) out.push_back(std::move(d));
    }
    return out;
}

std::vector<std::pair<std::string, Point2>> contract::viewDragMoves(const doc::Sheet& sheet, const std::vector<std::string>& dragged,
                                                          const Point2& delta) {
    std::vector<std::pair<std::string, Point2>> out;
    const auto lead = roots(sheet, dragged);
    for (const auto& id : viewDragGroup(sheet, dragged)) {
        const doc::DrawingView* v = viewOf(sheet, id);
        if (!contains(lead, id)) {
            out.emplace_back(id, Point2(v->position()[0], v->position()[1]) + delta);
            continue;
        }
        const auto eff = effectiveViewPosition(sheet, id);
        if (!eff) continue;
        Point2 pos = *eff + delta;
        if (v->kind() == "projected")
            if (const auto q = effectiveViewPosition(sheet, v->parent()))
                pos = v->direction() == "top" || v->direction() == "bottom" ? Point2(q->x(), pos.y()) : Point2(pos.x(), q->y());
        out.emplace_back(id, pos);
    }
    return out;
}

}
