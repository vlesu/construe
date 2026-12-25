// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/measure_panel_api.h"
#include "app_features/measure_panel.h"
#include "app_features/adapters.h"

#include <memory>
#include <utility>

namespace construe::app_features {

namespace {

class MeasurePanelAdapter final : public detail::MeasurePanelFwd<MeasurePanel, app::MeasurePanel> {
public:
    using detail::MeasurePanelFwd<MeasurePanel, app::MeasurePanel>::MeasurePanelFwd;
    const app::MeasurePanel& impl() const { return *this->impl_; }
};

class SheetMeasurePanelAdapter final : public detail::SheetMeasurePanelFwd<SheetMeasurePanel, app::SheetMeasurePanel> {
public:
    using detail::SheetMeasurePanelFwd<SheetMeasurePanel, app::SheetMeasurePanel>::SheetMeasurePanelFwd;
};

}

MeasurePanel::~MeasurePanel() = default;
MeasurePanel* createMeasurePanel(app::PanelModel& model, app::View* view) { return detail::adapt<MeasurePanelAdapter>(new app::MeasurePanel(model, view)); }

std::optional<std::array<Point3, 2>> measurePanelArrowSpan(const MeasurePanel& p) {
    const auto* a = dynamic_cast<const MeasurePanelAdapter*>(&p);
    return a ? a->impl().arrowSpan() : std::nullopt;
}

SheetMeasurePanel::~SheetMeasurePanel() = default;
SheetMeasurePanel* createSheetMeasurePanel(app::PanelModel& model, QWidget* view) { return detail::adapt<SheetMeasurePanelAdapter>(new app::SheetMeasurePanel(model, view)); }

}
