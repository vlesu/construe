// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/section_panel_api.h"
#include "app_features/section_panel.h"
#include "app_features/adapters.h"

#include <memory>
#include <utility>

namespace construe::app_features {

namespace {

class SectionPanelAdapter final : public detail::SectionPanelFwd<SectionPanel, app::SectionPanel> {
public:
    using detail::SectionPanelFwd<SectionPanel, app::SectionPanel>::SectionPanelFwd;
};

}

SectionPanel::~SectionPanel() = default;
SectionPanel* createSectionPanel(app::PanelModel& model, QWidget* parent) { return detail::adapt<SectionPanelAdapter>(new app::SectionPanel(model, parent)); }

}
