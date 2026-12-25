// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app/main_window.h"

#include "app_features/command_panel.h"
#include "app_features/feature_panel_api.h"
#include "app_widgets/messages.h"
#include "app/part_tool.h"
#include "app_widgets/pick_cycle.h"
#include "api_geometry/geometry.h"

#include <QApplication>
#include <QKeyEvent>

#include <algorithm>

namespace construe::app {

namespace {
std::set<PickTarget> levelFaces(const View& v, const std::string& path) {
    std::set<PickTarget> out;
    for (const auto& b : v.bodies())
        if (b.mesh.bodyId.rfind(path + "/", 0) == 0)
            for (const auto& fr : b.mesh.faceRanges) out.insert({PickTarget::Kind::Face, b.mesh.bodyId, fr.name});
    return out;
}
}

std::vector<PickTarget> MainWindow::orderedCandidates(const QPoint& pos, const PickTarget& first) const {
    std::vector<PickTarget> c = clickCandidates(pos);
    if (first.kind != PickTarget::Kind::None) {
        std::erase(c, first);
        c.insert(c.begin(), first);
    }
    return c;
}

bool MainWindow::tabPickKey(QKeyEvent* k) {
    if (k->key() != Qt::Key_Tab && k->key() != Qt::Key_Backtab) return false;
    if (k->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) return false;
    const bool back = k->key() == Qt::Key_Backtab || (k->modifiers() & Qt::ShiftModifier);
    if (mode_ == Mode::Sketch) {
        if (!sketch_ || !lastViewCursor_ || !app_sketch::sketchTabPick(*sketch_, lastViewCursor_->toPoint(), back)) return false;
        ctx_->hide();
        ctxTimer_.stop();
        return true;
    }
    if (!partTool_ || partTool_->dragging() || !lastViewCursor_) return false;
    const QPoint pos = lastViewCursor_->toPoint();
    if (!tabPick_ || (pos - tabPick_->pos).manhattanLength() > PICK_CYCLE_SAME_POINT_PX) {
        std::vector<PickTarget> c = orderedCandidates(pos, view_->pickAt(pos, true, true, true));
        if (c.empty()) {
            dropTabPick();
            return false;
        }
        tabPick_ = TabPick{pos, std::move(c), 0};
    }
    ctx_->hide();
    ctxTimer_.stop();
    TabPick& t = *tabPick_;
    const int n = int(t.cands.size());
    t.index = tabStep(t.index, n, back);
    const PickTarget& c = t.cands[size_t(t.index)];
    view_->setTreeHover(isInstanceLevel(c) ? levelFaces(*view_, c.body) : std::set<PickTarget>{c}, true);
    setPrompt(text("ui.sel.tabCycle", {{"name", candidateCaption(c)}, {"k", QString::number(t.index + 1)}, {"n", QString::number(n)}}));
    return true;
}

std::optional<PickTarget> MainWindow::takeTabPick(const QPoint& pos) {
    if (!tabPick_) return std::nullopt;
    const TabPick t = *tabPick_;
    dropTabPick();
    if ((pos - t.pos).manhattanLength() > PICK_CYCLE_SAME_POINT_PX) return std::nullopt;
    cycle_.chose(pos, t.cands, t.index);
    cyclePrev_.reset();
    return t.cands[size_t(t.index)];
}

void MainWindow::dropTabPick() {
    if (!tabPick_) return;
    tabPick_.reset();
    view_->setTreeHover({});
}

bool MainWindow::sheetTabPickKey(QKeyEvent* k) {
    if (k->key() != Qt::Key_Tab && k->key() != Qt::Key_Backtab) return false;
    if (k->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) return false;
    if (!drawingView_ || !lastSheetCursor_) return false;
    const bool back = k->key() == Qt::Key_Backtab || (k->modifiers() & Qt::ShiftModifier);
    const QPoint pos = lastSheetCursor_->toPoint();
    if (!sheetTab_ || (pos - sheetTab_->pos).manhattanLength() > PICK_CYCLE_SAME_POINT_PX) {
        std::vector<SheetPick> c = sheetCandidates(drawingView_->widgetToSheet(Point2(lastSheetCursor_->x(), lastSheetCursor_->y())));
        if (c.empty()) {
            dropSheetTabPick();
            return false;
        }
        sheetTab_ = SheetTabPick{pos, std::move(c), 0};
    }
    SheetTabPick& t = *sheetTab_;
    const int n = int(t.cands.size());
    t.index = tabStep(t.index, n, back);
    const SheetPick& p = t.cands[size_t(t.index)];
    if (const app_drawing::SheetObjects* tool = sheetObjectTool(p.kind)) drawingView_->setListHover(tool->rolesOf(p.id), {});
    else drawingView_->setListHover({}, p.id);
    setPrompt(text("ui.sel.tabCycle", {{"name", sheetPickCaption(p)}, {"k", QString::number(t.index + 1)}, {"n", QString::number(n)}}));
    return true;
}

void MainWindow::dropSheetTabPick() {
    if (!sheetTab_) return;
    sheetTab_.reset();
    if (drawingView_) drawingView_->setListHover({}, {});
}

bool MainWindow::openViewObjectRow(const QPoint& pos) {
    if (mode_ != Mode::Part) return false;
    const PickTarget t = view_->pickAt(pos);
    if (!doubleClickOpensRow(t)) return false;
    const std::string row = treeRowOfView(t);
    QTreeWidgetItem* it = row.empty() ? nullptr : tree_->itemById(row);
    if (!it) return false;
    tree_->activateNode(it);
    return true;
}

bool MainWindow::edgeChainClick(const QPoint& pos, Qt::KeyboardModifiers mods) {
    CommandPanel* panel = commandPanel();
    const bool partSelection = mode_ == Mode::Part;
    if (!partSelection && !(panel && panel->takesEdgeChains())) return false;
    const PickTarget e = view_->pickAt(pos, true, true, true);
    if (e.kind != PickTarget::Kind::Edge || e.body.empty() || (!assemblyActive() && e.body.find('/') != std::string::npos)) return false;
    auto* fp = mode_ == Mode::FeatureEdit ? dynamic_cast<FeaturePanel*>(panel) : nullptr;
    const api::StateRef state = fp ? fp->selectionState() : api::StateRef::final();
    const auto slash = e.body.rfind('/');
    const std::string path = slash == std::string::npos ? std::string() : e.body.substr(0, slash + 1);
    const auto chain = api_geometry::of(model_->session()).tangentChain(path + e.name, state);
    if (!chain) return false;
    dropTabPick();
    cyclePrev_.reset();
    std::vector<PickTarget> edges;
    for (const auto& name : chain->edges)
        if (name.compare(0, path.size(), path) == 0) edges.push_back({PickTarget::Kind::Edge, e.body, name.substr(path.size())});
    if (edges.empty()) return false;
    auto taken = [&](const PickTarget& t) {
        if (partSelection) return view_->selection().count(t) > 0;
        if (const auto v = panel->edgeTaken(path + t.name)) return *v;
        return view_->selection().count(t) > 0;
    };
    const bool want = taken(e);
    const bool add = mods & (Qt::ControlModifier | Qt::ShiftModifier);
    if (partSelection && !add) {
        partTool_->dispatch(edges.front(), pos, Qt::NoModifier);
        for (size_t i = 1; i < edges.size(); ++i)
            if (!view_->selection().count(edges[i])) partTool_->dispatch(edges[i], pos, Qt::ControlModifier);
    } else {
        for (const PickTarget& t : edges)
            if (taken(t) != want) partTool_->dispatch(t, pos, partSelection ? Qt::ControlModifier : Qt::NoModifier);
    }
    notePickApplied();
    setPrompt(text("ui.sel.chain", {{"n", QString::number(edges.size())}}));
    return true;
}

}
