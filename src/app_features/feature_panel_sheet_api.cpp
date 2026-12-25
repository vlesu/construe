// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/feature_panel_sheet_api.h"
#include "app_features/feature_panel_sheet.h"
#include "app_features/adapters.h"

#include <memory>
#include <utility>

namespace construe::app_features {

namespace {

class SheetMetalPanelAdapter final : public detail::SheetMetalPanelFwd<SheetMetalPanel, app::SheetMetalPanel> {
public:
    using detail::SheetMetalPanelFwd<SheetMetalPanel, app::SheetMetalPanel>::SheetMetalPanelFwd;
};

class SheetWallPanelAdapter final : public detail::SheetWallPanelFwd<SheetWallPanel, app::SheetWallPanel> {
public:
    using detail::SheetWallPanelFwd<SheetWallPanel, app::SheetWallPanel>::SheetWallPanelFwd;
};

class SheetCornerPanelAdapter final : public detail::SheetCornerPanelFwd<SheetCornerPanel, app::SheetCornerPanel> {
public:
    using detail::SheetCornerPanelFwd<SheetCornerPanel, app::SheetCornerPanel>::SheetCornerPanelFwd;
};

class SheetFlangePanelAdapter final : public detail::SheetFlangePanelFwd<SheetFlangePanel, app::SheetFlangePanel> {
public:
    using detail::SheetFlangePanelFwd<SheetFlangePanel, app::SheetFlangePanel>::SheetFlangePanelFwd;
};

class SheetBendPanelAdapter final : public detail::SheetBendPanelFwd<SheetBendPanel, app::SheetBendPanel> {
public:
    using detail::SheetBendPanelFwd<SheetBendPanel, app::SheetBendPanel>::SheetBendPanelFwd;
};

class SheetFormPanelAdapter final : public detail::SheetFormPanelFwd<SheetFormPanel, app::SheetFormPanel> {
public:
    using detail::SheetFormPanelFwd<SheetFormPanel, app::SheetFormPanel>::SheetFormPanelFwd;
};

class SheetCutPanelAdapter final : public detail::SheetCutPanelFwd<SheetCutPanel, app::SheetCutPanel> {
public:
    using detail::SheetCutPanelFwd<SheetCutPanel, app::SheetCutPanel>::SheetCutPanelFwd;
};

}

SheetPanel::~SheetPanel() = default;

SheetMetalPanel::~SheetMetalPanel() = default;
SheetMetalPanel* createSheetMetalPanel(app::PanelModel& model, QWidget* parent) { return detail::adapt<SheetMetalPanelAdapter>(new app::SheetMetalPanel(model, parent)); }

SheetWallPanel::~SheetWallPanel() = default;
SheetWallPanel* createSheetWallPanel(app::PanelModel& model, QWidget* parent) { return detail::adapt<SheetWallPanelAdapter>(new app::SheetWallPanel(model, parent)); }

SheetCornerPanel::~SheetCornerPanel() = default;
SheetCornerPanel* createSheetCornerPanel(app::PanelModel& model, QWidget* parent) { return detail::adapt<SheetCornerPanelAdapter>(new app::SheetCornerPanel(model, parent)); }

SheetFlangePanel::~SheetFlangePanel() = default;
SheetFlangePanel* createSheetFlangePanel(app::PanelModel& model, QWidget* parent) { return detail::adapt<SheetFlangePanelAdapter>(new app::SheetFlangePanel(model, parent)); }

SheetBendPanel::~SheetBendPanel() = default;
SheetBendPanel* createSheetBendPanel(app::PanelModel& model, QWidget* parent) { return detail::adapt<SheetBendPanelAdapter>(new app::SheetBendPanel(model, parent)); }

SheetFormPanel::~SheetFormPanel() = default;
SheetFormPanel* createSheetFormPanel(app::PanelModel& model, QWidget* parent) { return detail::adapt<SheetFormPanelAdapter>(new app::SheetFormPanel(model, parent)); }

SheetCutPanel::~SheetCutPanel() = default;
SheetCutPanel* createSheetCutPanel(app::PanelModel& model, QWidget* parent) { return detail::adapt<SheetCutPanelAdapter>(new app::SheetCutPanel(model, parent)); }

}
