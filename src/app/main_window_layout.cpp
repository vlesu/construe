// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app/main_window.h"
#include "app_features/study_panel_api.h"

#include "app_widgets/messages.h"
#include "app_widgets/panel_float_api.h"
#include "app_widgets/theme.h"
#include "app/window_placement.h"
#include "api/core.h"

#include <QHeaderView>
#include <QSplitter>
#include <QTableWidget>
#include <QApplication>
#include <QScreen>
#include <QToolButton>

namespace construe::app {

void MainWindow::registerSeparateWindow(QWidget* window) {
    if (!window) return;
    SeparateWindow w;
    w.window = window;
    w.defaultSize = window->size();
    for (QSplitter* sp : window->findChildren<QSplitter*>()) w.splitters.push_back({sp, sp->sizes()});
    separateWindows_.push_back(std::move(w));
    if (!testMode_) {
        const QScreen* screen = QGuiApplication::primaryScreen();
        restoreSeparateWindow(window, availableScreenAreas(), screen ? screen->availableGeometry() : QRect());
    }
}

namespace {
QMargins frameOf(const QWidget* w) {
    if (w->isVisible() && !(w->windowState() & (Qt::WindowMaximized | Qt::WindowFullScreen)) && w->frameGeometry().size() != w->geometry().size()) {
        const QRect f = w->frameGeometry(), g = w->geometry();
        return QMargins(g.left() - f.left(), g.top() - f.top(), f.right() - g.right(), f.bottom() - g.bottom());
    }
    return QMargins(WINDOW_FRAME_ALLOWANCE_SIDE, WINDOW_FRAME_ALLOWANCE_TOP, WINDOW_FRAME_ALLOWANCE_SIDE, WINDOW_FRAME_ALLOWANCE_SIDE);
}

SavedWindowGeometry placeOf(const QWidget* w) {
    SavedWindowGeometry g;
    g.maximized = (w->windowState() & (Qt::WindowMaximized | Qt::WindowFullScreen)) != 0;
    if (g.maximized) {
        const QMargins f = frameOf(w);
        const QRect n = w->normalGeometry();
        g.rect = QRect(n.topLeft() - QPoint(f.left(), f.top()), n.size());
    } else {
        g.rect = QRect(w->pos(), w->size());
    }
    return g;
}
}

bool MainWindow::restorePlacement(const std::vector<QRect>& screens, const QRect& primary) {
    const auto saved = parseWindowGeometry(appSettings_->windowGeometry("main"));
    if (!saved) return false;
    std::vector<QPoint> occupied;
    for (QWidget* t : QApplication::topLevelWidgets())
        if (t != this && qobject_cast<MainWindow*>(t) && t->isVisible()) occupied.push_back(t->pos());
    const WindowPlacement p =
        restoredWindowPlacement(*saved, screens, primary, QSize(WINDOW_MIN_W, WINDOW_MIN_H), frameOf(this), occupied);
    if (windowState() & (Qt::WindowMaximized | Qt::WindowFullScreen)) setWindowState(windowState() & ~(Qt::WindowMaximized | Qt::WindowFullScreen));
    setMinimumSize(p.minimum);
    setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
    resize(p.size);
    move(p.pos);
    if (p.maximized) setWindowState(windowState() | Qt::WindowMaximized);
    return true;
}

void MainWindow::restoreSeparateWindow(QWidget* window, const std::vector<QRect>& screens, const QRect& primary) {
    if (!window) return;
    const auto saved = parseWindowGeometry(appSettings_->windowGeometry(window->objectName()));
    if (!saved) return;
    SavedWindowGeometry normal = *saved;
    normal.maximized = false;
    const WindowPlacement p = restoredWindowPlacement(normal, screens, primary, window->minimumSize(), frameOf(window));
    window->resize(p.size);
    window->move(p.pos);
}

void MainWindow::restoreSeparateWindows(const std::vector<QRect>& screens, const QRect& primary) {
    for (const SeparateWindow& w : separateWindows_) restoreSeparateWindow(w.window, screens, primary);
}

void MainWindow::saveWindowPlacement() {
    appSettings_->setWindowGeometry("main", windowGeometryText(placeOf(this)));
}

void MainWindow::saveSeparateWindowPlacement(QWidget* window) {
    if (!window || window->objectName().isEmpty()) return;
    SavedWindowGeometry g = placeOf(window);
    g.maximized = false;
    appSettings_->setWindowGeometry(window->objectName(), windowGeometryText(g));
}

LayoutParts MainWindow::layoutParts() {
    LayoutParts p;
    p.owner = this;
    p.split = split_;
    p.left = left_;
    p.properties = props_;
    p.variables = variables_->widget();
    p.ribbon = ribbon_;
    p.specHeader = specRows_ ? specRows_->horizontalHeader() : nullptr;
    p.drawingPanelShown = [this] {
        const auto it = buttons_.find("titleBlock");
        return it == buttons_.end() || !it->second || it->second->isChecked();
    };
    p.showDrawingPanel = [this](bool on) { showDrawingPanel(on); };
    p.defaultRibbonTab = [this] {
        return ribbonTabForMode(mode_, ribbonElement(), study_ && !study_->study().empty(), motionOpen());
    };
    p.windows = separateWindows_;
    for (app_widgets::PanelFloat* f : {treeFloat_, propsFloat_, varsFloat_})
        if (f) p.floats.push_back(f);
    return p;
}

void MainWindow::cmdResetLayout() {
    const LayoutParts parts = layoutParts();
    const WindowLayoutState before = captureLayout(parts);
    for (app_widgets::PanelFloat* f : parts.floats) f->setFloating(false);
    applyLayout(parts, defaultLayout(parts));
    feedback_->done(text("ui.layout.resetDone"), [this, before] { applyLayout(layoutParts(), before); });
}

void MainWindow::setupPanelFloats() {
    treeFloat_ = app_widgets::createPanelFloat(tree_->treeWidget(), left_, "tree", text("ui.main.treeWindow"), this);
    propsFloat_ = app_widgets::createPanelFloat(props_, left_, "properties", text("ui.common.properties"), this);
    varsFloat_ = app_widgets::createPanelFloat(variables_->widget(), split_, "variables", text("ui.common.variables"), this);
    for (app_widgets::PanelFloat* f : {treeFloat_, propsFloat_, varsFloat_}) {
        f->onFloatingChanged(this, [this, f](bool on) {
            appSettings_->setRecord("layout/float/" + f->name(), on ? QStringLiteral("1") : QString());
            syncLeftHost();
        });
        f->window()->widget()->installEventFilter(this);
    }
}

void MainWindow::syncLeftHost() {
    if (!left_) return;
    bool any = false;
    for (int i = 0; i < left_->count(); ++i) {
        const QWidget* w = left_->widget(i);
        if ((w == tree_->treeWidget() || w == props_) && !w->isHidden()) any = true;
    }
    if (left_->isHidden() == any) left_->setVisible(any);
}

void MainWindow::restoreFloatingPanels(const std::vector<QRect>& screens, const QRect& primary) {
    for (app_widgets::PanelFloat* f : {treeFloat_, propsFloat_, varsFloat_}) {
        if (!f || appSettings_->record("layout/float/" + f->name()) != "1") continue;
        QWidget* window = f->window()->widget();
        if (const auto saved = parseWindowGeometry(appSettings_->windowGeometry(window->objectName()))) {
            SavedWindowGeometry normal = *saved;
            normal.maximized = false;
            const WindowPlacement p = restoredWindowPlacement(normal, screens, primary, window->minimumSize(), frameOf(window));
            f->setWindowRect(QRect(p.pos, p.size));
        }
        f->setFloating(true);
    }
}

}
