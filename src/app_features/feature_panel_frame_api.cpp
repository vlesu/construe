// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/feature_panel_frame_api.h"
#include "app_features/feature_panel_frame.h"
#include "app_features/adapters.h"

#include <memory>
#include <utility>

namespace construe::app_features {

namespace {

class FramePanelAdapter final : public detail::FramePanelFwd<FramePanel, app::FramePanel> {
public:
    using detail::FramePanelFwd<FramePanel, app::FramePanel>::FramePanelFwd;
};

}

FramePanel::~FramePanel() = default;
FramePanel* createFramePanel(app::PanelModel& model, QWidget* parent) { return detail::adapt<FramePanelAdapter>(new app::FramePanel(model, parent)); }

}
