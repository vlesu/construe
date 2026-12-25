// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_service/app_service_export.h"

#include "app_widgets/app_settings_api.h"

#include <QFormLayout>
#include <QLabel>
#include <QPushButton>
#include <QWidget>

#include <map>

namespace construe::app {

class BasicSettingsFields;

class CONSTRUE_APP_SERVICE_API InitialSetupWindow : public QWidget {
    Q_OBJECT
public:
    InitialSetupWindow(app_widgets::AppSettings& settings, QWidget* parent);
    BasicSettingsFields* fields() const { return fields_; }
    QString message() const { return message_->text(); }

signals:
    void closed();

protected:
    void closeEvent(QCloseEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;

private:
    void showRows();

    BasicSettingsFields* fields_ = nullptr;
    QFormLayout* form_ = nullptr;
    std::map<QString, int> rows_;
    QLabel* message_ = nullptr;
};

}
