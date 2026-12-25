// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_sketch/sketch3d.h"
#include "app_view/view.h"

#include <QVector3D>

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace construe::app {

Sketch3dPlace sketch3dPlaceAt(const Sketch3dView& v, const View& view, const QPointF& s,
                              const std::function<std::optional<QVector3D>(const PickTarget&)>& vertexAt);

class Sketch3dTool : public ViewportTool {
public:
    struct Host {
        std::function<View*()> view;
        std::function<Sketch3dView()> sketch;
        std::function<std::optional<QVector3D>(const PickTarget&)> vertexAt;
        std::function<void(const Sketch3dPlace&)> placed;
        std::function<void()> finished;
    };
    Sketch3dTool(ViewportTool& base, Host host) : base_(base), host_(std::move(host)) {}

    const std::optional<Sketch3dPlace>& hovered() const { return hover_; }

    bool mousePress(QMouseEvent* e) override;
    bool mouseMove(QMouseEvent* e) override;
    bool mouseRelease(QMouseEvent* e) override;
    bool mouseDoubleClick(QMouseEvent* e) override;
    bool keyPress(QKeyEvent* e) override;
    void paint(QPainter& p) override;
    QString toolTipAt(const QPoint& p) const override { return base_.toolTipAt(p); }
    void leave() override;

private:
    ViewportTool& base_;
    Host host_;
    std::optional<Sketch3dPlace> hover_;
    bool pressed_ = false;
};

}
