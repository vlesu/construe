// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_features/app_features_export.h"
#include "api/features_types.h"
#include "app_features/command_panel.h"
#include "app_features/slot_tree_api.h"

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
class CommandPanel;
class DeleteSource;
class Session;
class ViewportTool;

struct RepairPlace {
    std::string kind;
    std::string type;
    std::string prefix;
    enum class Form { Name, AxisFeature, PointFeature, Sketch, Curve } form = Form::Name;
    std::vector<PickTarget::Kind> kinds;
    std::string accepts() const { return form == Form::Name && prefix.empty() ? std::string() : "repair:" + prefix + "#" + std::to_string(int(form)); }
};

CONSTRUE_APP_FEATURES_API RepairPlace repairPlaceOf(const api::LostReference& l);

CONSTRUE_APP_FEATURES_API QString repairSlotTitle(const api::LostReference& l, int index);

CONSTRUE_APP_FEATURES_API std::string repairReplacement(const RepairPlace& p, const PickTarget& t, const doc::Element& el, int featureIndex,
                              const std::string& assemblyRef = {});

}

namespace construe::app_features {

class CONSTRUE_APP_FEATURES_API RepairPanel {
public:
    virtual ~RepairPanel();
    virtual app::CommandPanel* commandPanel() = 0;
    virtual void show(const std::string& feature, const QString& name, int index, int total, const std::vector<api::LostReference>& lost) = 0;
    virtual void retranslate() = 0;
    virtual const std::string& feature() const = 0;
    virtual const std::vector<api::LostReference>& lost() const = 0;
    virtual SlotTree* slotTree() const = 0;
    virtual app::SlotOutcome picked(const std::string& ref, const std::set<std::string>& types, const app::SelectionItem& item) = 0;
    virtual const std::vector<app::RepairPlace>& places() const = 0;
    virtual std::vector<api::Rebind> replacements() const = 0;
    virtual bool complete() const = 0;
    virtual QMetaObject::Connection onApplyRequested(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onSkipRequested(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onDoneRequested(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onRevertRequested(QObject* receiver, std::function<void()> slot) = 0;
};

CONSTRUE_APP_FEATURES_API RepairPanel* createRepairPanel(QWidget* parent = nullptr);

CONSTRUE_APP_FEATURES_API void clearRepairPanel(RepairPanel& p);

}
