// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_features/app_features_export.h"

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

class QAbstractScrollArea;
class QIcon;
class QLineEdit;
class QDialog;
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

CONSTRUE_APP_FEATURES_API QToolButton* createCollapseTreeButton(const QString& name, QWidget* parent = nullptr);

CONSTRUE_APP_FEATURES_API int collapseTreeToTopLevel(QTreeWidget* tree);

CONSTRUE_APP_FEATURES_API QLineEdit* createTreeSearchField(QWidget* parent = nullptr);

CONSTRUE_APP_FEATURES_API void setTreeSearchMagnifier(QLineEdit* field, bool on);

CONSTRUE_APP_FEATURES_API bool treeSearchHasMagnifier(const QLineEdit* field);

CONSTRUE_APP_FEATURES_API QIcon treeSearchIcon();

CONSTRUE_APP_FEATURES_API QIcon collapseTreeIcon();

}
