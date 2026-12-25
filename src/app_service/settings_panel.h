// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_service/app_service_export.h"

#include <QComboBox>
#include <QLineEdit>
#include <QString>
#include <QWidget>

#include <optional>
#include <string>
#include <vector>

namespace construe::app {

class CONSTRUE_APP_SERVICE_API SettingsPanel : public QWidget {
    Q_OBJECT
public:
    explicit SettingsPanel(QWidget* parent = nullptr);
    void load(const std::string& lengthUnit, const std::string& angleUnit, double gridStepMm = 10.0);
    std::string lengthUnit() const;
    std::string angleUnit() const;
    std::optional<double> gridStepMm() const;

signals:
    void accepted();
    void cancelled();

private:
    QComboBox* length_ = nullptr;
    QComboBox* angle_ = nullptr;
    QLineEdit* grid_ = nullptr;
};

struct DocumentUnit {
    const char* id;
    const char* list;
    const char* status;
    const char* symbol;
    double mm = 1.0;
};
CONSTRUE_APP_SERVICE_API const std::vector<DocumentUnit>& documentLengthUnits();
CONSTRUE_APP_SERVICE_API const std::vector<DocumentUnit>& documentAngleUnits();

CONSTRUE_APP_SERVICE_API QString unitsStatusText(const std::string& lengthUnit, const std::string& angleUnit);

}
