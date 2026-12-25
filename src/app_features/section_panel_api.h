// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_features/app_features_export.h"
#include "app_widgets/check_list.h"
#include "app_widgets/choice_box.h"
#include "app_features/command_panel.h"
#include "app_widgets/expr_field_api.h"
#include "app_widgets/selection_field_api.h"
#include "app_features/length_manipulator.h"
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
class SelectionField;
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

class CONSTRUE_APP_FEATURES_API SectionPanel {
public:
    virtual ~SectionPanel();
    virtual app::CommandPanel* commandPanel() = 0;
    virtual app::LengthManipulatorSource* manipulator() = 0;
    virtual void start(const std::optional<std::string>& editing, const Json& def) = 0;
    virtual const std::optional<std::string>& editing() const = 0;
    virtual Json definition() const = 0;
    virtual const std::vector<Json>& aux() const = 0;
    virtual Json previewDefinition() const = 0;
    virtual bool planeKind() const = 0;
    virtual void setPlane(const Json& ref) = 0;
    virtual app_widgets::SelectionField& planeSelection() = 0;
    virtual bool setActive() const = 0;
    virtual bool pickPlane(const app::PickTarget& t) = 0;
    virtual void selectionChanged() = 0;
    virtual void setStatus(const QString& error) = 0;
    virtual QMetaObject::Connection onAccepted(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onCancelled(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onChanged(QObject* receiver, std::function<void()> slot) = 0;
};

CONSTRUE_APP_FEATURES_API SectionPanel* createSectionPanel(app::PanelModel& model, QWidget* parent = nullptr);

}
