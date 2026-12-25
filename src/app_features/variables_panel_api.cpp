// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/variables_panel_api.h"
#include "app_features/variables_panel.h"
#include "app_features/adapters.h"

#include <memory>
#include <utility>

namespace construe::app_features {

namespace {

class VariablesPanelAdapter final : public detail::VariablesPanelFwd<VariablesPanel, app::VariablesPanel> {
public:
    using detail::VariablesPanelFwd<VariablesPanel, app::VariablesPanel>::VariablesPanelFwd;
};

}

VariablesPanel::~VariablesPanel() = default;
VariablesPanel* createVariablesPanel(app::PanelModel& model, QWidget* parent) { return detail::adapt<VariablesPanelAdapter>(new app::VariablesPanel(model, parent)); }

int variablesRowOf(const VariablesPanel& p, const QString& name) {
    return static_cast<const app::VariablesPanel*>(const_cast<VariablesPanel&>(p).widget())->rowOf(name);
}

}
