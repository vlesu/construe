// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_features/app_features_export.h"
#include "api_appearance/appearance.h"
#include "base_error/error.h"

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

class QComboBox;
class QDialog;
class QLabel;
class QToolButton;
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

class CONSTRUE_APP_FEATURES_API AppearanceBlock {
public:
    virtual ~AppearanceBlock();
    virtual QWidget* widget() = 0;
    virtual void setTarget(const api_appearance::AppearanceTarget& t) = 0;
    virtual const api_appearance::AppearanceTarget& target() const = 0;
    virtual void refresh() = 0;
    virtual void openEditor() = 0;
    virtual QMetaObject::Connection onCommandFailed(QObject* receiver, std::function<void(const Error&)> slot) = 0;
};

CONSTRUE_APP_FEATURES_API AppearanceBlock* createAppearanceBlock(app::PanelModel& model, const char* objectPrefix, QWidget* parent = nullptr);

CONSTRUE_APP_FEATURES_API void refreshAppearanceBlocks(QWidget& root);

}
