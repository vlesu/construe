// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_drawing/sheet_selection.h"
#include "api/core.h"
#include "api_drawing/drawings.h"

#include "app_widgets/theme.h"
#include "api_drawing/drawing_types.h"
#include "doc/model.h"

#include <algorithm>
#include <map>
#include <set>
#include <utility>

namespace construe::app {

std::vector<SheetObjectPick> selectedSheetObjects(const std::vector<SheetObjectTool*>& tools) {
    std::vector<SheetObjectPick> out;
    for (SheetObjectTool* t : tools)
        for (const auto& id : t->selection()) out.push_back({t, id});
    return out;
}

size_t sheetSelectionSize(const std::vector<SheetObjectTool*>& tools, const DrawingView& view) {
    return selectedSheetObjects(tools).size() + view.selectedViews().size();
}

std::vector<SheetObjectPick> sheetObjectsInside(const std::vector<SheetObjectTool*>& tools, const DrawingView& view,
                                                const std::optional<Eigen::AlignedBox2d>& box) {
    std::vector<SheetObjectPick> out;
    for (SheetObjectTool* t : tools)
        for (const auto& id : t->objectIds()) {
            const Eigen::AlignedBox2d b = view.rolesBox(t->rolesOf(id));
            if (b.isEmpty()) continue;
            if (!box || box->contains(b)) out.push_back({t, id});
        }
    return out;
}

void selectSheetObjects(const std::vector<SheetObjectTool*>& tools, const std::vector<SheetObjectPick>& picks, bool add) {
    for (SheetObjectTool* t : tools) {
        std::vector<std::string> ids;
        if (add) ids = t->selection();
        for (const auto& p : picks)
            if (p.tool == t) ids.push_back(p.id);
        t->setSelection(ids);
    }
}

std::vector<std::string> sheetGroupRoles(const std::vector<SheetObjectTool*>& tools, const DrawingView& view) {
    if (sheetSelectionSize(tools, view) < 2) return {};
    std::vector<std::string> out;
    for (const auto& p : selectedSheetObjects(tools))
        for (const auto& r : p.tool->rolesOf(p.id)) out.push_back(r);
    return out;
}

SheetGroupResult deleteSheetSelection(api::Session& s, const std::vector<SheetObjectTool*>& tools, const std::vector<std::string>& views) {
    SheetGroupResult out;
    const auto picks = selectedSheetObjects(tools);
    api::core(s).beginGroup("undo.group.deleteSheetObjects");
    for (const auto& p : picks) {
        if (auto st = p.tool->erase(p.id); st) ++out.done;
        else if (!out.error) out.error = st.error();
    }
    const auto d = api::core(s).document().document;
    for (const auto& id : views) {
        bool present = false;
        for (const auto& sh : d->active().sheets())
            for (const auto& v : sh.views()) present = present || v.id() == id;
        if (!present) continue;
        if (auto st = api_drawing::drawingsOf(s).deleteView(id); st) ++out.done;
        else if (!out.error) out.error = st.error();
    }
    (void)api::core(s).endGroup();
    return out;
}

namespace {

std::string objectView(const doc::Sheet& sh, const SheetObjectTool& t, const std::string& id) {
    const std::string kind = t.kind();
    if (kind == "dimension")
        for (const auto& o : sh.dimensions())
            if (o.id == id) return o.view;
    if (kind == "mark")
        for (const auto& o : sh.marks())
            if (o.id == id) return o.view;
    if (kind == "construction")
        for (const auto& o : sh.constructions())
            if (o.id == id) return o.view;
    return {};
}

}

SheetGroupResult moveSheetSelection(api::Session& s, const std::vector<SheetObjectTool*>& tools, const std::string& sheetId,
                                    const std::vector<std::string>& views, const Point2& delta) {
    SheetGroupResult out;
    const SheetRef sh = sheetRef(api::core(s).document().document, sheetId);
    if (!sh) return out;
    auto mv = api_drawing::drawingsOf(s).viewDragMoves(sheetId, views, delta);
    const std::vector<std::pair<std::string, Point2>> moves = mv ? std::move(*mv) : std::vector<std::pair<std::string, Point2>>{};
    std::set<std::string> moved;
    for (const auto& [id, p] : moves) moved.insert(id);
    const auto picks = selectedSheetObjects(tools);
    api::core(s).beginGroup("undo.group.moveSheetObjects");
    for (const auto& [id, p] : moves) {
        if (auto st = api_drawing::drawingsOf(s).updateView(id, api::Json{{"position", {p.x(), p.y()}}}); st) ++out.done;
        else if (!out.error) out.error = st.error();
    }
    for (const auto& p : picks) {
        const std::string v = objectView(*sh, *p.tool, p.id);
        if (!v.empty() && moved.count(v)) continue;
        if (auto st = p.tool->moveBy(p.id, delta); st) ++out.done;
        else if (!out.error) out.error = st.error();
    }
    (void)api::core(s).endGroup();
    return out;
}

bool SheetGroupDrag::press(const Point2& at) {
    if (!h_.grabs || !h_.grabs(at)) return false;
    pressed_ = true;
    dragging_ = false;
    from_ = at;
    return true;
}

void SheetGroupDrag::move(const Point2& at, bool leftDown) {
    if (!leftDown || !pressed_) return;
    if (!dragging_ && (at - from_).norm() * view_->zoom() > DRAG_THRESHOLD_PX) dragging_ = true;
    if (dragging_) view_->setGroupShift(at - from_);
}

void SheetGroupDrag::release(const Point2& at) {
    if (!pressed_) return;
    pressed_ = false;
    const bool dragged = std::exchange(dragging_, false);
    view_->setGroupShift(Point2(0, 0));
    if (dragged) {
        if (h_.moved) h_.moved(at - from_);
    } else if (h_.clicked) {
        h_.clicked(from_);
    }
}

}
