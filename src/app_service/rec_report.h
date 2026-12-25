// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_service/app_service_export.h"

#include <QLabel>
#include <QPushButton>
#include <QString>
#include <QTreeWidget>
#include <QWidget>

#include <functional>
#include <string>
#include <vector>

namespace construe::api {
class Session;
}

namespace construe::api {
struct ReconstructReport;
}

namespace construe::app {

struct RecReportRow {
    int depth = 0;
    QString text;
    QString tip;
    std::string role;
    std::string part;
    std::vector<std::string> faces;
};

CONSTRUE_APP_SERVICE_API QString recNoteText(const std::string& kind);
CONSTRUE_APP_SERVICE_API QString recLevelText(const std::string& level);
CONSTRUE_APP_SERVICE_API QString recImportOnlyReason(const api::ReconstructReport& r);
CONSTRUE_APP_SERVICE_API std::vector<RecReportRow> recReportRows(const api::ReconstructReport& r,
                                        const std::function<QString(const std::string&, const std::string&)>& featureName,
                                        const std::function<QString(const std::string&)>& elementName);
CONSTRUE_APP_SERVICE_API QString recReportText(const QString& title, const std::vector<RecReportRow>& rows);

class CONSTRUE_APP_SERVICE_API RecReportWindow : public QWidget {
    Q_OBJECT
public:
    explicit RecReportWindow(QWidget* parent);
    void open(const QString& title, const std::vector<RecReportRow>& rows);
    QString reportText() const { return text_; }
    QTreeWidget* tree() const { return tree_; }

signals:
    void partRequested(const QString& part);
    void facesRequested(const QString& part, const std::vector<std::string>& faces);

private:
    QLabel* header_ = nullptr;
    QTreeWidget* tree_ = nullptr;
    QPushButton* copy_ = nullptr;
    QPushButton* close_ = nullptr;
    QString text_;
    std::vector<RecReportRow> rows_;
};

}
