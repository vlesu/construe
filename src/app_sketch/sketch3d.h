// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_sketch/app_sketch_export.h"
#include "app_view/view.h"

#include <QVector3D>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace construe::app {

struct Sketch3dPlace {
    enum class Kind { Point, Vertex, Origin, Axis, Free } kind = Kind::Free;
    QVector3D at;
    std::string ref;
    int axis = -1;
};

struct Sketch3dView {
    std::map<std::string, QVector3D> points;
    std::vector<std::vector<QVector3D>> curves;
    std::optional<std::string> anchor;
};

}

namespace construe::app_sketch {

class CONSTRUE_APP_SKETCH_API Sketch3dTool {
public:
    struct Host {
        std::function<app::View*()> view;
        std::function<app::Sketch3dView()> sketch;
        std::function<std::optional<QVector3D>(const app::PickTarget&)> vertexAt;
        std::function<void(const app::Sketch3dPlace&)> placed;
        std::function<void()> finished;
    };
    virtual ~Sketch3dTool();
    virtual app::ViewportTool* viewTool() = 0;
    virtual const std::optional<app::Sketch3dPlace>& hovered() const = 0;
};

CONSTRUE_APP_SKETCH_API std::unique_ptr<Sketch3dTool> createSketch3dTool(app::ViewportTool& base, Sketch3dTool::Host host);

}
