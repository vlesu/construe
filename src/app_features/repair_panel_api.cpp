// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/repair_panel_api.h"
#include "app_features/repair_panel.h"
#include "app_features/adapters.h"

#include <memory>
#include <utility>

namespace construe::app_features {

namespace {

class RepairPanelAdapter final : public detail::RepairPanelFwd<RepairPanel, app::RepairPanel> {
public:
    using detail::RepairPanelFwd<RepairPanel, app::RepairPanel>::RepairPanelFwd;
};

}

RepairPanel::~RepairPanel() = default;
RepairPanel* createRepairPanel(QWidget* parent) { return detail::adapt<RepairPanelAdapter>(new app::RepairPanel(parent)); }

void clearRepairPanel(RepairPanel& p) { static_cast<app::RepairPanel*>(p.commandPanel())->clear(); }

}
