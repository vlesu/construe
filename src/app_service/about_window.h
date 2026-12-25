// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_service/app_service_export.h"

#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QString>
#include <QTabWidget>
#include <QTableWidget>
#include <QWidget>

#include <vector>

namespace construe::app {

struct NoticeComponent {
    QString name, version, license, copyright, source, licenseText;
};
CONSTRUE_APP_SERVICE_API std::vector<NoticeComponent> parseNotices(const QString& text);
CONSTRUE_APP_SERVICE_API QString legalDirectory();
CONSTRUE_APP_SERVICE_API QString licenseText();
CONSTRUE_APP_SERVICE_API QString noticesText();
CONSTRUE_APP_SERVICE_API QString licenseSpdx();

class CONSTRUE_APP_SERVICE_API AboutWindow : public QWidget {
    Q_OBJECT
public:
    explicit AboutWindow(QWidget* parent);
    void open(const QString& glText);

private:
    QLabel* header_ = nullptr;
    QLabel* license_ = nullptr;
    QLabel* userFiles_ = nullptr;
    QTabWidget* tabs_ = nullptr;
    QPlainTextEdit* licenseText_ = nullptr;
    QTableWidget* components_ = nullptr;
    QPushButton* close_ = nullptr;
};

}
