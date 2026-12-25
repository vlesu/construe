// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_assembly/app_assembly_export.h"
#include "app_features/command_panel.h"
#include "app_widgets/expr_field_api.h"
#include "app_widgets/selection_field_widget_api.h"
#include "app_widgets/selection_items_api.h"
#include "base_json/json.h"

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
class QTreeWidget;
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

namespace construe::app_assembly {

class CONSTRUE_APP_ASSEMBLY_API WeldPanel {
public:
    virtual ~WeldPanel();
    virtual app::CommandPanel* commandPanel() = 0;
    virtual void start(const std::optional<std::string>& editing, const Json& weld) = 0;
    virtual const std::optional<std::string>& editing() const = 0;
    virtual void startFrame(const std::string& frame, int nodes) = 0;
    virtual const std::optional<std::string>& frame() const = 0;
    virtual void toggleFrameNode(size_t node) = 0;
    virtual const std::vector<size_t>& frameNodes() const = 0;
    virtual void toggleFace(const std::string& ref) = 0;
    virtual void toggleEdge(const std::string& ref) = 0;
    virtual void togglePoint(const std::string& ref) = 0;
    virtual const std::vector<std::string>& faces() const = 0;
    virtual const std::vector<std::string>& edges() const = 0;
    virtual const std::vector<std::string>& points() const = 0;
    virtual bool spot() const = 0;
    virtual bool ready() const = 0;
    virtual Json definition() const = 0;
    virtual void setRefLabeler(std::function<QString (const std::string&)> f) = 0;
    virtual void retranslate() = 0;
    virtual QMetaObject::Connection onAccepted(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onCancelled(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onChanged(QObject* receiver, std::function<void()> slot) = 0;
};

class CONSTRUE_APP_ASSEMBLY_API WeldFacePoints {
public:
    virtual ~WeldFacePoints();
    virtual void addFacePoint(const std::string& face, double u, double v) = 0;
    virtual void removeFacePoint(size_t i) = 0;
    virtual void setFacePointAt(size_t i, double u, double v) = 0;
    virtual const std::vector<Json>& facePoints() const = 0;
};
CONSTRUE_APP_ASSEMBLY_API WeldFacePoints* weldFacePoints(WeldPanel* panel);

CONSTRUE_APP_ASSEMBLY_API WeldPanel* createWeldPanel(app::PanelModel& model, QWidget* parent = nullptr);

}
