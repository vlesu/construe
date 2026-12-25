// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_assembly/app_assembly_export.h"
#include "api_assembly/assembly_types.h"
#include "regen_assembly/assembly_solve.h"
#include "app_features/command_panel.h"
#include "app_widgets/expr_field_api.h"
#include "app_widgets/selection_field_widget_api.h"
#include "app_widgets/selection_items_api.h"
#include "app_assembly/mate_logic_api.h"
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

class CONSTRUE_APP_ASSEMBLY_API MatePanel {
public:
    virtual ~MatePanel();
    virtual app::CommandPanel* commandPanel() = 0;
    virtual void start(const std::optional<std::string>& editing, const std::vector<std::string>& refs, const std::string& type = {}, const std::string& value = {}) = 0;
    virtual const std::optional<std::string>& editing() const = 0;
    virtual void toggleRef(const std::string& ref) = 0;
    virtual const std::vector<std::string>& refs() const = 0;
    virtual Json definition() const = 0;
    virtual bool ready() const = 0;
    virtual void setRefusal(const QString& why) = 0;
    virtual void suggestType(const std::string& type) = 0;
    virtual std::string type() const = 0;
    virtual bool typeChosenByUser() const = 0;
    virtual void adjustType(const std::string& type, const QString& hint, const std::optional<QString>& value = std::nullopt) = 0;
    virtual bool constructionShown() const = 0;
    virtual void setSeriesHint(const QString& text) = 0;
    virtual void setRefLabeler(std::function<QString (const std::string&)> f) = 0;
    virtual void setStatus(const QString& text, bool error) = 0;
    virtual void setNextVisible(bool v) = 0;
    virtual void setTurnAvailable(bool v) = 0;
    virtual void setOptionsOffered(bool nonParallel, bool contact) = 0;
    virtual void setOptions(bool nonParallel, const std::string& contact) = 0;
    virtual void setNoRotation(bool on) = 0;
    virtual void setTolerance(const Json* tolerance) = 0;
    virtual bool toleranceValid() const = 0;
    virtual QString toleranceError() const = 0;
    virtual bool noRotation() const = 0;
    virtual void setRefModeChoices(int i, app::RefModeLabels labels) = 0;
    virtual void setRefModes(const regen::MateRefModes& modes) = 0;
    virtual regen::MateRefModes refModes() const = 0;
    virtual bool refModesTouched() const = 0;
    virtual void setMeaning(const QString& text) = 0;
    virtual void setTurnKind(api::MateTurnKind kind) = 0;
    virtual QMetaObject::Connection onAccepted(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onCancelled(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onChanged(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onNextRequested(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onConstructionToggled(QObject* receiver, std::function<void(bool)> slot) = 0;
    static QString typeLabel(const std::string& type);
};

CONSTRUE_APP_ASSEMBLY_API MatePanel* createMatePanel(app::PanelModel& model, QWidget* parent = nullptr);

CONSTRUE_APP_ASSEMBLY_API void setMateRockSink(MatePanel& p, std::function<void(const std::map<std::string, regen::Motion3>&)> sink);
CONSTRUE_APP_ASSEMBLY_API std::map<std::string, regen::Motion3> mateRockPlacements(const MatePanel& p);
CONSTRUE_APP_ASSEMBLY_API void stopMateRock(MatePanel& p);

}
