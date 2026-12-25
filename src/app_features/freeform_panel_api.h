// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_features/app_features_export.h"
#include "app_features/command_panel.h"
#include "app_features/feature_panel_api.h"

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

namespace construe::api {
class Session;
}

namespace construe::app {

class PanelModel;
class ChoiceBox;
class CommandPanel;
class DeleteSource;
class Session;
class ViewportTool;

struct FreeformBindingRow {
    std::string id;
    QString text;
    bool lost = false;
};

struct FreeformSidePick {
    std::string side;
    double u = 0, v = 0;
};

CONSTRUE_APP_FEATURES_API std::vector<FreeformBindingRow> freeformBindingRows(const api::Session& s, const std::string& form);

}

namespace construe::app_features {

class CONSTRUE_APP_FEATURES_API FreeformPanel : public FeaturePanel {
public:
    virtual ~FreeformPanel();
};

CONSTRUE_APP_FEATURES_API FreeformPanel* createFreeformPanel(app::PanelModel& model, QWidget* parent = nullptr);

class CONSTRUE_APP_FEATURES_API FreeformEditPanel {
public:
    virtual ~FreeformEditPanel();
    virtual app::CommandPanel* commandPanel() = 0;
    virtual const std::string& feature() const = 0;
    virtual void setNodes(std::vector<std::string> nodes) = 0;
    virtual const std::vector<std::string>& nodes() const = 0;
    virtual void setSide(std::optional<app::FreeformSidePick> side, const app::PickTarget& face = {}) = 0;
    virtual const std::optional<app::FreeformSidePick>& side() const = 0;
    virtual void setTarget(std::optional<Json> target, const app::PickTarget& t = {}, const QString& caption = {}) = 0;
    virtual const std::optional<Json>& target() const = 0;
    virtual void setBindings(const std::vector<app::FreeformBindingRow>& rows) = 0;
    virtual void selectBinding(const std::string& id) = 0;
    virtual std::optional<std::string> selectedBinding() const = 0;
    virtual QString kind() const = 0;
    virtual bool fold() const = 0;
    virtual std::optional<double> depthMm() const = 0;
    virtual bool canBind() const = 0;
    virtual QMetaObject::Connection onDoneRequested(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onAddCellRequested(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onRemoveCellRequested(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onCreaseRequested(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onBindRequested(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onReassignRequested(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onUnbindRequested(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onSelectionChanged(QObject* receiver, std::function<void()> slot) = 0;
};

CONSTRUE_APP_FEATURES_API FreeformEditPanel* createFreeformEditPanel(const api::Session& session, QWidget* parent = nullptr);

CONSTRUE_APP_FEATURES_API void openFreeformEditPanel(FreeformEditPanel& p, const std::string& feature, const QString& name);
CONSTRUE_APP_FEATURES_API void clearFreeformEditPanel(FreeformEditPanel& p);

}
