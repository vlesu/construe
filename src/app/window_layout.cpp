// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app/window_layout.h"

#include "app_widgets/panel_float_api.h"
#include "app_widgets/theme.h"

#include <QEvent>
#include <QHeaderView>
#include <QPointer>
#include <QLayout>
#include <QScreen>
#include <QSplitter>
#include <QTabWidget>
#include <QWidget>

#include <algorithm>
#include <cmath>

namespace construe::app {

std::vector<int> defaultWindowSplitSizes(int total, const std::array<bool, 4>& visible) {
    std::vector<int> want{LEFT_PANEL_W, 0, RIGHT_PANEL_W, RIGHT_PANEL_W};
    int others = 0;
    for (size_t i = 0; i < want.size(); ++i)
        if (i != 1 && visible[i]) others += want[i];
    want[1] = std::max(0, total - others);
    return want;
}

std::vector<int> defaultLeftSplitSizes(int total, bool propertiesVisible) {
    if (!propertiesVisible) return {std::max(0, total), 0};
    const int props = int(std::lround(total * PROPS_HEIGHT_FRACTION));
    return {std::max(0, total - props), std::max(0, props)};
}

QRect centeredRect(const QRect& ownerFrame, const QSize& size, const QRect& available) {
    QRect r(QPoint(0, 0), size);
    r.moveCenter(ownerFrame.center());
    if (available.isValid()) {
        if (r.right() > available.right()) r.moveRight(available.right());
        if (r.bottom() > available.bottom()) r.moveBottom(available.bottom());
        if (r.left() < available.left()) r.moveLeft(available.left());
        if (r.top() < available.top()) r.moveTop(available.top());
    }
    return r;
}

namespace {

QList<int> toList(const std::vector<int>& v) { return QList<int>(v.begin(), v.end()); }

int sumOfShown(const QSplitter* sp) {
    const QList<int> cur = sp->sizes();
    int total = 0;
    for (int i = 0; i < cur.size() && i < sp->count(); ++i)
        if (!sp->widget(i)->isHidden()) total += cur[i];
    return total;
}

QRect availableFor(const QWidget* owner) {
    const QScreen* screen = owner ? owner->screen() : nullptr;
    return screen ? screen->availableGeometry() : QRect();
}

}

int leftPanelMaxWidth(int windowWidth) {
    return std::max(LEFT_PANEL_MIN_W, int(windowWidth * LEFT_PANEL_MAX_FRACTION));
}

void limitLeftPanel(QSplitter* split, int windowWidth) {
    if (!split || split->count() < 2 || windowWidth <= 0) return;
    const int limit = leftPanelMaxWidth(windowWidth);
    QWidget* left = split->widget(0);
    if (left->maximumWidth() != limit) left->setMaximumWidth(limit);
    QList<int> sizes = split->sizes();
    if (sizes[0] <= limit) return;
    sizes[1] += sizes[0] - limit;
    sizes[0] = limit;
    split->setSizes(sizes);
}

namespace {

class LeftPanelLimit : public QObject {
public:
    LeftPanelLimit(QSplitter* split, QWidget* window) : QObject(split), split_(split), window_(window) {
        window->installEventFilter(this);
        connect(split, &QSplitter::splitterMoved, this, [this] { apply(); });
    }
    void apply() {
        if (split_ && window_) limitLeftPanel(split_, window_->width());
    }

protected:
    bool eventFilter(QObject* o, QEvent* e) override {
        if (o == window_ && e->type() == QEvent::Resize) apply();
        return false;
    }

private:
    QPointer<QSplitter> split_;
    QPointer<QWidget> window_;
};

}

void installLeftPanelLimit(QSplitter* split, QWidget* window) {
    if (!split || !window) return;
    (new LeftPanelLimit(split, window))->apply();
}

WindowLayoutState captureLayout(const LayoutParts& p) {
    WindowLayoutState s;
    for (const app_widgets::PanelFloat* f : p.floats) s.floats.push_back({f && f->isFloating(), f ? f->windowRect() : QRect()});
    if (p.split) s.split = p.split->sizes();
    if (p.left) s.left = p.left->sizes();
    if (p.variables) s.variablesShown = !p.variables->isHidden();
    if (p.drawingPanelShown) s.drawingPanelShown = p.drawingPanelShown();
    if (p.ribbon) s.ribbonTab = p.ribbon->currentIndex();
    if (p.specHeader)
        for (int c = 0; c < p.specHeader->count(); ++c)
            if (p.specHeader->sectionResizeMode(c) == QHeaderView::Interactive) s.specColumns.push_back({c, p.specHeader->sectionSize(c)});
    for (const SeparateWindow& w : p.windows) {
        SeparateWindowState ws;
        if (w.window) {
            ws.size = w.window->size();
            ws.pos = w.window->pos();
            ws.moved = w.window->testAttribute(Qt::WA_Moved);
        }
        for (const auto& [sp, sizes] : w.splitters) ws.splitters.push_back(sp ? sp->sizes() : sizes);
        s.windows.push_back(ws);
    }
    return s;
}

WindowLayoutState defaultLayout(const LayoutParts& p) {
    WindowLayoutState s;
    s.floats.assign(p.floats.size(), {false, QRect()});
    if (p.split && p.split->count() == 4) {
        std::array<bool, 4> visible{};
        for (int i = 0; i < 4; ++i) visible[size_t(i)] = !p.split->widget(i)->isHidden();
        if (p.variables && p.split->indexOf(p.variables) >= 0) visible[size_t(p.split->indexOf(p.variables))] = false;
        s.split = toList(defaultWindowSplitSizes(sumOfShown(p.split), visible));
    } else if (p.split) {
        s.split = p.split->sizes();
    }
    if (p.left) {
        const bool props = p.properties && !p.properties->isHidden();
        s.left = toList(defaultLeftSplitSizes(sumOfShown(p.left), props));
    }
    s.variablesShown = false;
    s.drawingPanelShown = true;
    s.ribbonTab = p.defaultRibbonTab ? p.defaultRibbonTab() : (p.ribbon ? p.ribbon->currentIndex() : 0);
    if (p.specHeader)
        for (int c = 0; c < p.specHeader->count(); ++c)
            if (p.specHeader->sectionResizeMode(c) == QHeaderView::Interactive) s.specColumns.push_back({c, p.specHeader->defaultSectionSize()});
    const QRect ownerFrame = p.owner ? p.owner->frameGeometry() : QRect();
    const QRect available = availableFor(p.owner);
    for (const SeparateWindow& w : p.windows) {
        SeparateWindowState ws;
        ws.size = w.defaultSize;
        QSize frame(0, 0);
        if (w.window && w.window->isVisible()) frame = w.window->frameGeometry().size() - w.window->geometry().size();
        ws.pos = centeredRect(ownerFrame, w.defaultSize + frame, available).topLeft();
        ws.moved = true;
        for (const auto& sp : w.splitters) ws.splitters.push_back(sp.second);
        s.windows.push_back(ws);
    }
    return s;
}

void applyLayout(const LayoutParts& p, const WindowLayoutState& s) {
    for (size_t i = 0; i < p.floats.size() && i < s.floats.size(); ++i) {
        app_widgets::PanelFloat* f = p.floats[i];
        if (!f) continue;
        const auto& [on, rect] = s.floats[i];
        if (!on) {
            f->setFloating(false);
            f->setWindowRect(rect);
        } else if (!f->isFloating()) {
            f->setWindowRect(rect);
            f->setFloating(true);
        } else if (rect.isValid()) {
            f->window()->widget()->resize(rect.size());
            f->window()->widget()->move(rect.topLeft());
            f->setWindowRect(rect);
        }
    }
    if (p.variables && p.variables->isHidden() == s.variablesShown) p.variables->setVisible(s.variablesShown);
    if (p.showDrawingPanel && p.drawingPanelShown && p.drawingPanelShown() != s.drawingPanelShown) p.showDrawingPanel(s.drawingPanelShown);
    if (p.ribbon && s.ribbonTab >= 0 && s.ribbonTab < p.ribbon->count() && p.ribbon->currentIndex() != s.ribbonTab) p.ribbon->setCurrentIndex(s.ribbonTab);
    if (p.split && s.split.size() == p.split->count()) {
        p.split->setSizes(s.split);
        if (p.owner) limitLeftPanel(p.split, p.owner->width());
    }
    if (p.left && s.left.size() == p.left->count()) p.left->setSizes(s.left);
    if (p.specHeader)
        for (const auto& [c, width] : s.specColumns)
            if (c < p.specHeader->count() && p.specHeader->sectionResizeMode(c) == QHeaderView::Interactive) p.specHeader->resizeSection(c, width);
    for (size_t i = 0; i < p.windows.size() && i < s.windows.size(); ++i) {
        const SeparateWindow& w = p.windows[i];
        const SeparateWindowState& ws = s.windows[i];
        if (!w.window) continue;
        if (ws.size.isValid()) w.window->resize(ws.size);
        if (ws.moved) w.window->move(ws.pos);
        else w.window->setAttribute(Qt::WA_Moved, false);
        if (w.window->layout()) w.window->layout()->activate();
        for (size_t k = 0; k < w.splitters.size() && k < ws.splitters.size(); ++k)
            if (w.splitters[k].first && ws.splitters[k].size() == w.splitters[k].first->count()) w.splitters[k].first->setSizes(ws.splitters[k]);
    }
}

}
