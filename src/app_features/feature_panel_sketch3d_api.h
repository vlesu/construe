// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_features/app_features_export.h"
#include "app_sketch/sketch3d.h"
#include "app_features/feature_panel_api.h"
#include "sketch/result.h"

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
class QListWidget;
class QPushButton;
class QTreeWidget;
class QWidget;

namespace construe::api {
class Session;
}

namespace construe::app {

class PanelModel;
class ChoiceBox;
class CommandPanel;
class DeleteSource;
class ViewportTool;
}

namespace construe::app_features {

class CONSTRUE_APP_FEATURES_API Sketch3dPanel : public FeaturePanel {
public:
    virtual ~Sketch3dPanel();
    virtual void place(const app::Sketch3dPlace& p) = 0;
    virtual void finishChain() = 0;
    virtual bool chainActive() const = 0;
    virtual void previewSolved(sketch::SketchStatus status, int dof, const std::map<std::string, Point3>& points) = 0;
    virtual std::string tool() const = 0;
    virtual void setTool(const std::string& t) = 0;
    virtual bool apply(const std::string& command) = 0;
    virtual QListWidget* items() const = 0;
    virtual const Json& entities() const = 0;
    virtual const Json& constraints() const = 0;
};

CONSTRUE_APP_FEATURES_API Sketch3dPanel* createSketch3dPanel(app::PanelModel& model, QWidget* parent = nullptr);

CONSTRUE_APP_FEATURES_API app::Sketch3dView sketch3dPanelView(Sketch3dPanel& p);

}
