// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/properties_panel_api.h"
#include "app_features/properties_panel.h"
#include "app_features/adapters.h"

#include <memory>
#include <utility>

namespace construe::app_features {

namespace {

class PropertiesPanelAdapter final : public detail::PropertiesPanelFwd<PropertiesPanel, app::PropertiesPanel> {
public:
    using detail::PropertiesPanelFwd<PropertiesPanel, app::PropertiesPanel>::PropertiesPanelFwd;
};

}

PropertiesPanel::~PropertiesPanel() = default;
PropertiesPanel* createPropertiesPanel(app::PanelModel& model, QWidget* parent) { return detail::adapt<PropertiesPanelAdapter>(new app::PropertiesPanel(model, parent)); }

}
