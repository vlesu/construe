// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/freeform_tool_api.h"
#include "app_features/freeform_tool.h"
#include "app_features/adapters.h"

#include <memory>
#include <utility>

namespace construe::app_features {

namespace {

class FreeformToolAdapter final : public detail::FreeformToolFwd<FreeformTool, app::FreeformTool> {
public:
    using detail::FreeformToolFwd<FreeformTool, app::FreeformTool>::FreeformToolFwd;
};

}

FreeformTool::~FreeformTool() = default;
std::unique_ptr<FreeformTool> createFreeformTool(app::ViewportTool& base, app::FreeformToolHost host) {
    return std::make_unique<FreeformToolAdapter>(std::make_unique<app::FreeformTool>(base, host));
}

QVector3D freeformScreenParallelMove(const app::Camera& camera, const QVector3D& node0, const QPointF& press, const QPointF& at) {
    return app::screenParallelMove(camera, node0, press, at);
}

}
