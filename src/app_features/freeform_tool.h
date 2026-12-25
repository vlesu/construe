// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_features/freeform_tool_api.h"
#include "app_view/view.h"

#include <QVector3D>

#include <array>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace construe::app {

std::optional<std::string> cageNodeAt(const FreeformCageView& cage, const Camera& camera, const QPointF& s);

QVector3D screenParallelMove(const Camera& camera, const QVector3D& node0, const QPointF& press, const QPointF& at);

class FreeformTool : public ViewportTool {
public:
    using Host = FreeformToolHost;
    FreeformTool(ViewportTool& base, Host host) : base_(base), host_(std::move(host)) {}

    void setCage(FreeformCageView cage);
    const FreeformCageView& cage() const { return cage_; }
    void setShownPositions(std::map<std::string, QVector3D> moved);
    void setSelectedNodes(std::vector<std::string> nodes);
    const std::vector<std::string>& selectedNodes() const { return selected_; }
    bool dragging() const { return dragging_; }
    bool armed() const { return !node_.empty(); }
    void cancel();

    bool mousePress(QMouseEvent* e) override;
    bool mouseMove(QMouseEvent* e) override;
    bool mouseRelease(QMouseEvent* e) override;
    bool mouseDoubleClick(QMouseEvent* e) override { return base_.mouseDoubleClick(e); }
    bool keyPress(QKeyEvent* e) override;
    void paint(QPainter& p) override;
    QString toolTipAt(const QPoint& p) const override { return base_.toolTipAt(p); }
    void leave() override { base_.leave(); }

private:
    QVector3D shown(const std::string& n) const;
    ViewportTool& base_;
    Host host_;
    FreeformCageView cage_;
    std::map<std::string, QVector3D> moved_;
    std::vector<std::string> selected_;
    std::string node_;
    QPointF press_;
    QVector3D node0_;
    bool dragging_ = false;
    bool swallowRelease_ = false;
};

}
