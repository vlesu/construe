// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_drawing/sheet_object_tool.h"
#include "api/core.h"
#include "api_drawing/drawings.h"
#include "app_widgets/command_menu.h"

#include "app_widgets/messages.h"
#include "base_geom/tolerance.h"
#include "api_drawing/drawing_types.h"
#include "doc/model.h"

#include <QMenu>

#include <algorithm>

namespace construe::app {

void failed(const SheetHost& h, const Error& e) {
    if (h.fail) h.fail(e);
    else toast(h, errorText(e), true);
}

void toast(const SheetHost& h, const QString& text, bool error) {
    if (h.toast) h.toast(text.toStdString(), error);
}

void status(const SheetHost& h, const QString& text) {
    if (h.status) h.status(text.toStdString());
}

SheetRef sheetRef(std::shared_ptr<const doc::Document> d, const std::string& sheetId) {
    SheetRef r;
    if (!d || !d->active().isDrawing()) return r;
    const int si = d->active().sheetIndex(sheetId);
    if (si < 0) return r;
    r.sheet = &d->active().sheets()[size_t(si)];
    r.doc = std::move(d);
    return r;
}

bool filterTakesEntity(SelectionFilter f, const drawing::ViewEntity& e) {
    const bool point = e.kind == drawing::ViewEntity::Kind::Point, axis = e.ref == "axis" || e.ref == "center";
    switch (f) {
        case SelectionFilter::All: return true;
        case SelectionFilter::Faces: return false;
        case SelectionFilter::Edges: return !point && !axis;
        case SelectionFilter::Vertices: return point && !axis;
        case SelectionFilter::SketchesPlanes: return axis;
    }
    return true;
}

SheetObjectTool::SheetObjectTool(DrawingView* view, SheetHost host, QObject* parent) : QObject(parent), view_(view), h_(std::move(host)) {}

std::shared_ptr<const doc::Document> SheetObjectTool::document() const { return api::core(h_.session()).document().document; }

SheetRef SheetObjectTool::sheet() const { return sheetRef(document(), h_.currentSheet()); }

const std::vector<drawing::ViewEntity>& SheetObjectTool::entitiesOf(const std::string& viewId) const {
    auto it = entities_.find(viewId);
    if (it == entities_.end()) {
        auto r = api_drawing::drawingsOf(h_.session()).viewEntities(h_.currentSheet(), viewId);
        it = entities_.emplace(viewId, r ? std::move(*r) : std::vector<drawing::ViewEntity>()).first;
    }
    return it->second;
}

double SheetObjectTool::tolMm(int px) const { return safeDiv(px, view_->zoom()); }

QString SheetObjectTool::drawnText(const std::vector<std::string>& roles, const std::string& fallback) const {
    for (const auto& pr : view_->graphics().primitives)
        if (pr.kind == drawing::PrimitiveKind::Text && !pr.text.empty() && std::find(roles.begin(), roles.end(), pr.role) != roles.end())
            return QString::fromStdString(pr.text);
    return QString::fromStdString(fallback);
}

bool SheetObjectTool::canEdit(const std::string&, QString*) const { return false; }

bool SheetObjectTool::edit(const std::string&) { return false; }

int SheetObjectTool::editVariant() const { return 0; }

void SheetObjectTool::fillMenu(const std::string& id, QMenu& menu) {
    if (hasEditing()) {
        QString why;
        QAction* e = addCommandItem(menu, "actionSheetEdit", editVariant(), [this, id] { edit(id); });
        if (!canEdit(id, &why)) {
            e->setEnabled(false);
            e->setToolTip(why);
            menu.setToolTipsVisible(true);
        }
    }
    addMenuItems(id, menu);
    addCommandItem(menu, "actionSheetDelete", [this, id] { remove(id); });
}

void SheetObjectTool::remove(const std::string& idRef) {
    const std::string id = idRef;
    if (id.empty()) return;
    if (id == selected_) select({});
    if (auto s = deleteObject(id); !s) failed(h_, s.error());
}

Status SheetObjectTool::erase(const std::string& idRef) {
    const std::string id = idRef;
    if (std::find(selection_.begin(), selection_.end(), id) != selection_.end()) {
        std::vector<std::string> rest;
        for (const auto& x : selection_)
            if (x != id) rest.push_back(x);
        setSelection(rest);
    }
    return deleteObject(id);
}

void SheetObjectTool::toggle(const std::string& id) {
    if (id.empty()) return;
    std::vector<std::string> ids;
    bool had = false;
    for (const auto& x : selection_)
        if (x == id) had = true;
        else ids.push_back(x);
    if (!had) ids.push_back(id);
    setSelection(ids);
}

void SheetObjectTool::setSelection(const std::vector<std::string>& ids) {
    std::vector<std::string> sel;
    for (const auto& id : ids)
        if (!id.empty() && std::find(sel.begin(), sel.end(), id) == sel.end()) sel.push_back(id);
    if (sel == selection_) return;
    selection_ = std::move(sel);
    selected_ = selection_.empty() ? std::string() : selection_.back();
    selectionChanged();
    view_->update();
}

void SheetObjectTool::select(const std::string& id) {
    if (id == selected_ && selection_.size() <= 1) return;
    selected_ = id;
    selection_ = id.empty() ? std::vector<std::string>{} : std::vector<std::string>{id};
    selectionChanged();
    if (!id.empty() && h_.selected) h_.selected();
    view_->update();
}

void SheetObjectTool::setSelectionFilter(SelectionFilter f) {
    if (f == filter_) return;
    filter_ = f;
    filterChanged();
    view_->update();
}

void SheetObjectTool::refresh() {
    entities_.clear();
    if (!selection_.empty()) {
        const SheetRef sh = sheet();
        std::vector<std::string> kept;
        for (const auto& id : selection_)
            if (exists(sh, id)) kept.push_back(id);
        selection_ = std::move(kept);
        selected_ = selection_.empty() ? std::string() : selection_.back();
    }
    selectionChanged();
    view_->update();
}

bool SheetObjectTool::escape() {
    if (selected_.empty()) return false;
    select({});
    return true;
}

bool SheetObjectTool::key(int k) {
    if (k != Qt::Key_Delete || placing() || selected_.empty()) return false;
    remove(selected_);
    return true;
}

}
