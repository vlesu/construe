// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/pmi_panel_api.h"
#include "app_features/pmi_panel.h"
#include "app_features/adapters.h"

#include <memory>
#include <utility>

namespace construe::app_features {

namespace {

class AnnotationPanelAdapter final : public detail::AnnotationPanelFwd<AnnotationPanel, app::AnnotationPanel> {
public:
    using detail::AnnotationPanelFwd<AnnotationPanel, app::AnnotationPanel>::AnnotationPanelFwd;
};

}

AnnotationPanel::~AnnotationPanel() = default;
AnnotationPanel* createAnnotationPanel(QWidget* parent) { return detail::adapt<AnnotationPanelAdapter>(new app::AnnotationPanel(parent)); }

}
