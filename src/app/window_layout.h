// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include <QList>
#include <QPoint>
#include <QPointer>
#include <QRect>
#include <QSize>

#include <array>
#include <functional>
#include <vector>

class QHeaderView;
class QSplitter;
class QTabWidget;
class QWidget;

namespace construe::app_widgets {
class PanelFloat;
}

namespace construe::app {

std::vector<int> defaultWindowSplitSizes(int total, const std::array<bool, 4>& visible);

int leftPanelMaxWidth(int windowWidth);

void limitLeftPanel(QSplitter* split, int windowWidth);

void installLeftPanelLimit(QSplitter* split, QWidget* window);

std::vector<int> defaultLeftSplitSizes(int total, bool propertiesVisible);

QRect centeredRect(const QRect& ownerFrame, const QSize& size, const QRect& available);

struct SeparateWindow {
    QPointer<QWidget> window;
    QSize defaultSize;
    std::vector<std::pair<QPointer<QSplitter>, QList<int>>> splitters;
};

struct SeparateWindowState {
    QSize size;
    QPoint pos;
    bool moved = false;
    std::vector<QList<int>> splitters;
};

struct WindowLayoutState {
    QList<int> split;
    QList<int> left;
    bool variablesShown = false;
    bool drawingPanelShown = true;
    int ribbonTab = 0;
    std::vector<std::pair<int, int>> specColumns;
    std::vector<SeparateWindowState> windows;
    std::vector<std::pair<bool, QRect>> floats;
};

struct LayoutParts {
    QWidget* owner = nullptr;
    QSplitter* split = nullptr;
    QSplitter* left = nullptr;
    QWidget* properties = nullptr;
    QWidget* variables = nullptr;
    QTabWidget* ribbon = nullptr;
    QHeaderView* specHeader = nullptr;
    std::function<bool()> drawingPanelShown;
    std::function<void(bool)> showDrawingPanel;
    std::function<int()> defaultRibbonTab;
    std::vector<SeparateWindow> windows;
    std::vector<app_widgets::PanelFloat*> floats;
};

WindowLayoutState captureLayout(const LayoutParts& p);
WindowLayoutState defaultLayout(const LayoutParts& p);
void applyLayout(const LayoutParts& p, const WindowLayoutState& s);

}
