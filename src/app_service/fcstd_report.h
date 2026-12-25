// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_service/app_service_export.h"

#include "io_mesh/exchange_report.h"

#include <QLabel>
#include <QPushButton>
#include <QString>
#include <QTreeWidget>
#include <QWidget>

#include <vector>

namespace construe::app {

CONSTRUE_APP_SERVICE_API QString fcstdReasonText(const std::string& reason);
CONSTRUE_APP_SERVICE_API QString fcstdGroupTitle(exchange::ReportKind kind, int count);
CONSTRUE_APP_SERVICE_API QString fcstdReportText(const QString& title, const std::vector<exchange::ReportEntry>& entries);

class CONSTRUE_APP_SERVICE_API FcstdReportWindow : public QWidget {
    Q_OBJECT
public:
    explicit FcstdReportWindow(QWidget* parent);
    void open(const QString& title, const std::vector<exchange::ReportEntry>& entries);
    QString reportText() const { return text_; }

private:
    QLabel* header_ = nullptr;
    QTreeWidget* tree_ = nullptr;
    QPushButton* copy_ = nullptr;
    QPushButton* close_ = nullptr;
    QString text_;
};

}
