// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_features/app_features_export.h"
#include "app_view/view.h"

#include <QMetaObject>
#include <QObject>
#include <QPointF>
#include <QString>
#include <QVector3D>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

class QDialog;
class QTreeWidget;
class QWidget;

namespace construe::api {
class Session;
}

namespace construe::app {

class PanelModel;
class CommandPanel;
class DeleteSource;
class ViewportTool;

struct FreeformToolHost {
    std::function<View*()> view;
    std::function<void(const std::string& node, bool add)> nodeClicked;
    std::function<void(const std::string& node, const QVector3D& at)> dragged;
    std::function<void(const std::string& node, const QVector3D& at)> released;
    std::function<void()> cancelled;
};
struct FreeformCageView {
    std::map<std::string, QVector3D> nodes;
    std::map<std::string, std::string> sampleOf;
    struct Edge {
        std::string a, b;
        bool sharp = false;
    };
    std::vector<Edge> edges;
    std::vector<std::array<std::string, 4>> problemSides;
    bool mirrored(const std::string& n) const { return sampleOf.count(n) > 0; }
};

}

namespace construe::app_features {

class CONSTRUE_APP_FEATURES_API FreeformTool {
public:
    virtual ~FreeformTool();
    virtual app::ViewportTool* tool() = 0;
    virtual void setCage(app::FreeformCageView cage) = 0;
    virtual const app::FreeformCageView& cage() const = 0;
    virtual void setShownPositions(std::map<std::string, QVector3D> moved) = 0;
    virtual void setSelectedNodes(std::vector<std::string> nodes) = 0;
    virtual const std::vector<std::string>& selectedNodes() const = 0;
    virtual bool dragging() const = 0;
    virtual bool armed() const = 0;
    virtual void cancel() = 0;
    virtual bool mousePress(QMouseEvent* e) = 0;
    virtual bool mouseMove(QMouseEvent* e) = 0;
    virtual bool mouseRelease(QMouseEvent* e) = 0;
    virtual bool mouseDoubleClick(QMouseEvent* e) = 0;
    virtual bool keyPress(QKeyEvent* e) = 0;
    virtual void paint(QPainter& p) = 0;
    virtual QString toolTipAt(const QPoint& p) const = 0;
    virtual void leave() = 0;
};

CONSTRUE_APP_FEATURES_API std::unique_ptr<FreeformTool> createFreeformTool(app::ViewportTool& base, app::FreeformToolHost host);

CONSTRUE_APP_FEATURES_API QVector3D freeformScreenParallelMove(const app::Camera& camera, const QVector3D& node0, const QPointF& press,
                                                               const QPointF& at);

}
