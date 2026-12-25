// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_features/app_features_export.h"
#include "app_features/feature_panel_api.h"

class QWidget;

namespace construe::app {
class PanelModel;
}

namespace construe::app_features {

CONSTRUE_APP_FEATURES_API FeaturePanel* createThickenPanel(app::PanelModel& model, QWidget* parent = nullptr);
CONSTRUE_APP_FEATURES_API FeaturePanel* createSurfaceTrimPanel(app::PanelModel& model, QWidget* parent = nullptr);

}
