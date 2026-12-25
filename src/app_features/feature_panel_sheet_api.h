// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_features/app_features_export.h"
#include "app_widgets/messages.h"
#include "app_features/feature_panel_api.h"
#include "app_features/length_manipulator.h"

#include <QMetaObject>
#include <QObject>
#include <QString>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

class QDialog;
class QSpinBox;
class QTreeWidget;
class QVBoxLayout;
class QWidget;

namespace construe::api {
class Session;
}

namespace construe::app {

class PanelModel;
class CommandPanel;
class DeleteSource;
class ViewportTool;
}

namespace construe::app_features {

class CONSTRUE_APP_FEATURES_API SheetPanel : public FeaturePanel {
public:
    virtual ~SheetPanel();
};

class CONSTRUE_APP_FEATURES_API SheetMetalPanel : public SheetPanel {
public:
    virtual ~SheetMetalPanel();
};

CONSTRUE_APP_FEATURES_API SheetMetalPanel* createSheetMetalPanel(app::PanelModel& model, QWidget* parent = nullptr);

class CONSTRUE_APP_FEATURES_API SheetWallPanel : public SheetPanel {
public:
    virtual ~SheetWallPanel();
};

CONSTRUE_APP_FEATURES_API SheetWallPanel* createSheetWallPanel(app::PanelModel& model, QWidget* parent = nullptr);

class CONSTRUE_APP_FEATURES_API SheetCornerPanel : public SheetPanel {
public:
    virtual ~SheetCornerPanel();
    virtual void setFaces(const std::vector<std::string>& faces) = 0;
    virtual const std::vector<std::string>& faces() const = 0;
};

CONSTRUE_APP_FEATURES_API SheetCornerPanel* createSheetCornerPanel(app::PanelModel& model, QWidget* parent = nullptr);

class CONSTRUE_APP_FEATURES_API SheetFlangePanel : public SheetPanel {
public:
    virtual ~SheetFlangePanel();
    virtual app::LengthManipulatorSource* manipulator() = 0;
    virtual void setEdges(const std::vector<std::string>& edges) = 0;
    virtual const std::vector<std::string>& edges() const = 0;
    virtual void setHemMode(bool on) = 0;
    virtual bool hemMode() const = 0;
};

CONSTRUE_APP_FEATURES_API SheetFlangePanel* createSheetFlangePanel(app::PanelModel& model, QWidget* parent = nullptr);

class CONSTRUE_APP_FEATURES_API SheetBendPanel : public SheetPanel {
public:
    virtual ~SheetBendPanel();
    virtual void setJogMode(bool on) = 0;
    virtual bool jogMode() const = 0;
};

CONSTRUE_APP_FEATURES_API SheetBendPanel* createSheetBendPanel(app::PanelModel& model, QWidget* parent = nullptr);

class CONSTRUE_APP_FEATURES_API SheetFormPanel : public SheetPanel {
public:
    virtual ~SheetFormPanel();
};

CONSTRUE_APP_FEATURES_API SheetFormPanel* createSheetFormPanel(app::PanelModel& model, QWidget* parent = nullptr);

class CONSTRUE_APP_FEATURES_API SheetCutPanel : public SheetPanel {
public:
    virtual ~SheetCutPanel();
};

CONSTRUE_APP_FEATURES_API SheetCutPanel* createSheetCutPanel(app::PanelModel& model, QWidget* parent = nullptr);

}
