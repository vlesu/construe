// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_assembly/instance_pattern_panel_api.h"
#include "app_assembly/instance_pattern_panel.h"
#include "app_assembly/adapters.h"

#include <memory>
#include <utility>

namespace construe::app_assembly {

namespace {

class InstancePatternPanelAdapter final : public detail::InstancePatternPanelFwd<InstancePatternPanel, app::InstancePatternPanel> {
public:
    using detail::InstancePatternPanelFwd<InstancePatternPanel, app::InstancePatternPanel>::InstancePatternPanelFwd;
};

}

InstancePatternPanel::~InstancePatternPanel() = default;
InstancePatternPanel* createInstancePatternPanel(app::PanelModel& model, QWidget* parent) { return detail::adapt<InstancePatternPanelAdapter>(new app::InstancePatternPanel(model, parent)); }

void setInstancePatternActiveField(InstancePatternPanel& p, app::InstancePatternField f) {
    static_cast<app::InstancePatternPanel*>(p.commandPanel())->setActiveField(f);
}

}
