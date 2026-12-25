// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/core.h"
#include "api/session_types.h"
#include "app/app_export.h"
#include "app_features/feature_dims_api.h"
#include "doc/model.h"

#include <QString>
#include <QStringList>

#include <memory>
#include <optional>
#include <string>
#include <vector>

class QLineEdit;
class QListWidget;
class QMainWindow;
class QWidget;

namespace construe::app_shell {

CONSTRUE_APP_API api::Session* sessionOf(QMainWindow& w);
CONSTRUE_APP_API api::PartResultPtr shownResult(QMainWindow& w);
CONSTRUE_APP_API std::shared_ptr<const doc::Document> shownDocument(QMainWindow& w);
CONSTRUE_APP_API bool regenPending(QMainWindow& w);
CONSTRUE_APP_API void setResultDelayForTest(QMainWindow& w, int ms);
CONSTRUE_APP_API void setResultHoldForTest(QMainWindow& w, bool on);

CONSTRUE_APP_API QWidget* contextBarWidget(QMainWindow& w);
CONSTRUE_APP_API QWidget* conflictPanelWidget(QMainWindow& w);
CONSTRUE_APP_API void clearToasts(QMainWindow& w);

CONSTRUE_APP_API QLineEdit* commandSearchField(QMainWindow& w);
CONSTRUE_APP_API QListWidget* commandSearchList(QMainWindow& w);
CONSTRUE_APP_API QStringList commandSearchShownObjects(QMainWindow& w);

struct ShownFeatureDim {
    app::FeatureLengthDim dim;
    app::FeatureDimScreen screen;
};
CONSTRUE_APP_API std::vector<ShownFeatureDim> shownFeatureDims(QMainWindow& w);
CONSTRUE_APP_API std::optional<app::FeatureDimPlacement> featureDimPlacement(QMainWindow& w, const std::string& feature,
                                                                           const std::string& param);

CONSTRUE_APP_API QMainWindow* createTestMainWindow();
CONSTRUE_APP_API void releaseLongOperationForTest();

}
