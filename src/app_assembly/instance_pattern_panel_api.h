// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_assembly/app_assembly_export.h"
#include "app_features/command_panel.h"
#include "app_widgets/expr_field_api.h"
#include "app_widgets/selection_field_widget_api.h"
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

enum class InstancePatternField { Source, Ref };

}

namespace construe::app_assembly {

class CONSTRUE_APP_ASSEMBLY_API InstancePatternPanel {
public:
    virtual ~InstancePatternPanel();
    virtual app::CommandPanel* commandPanel() = 0;
    virtual void start(const std::optional<std::string>& editing, const Json& def) = 0;
    virtual const std::optional<std::string>& editing() const = 0;
    virtual app::InstancePatternField activeField() const = 0;
    virtual void setSource(const std::string& instance) = 0;
    virtual void setRef(const std::string& ref) = 0;
    virtual const std::string& source() const = 0;
    virtual const std::string& ref() const = 0;
    virtual Json definition() const = 0;
    virtual bool ready() const = 0;
    virtual void setLabeler(std::function<QString (const std::string&)> f) = 0;
    virtual void setFeatureLister(std::function<std::vector<std::pair<std::string, QString>> (const std::string&)> f) = 0;
    virtual void setSketchLister(std::function<std::vector<std::pair<std::string, QString>> ()> f) = 0;
    virtual QMetaObject::Connection onAccepted(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onCancelled(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onChanged(QObject* receiver, std::function<void()> slot) = 0;
};

CONSTRUE_APP_ASSEMBLY_API InstancePatternPanel* createInstancePatternPanel(app::PanelModel& model, QWidget* parent = nullptr);

CONSTRUE_APP_ASSEMBLY_API void setInstancePatternActiveField(InstancePatternPanel& p, app::InstancePatternField f);

}
