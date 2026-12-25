// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_features/app_features_export.h"
#include "app_features/command_panel.h"
#include "app_widgets/expr_field_api.h"
#include "app_widgets/tolerance_editor_api.h"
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

namespace construe::app_widgets {
class ToleranceEditor;
}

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

class CONSTRUE_APP_FEATURES_API AnnotationPanel {
public:
    virtual ~AnnotationPanel();
    virtual app::CommandPanel* commandPanel() = 0;
    virtual void setFaceLabeler(std::function<QString (const std::string&)> f) = 0;
    virtual void start(const std::string& type, const std::optional<std::string>& editing, const Json& def, const std::vector<std::string>& letters, const QString& subject) = 0;
    virtual const std::string& type() const = 0;
    virtual const std::optional<std::string>& editing() const = 0;
    virtual bool hasSubject() const = 0;
    virtual bool restMode() const = 0;
    virtual void setFace(const std::string& face, const std::optional<std::array<double, 3>>& at = std::nullopt) = 0;
    virtual bool toggleMoreFace(const std::string& face) = 0;
    virtual bool takesFace() const = 0;
    virtual app_widgets::ToleranceEditor* toleranceEditor() const = 0;
    virtual std::optional<Json> definition(QString* error) const = 0;
    virtual void setStatus(const QString& error) = 0;
    virtual void setDrawingLocal(bool shown, bool checked, bool enabled) = 0;
    virtual bool drawingLocal() const = 0;
    virtual QMetaObject::Connection onAccepted(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onCancelled(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onChanged(QObject* receiver, std::function<void()> slot) = 0;
};

CONSTRUE_APP_FEATURES_API AnnotationPanel* createAnnotationPanel(QWidget* parent = nullptr);

}
