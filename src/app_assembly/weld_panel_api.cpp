// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_assembly/weld_panel_api.h"
#include "app_assembly/weld_panel.h"
#include "app_assembly/adapters.h"

#include <memory>
#include <utility>

namespace construe::app_assembly {

namespace {

class WeldPanelAdapter final : public detail::WeldPanelFwd<WeldPanel, app::WeldPanel>, public WeldFacePoints {
public:
    using detail::WeldPanelFwd<WeldPanel, app::WeldPanel>::WeldPanelFwd;
    void addFacePoint(const std::string& face, double u, double v) override { impl_->addFacePoint(face, u, v); }
    void removeFacePoint(size_t i) override { impl_->removeFacePoint(i); }
    void setFacePointAt(size_t i, double u, double v) override { impl_->setFacePointAt(i, u, v); }
    const std::vector<Json>& facePoints() const override { return impl_->facePoints(); }
};

}

WeldPanel::~WeldPanel() = default;
WeldFacePoints::~WeldFacePoints() = default;
WeldFacePoints* weldFacePoints(WeldPanel* panel) { return dynamic_cast<WeldFacePoints*>(panel); }
WeldPanel* createWeldPanel(app::PanelModel& model, QWidget* parent) { return detail::adapt<WeldPanelAdapter>(new app::WeldPanel(model, parent)); }

}
