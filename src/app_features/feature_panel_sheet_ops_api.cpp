// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/feature_panel_sheet_ops_api.h"
#include "app_features/feature_panel_sheet_ops.h"
#include "app_features/adapters.h"

namespace construe::app_features {

namespace {

class SheetOpPanelAdapter final : public detail::FeaturePanelFwd<FeaturePanel, app::SheetOpPanel> {
public:
    using detail::FeaturePanelFwd<FeaturePanel, app::SheetOpPanel>::FeaturePanelFwd;
};

}

FeaturePanel* createThickenPanel(app::PanelModel& model, QWidget* parent) {
    return detail::adapt<SheetOpPanelAdapter>(new app::SheetOpPanel(model, app::SheetOpPanel::Mode::Thicken, parent));
}

FeaturePanel* createSurfaceTrimPanel(app::PanelModel& model, QWidget* parent) {
    return detail::adapt<SheetOpPanelAdapter>(new app::SheetOpPanel(model, app::SheetOpPanel::Mode::Trim, parent));
}

}
