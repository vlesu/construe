// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/feature_panel_sketch3d_api.h"
#include "app_features/feature_panel_sketch3d.h"
#include "app_features/adapters.h"

#include <memory>
#include <utility>

namespace construe::app_features {

namespace {

class Sketch3dPanelAdapter final : public detail::Sketch3dPanelFwd<Sketch3dPanel, app::Sketch3dPanel> {
public:
    using detail::Sketch3dPanelFwd<Sketch3dPanel, app::Sketch3dPanel>::Sketch3dPanelFwd;
};

}

Sketch3dPanel::~Sketch3dPanel() = default;
Sketch3dPanel* createSketch3dPanel(app::PanelModel& model, QWidget* parent) { return detail::adapt<Sketch3dPanelAdapter>(new app::Sketch3dPanel(model, parent)); }

app::Sketch3dView sketch3dPanelView(Sketch3dPanel& p) { return static_cast<app::Sketch3dPanel*>(p.commandPanel())->view(); }

}
