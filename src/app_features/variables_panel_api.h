// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_features/app_features_export.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/unknown_fields.h"
#include "app_widgets/delete_source_api.h"
#include "base_error/error.h"
#include "doc/types.h"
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
class QToolButton;
class QTableWidget;
class QWidget;

namespace construe::api {
class Session;
}

namespace construe::app {

class PanelModel;
class CommandPanel;
class DeleteSource;
class ViewportTool;
CONSTRUE_APP_FEATURES_API std::vector<size_t> variableOrder(const std::vector<doc::Variable>& vars);

struct VariablesColumn {
    enum : int { ColName = 0, ColExpr, ColValue, ColType, ColCount };
};

}

namespace construe::app_features {

class CONSTRUE_APP_FEATURES_API VariablesPanel {
public:
    virtual ~VariablesPanel();
    virtual QWidget* widget() = 0;
    virtual app::DeleteSource* deleteSource() = 0;
    virtual void rebuild() = 0;
    virtual QTableWidget* table() const = 0;
    virtual QToolButton* addButton() const = 0;
    virtual void setTestMode(bool on) = 0;
    virtual QMetaObject::Connection onMessage(QObject* receiver, std::function<void(const QString&, bool)> slot) = 0;
    virtual QMetaObject::Connection onCommandFailed(QObject* receiver, std::function<void(const construe::Error&, const QString&)> slot) = 0;
    virtual QMetaObject::Connection onUndoableDone(QObject* receiver, std::function<void(const QString&)> slot) = 0;
};

CONSTRUE_APP_FEATURES_API VariablesPanel* createVariablesPanel(app::PanelModel& model, QWidget* parent = nullptr);

CONSTRUE_APP_FEATURES_API int variablesRowOf(const VariablesPanel& p, const QString& name);

}
