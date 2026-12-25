// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_features/app_features_export.h"
#include "base_error/error.h"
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

namespace construe::api {
class Session;
}

namespace construe::app {

class PanelModel;
class AppearanceBlock;
class CommandPanel;
class DeleteSource;
class Session;
class ViewportTool;
struct MaterialChoice {
    std::vector<std::pair<std::string, std::string>> items;
    int current = 0;
};

struct MaterialTexts {
    std::function<std::string(const std::string&)> text, standard;
};

CONSTRUE_APP_FEATURES_API MaterialTexts materialTexts(const api::Session& s);

CONSTRUE_APP_FEATURES_API MaterialChoice materialChoice(const Json& library, const std::optional<Json>& material, const MaterialTexts& tr = {});

CONSTRUE_APP_FEATURES_API std::string materialTooltip(const Json& record, const MaterialTexts& tr = {});

}

namespace construe::app_features {

class CONSTRUE_APP_FEATURES_API PropertiesPanel {
public:
    virtual ~PropertiesPanel();
    virtual QWidget* widget() = 0;
    virtual void refresh() = 0;
    virtual void setFace(const std::string& face) = 0;
    virtual void setInstance(const std::string& instance) = 0;
    virtual const std::string& instance() const = 0;
    virtual QMetaObject::Connection onAccepted(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onMessage(QObject* receiver, std::function<void(const QString&, bool)> slot) = 0;
    virtual QMetaObject::Connection onCommandFailed(QObject* receiver, std::function<void(const construe::Error&, const QString&)> slot) = 0;
    virtual QMetaObject::Connection onOpenInstance(QObject* receiver, std::function<void(const QString&)> slot) = 0;
    virtual QMetaObject::Connection onShowStudy(QObject* receiver, std::function<void(const QString&)> slot) = 0;
};

CONSTRUE_APP_FEATURES_API PropertiesPanel* createPropertiesPanel(app::PanelModel& model, QWidget* parent = nullptr);

}
