// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/freeform_panel_api.h"
#include "app_features/freeform_panel.h"
#include "app_features/adapters.h"

#include <memory>
#include <utility>

namespace construe::app_features {

namespace {

class FreeformPanelAdapter final : public detail::FreeformPanelFwd<FreeformPanel, app::FreeformPanel> {
public:
    using detail::FreeformPanelFwd<FreeformPanel, app::FreeformPanel>::FreeformPanelFwd;
};

class FreeformEditPanelAdapter final : public detail::FreeformEditPanelFwd<FreeformEditPanel, app::FreeformEditPanel> {
public:
    using detail::FreeformEditPanelFwd<FreeformEditPanel, app::FreeformEditPanel>::FreeformEditPanelFwd;
};

}

FreeformPanel::~FreeformPanel() = default;
FreeformPanel* createFreeformPanel(app::PanelModel& model, QWidget* parent) { return detail::adapt<FreeformPanelAdapter>(new app::FreeformPanel(model, parent)); }

FreeformEditPanel::~FreeformEditPanel() = default;
FreeformEditPanel* createFreeformEditPanel(const api::Session& session, QWidget* parent) { return detail::adapt<FreeformEditPanelAdapter>(new app::FreeformEditPanel(session, parent)); }

void openFreeformEditPanel(FreeformEditPanel& p, const std::string& feature, const QString& name) {
    static_cast<app::FreeformEditPanel*>(p.commandPanel())->open(feature, name);
}
void clearFreeformEditPanel(FreeformEditPanel& p) { static_cast<app::FreeformEditPanel*>(p.commandPanel())->clear(); }

}
