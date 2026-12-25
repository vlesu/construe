// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_features/app_features_export.h"
#include "api/core.h"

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

class QCheckBox;
class QComboBox;
class QDialog;
class QLabel;
class QLineEdit;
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

namespace construe::app_features {

class CONSTRUE_APP_FEATURES_API DevelopDialog {
public:
    virtual ~DevelopDialog();
    virtual QDialog* dialog() = 0;
    virtual void openForInstances(const std::vector<std::string>& instances) = 0;
    virtual void setPickedFaces(const std::vector<std::string>& faces) = 0;
    virtual void setPickedSeam(const std::string& name) = 0;
    virtual bool picksInView() const = 0;
    virtual Json params() const = 0;
    virtual QMetaObject::Connection onCommandFailed(QObject* receiver, std::function<void(const construe::Error&, const QString&)> slot) = 0;
    virtual QMetaObject::Connection onDone(QObject* receiver, std::function<void(const QString&)> slot) = 0;
};

CONSTRUE_APP_FEATURES_API DevelopDialog* createDevelopDialog(api::Session& session, QWidget* parent);

CONSTRUE_APP_FEATURES_API void openDevelopDialog(DevelopDialog& d, const std::string& source, const std::string& assembly = {});

}
