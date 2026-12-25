// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_assembly/mate_panel_api.h"
#include "app_assembly/mate_panel.h"
#include "app_assembly/adapters.h"

#include <memory>
#include <utility>

namespace construe::app_assembly {

namespace {

class MatePanelAdapter final : public detail::MatePanelFwd<MatePanel, app::MatePanel> {
public:
    using detail::MatePanelFwd<MatePanel, app::MatePanel>::MatePanelFwd;
};

}

MatePanel::~MatePanel() = default;
QString MatePanel::typeLabel(const std::string& type) { return app::MatePanel::typeLabel(type); }
MatePanel* createMatePanel(app::PanelModel& model, QWidget* parent) { return detail::adapt<MatePanelAdapter>(new app::MatePanel(model, parent)); }

}
