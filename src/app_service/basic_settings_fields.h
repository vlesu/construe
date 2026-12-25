// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_service/app_service_export.h"

#include "app_widgets/app_settings_api.h"
#include "library/standards.h"

#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QObject>
#include <QString>
#include <QWidget>

#include <functional>
#include <vector>

namespace construe::app {

class CONSTRUE_APP_SERVICE_API BasicSettingsFields : public QObject {
    Q_OBJECT
public:
    struct Field {
        QString id;
        QString label;
        QWidget* widget;
        QStringList keys;
    };
    BasicSettingsFields(app_widgets::AppSettings& settings, const QString& prefix, QObject* parent = nullptr);

    const std::vector<Field>& fields() const { return fields_; }
    bool fieldVisible(const QString& id) const;
    void sync();
    using AvailabilitySource = std::function<std::vector<library::SystemAvailability>()>;
    void setAvailabilitySource(AvailabilitySource source);
    void refreshAvailability();
    QLabel* availabilityNote() const { return availability_; }

    QComboBox* language() const { return language_; }
    QComboBox* decimalSeparator() const { return separator_; }
    QComboBox* standard() const { return standard_; }
    QComboBox* projection() const { return projection_; }
    QComboBox* units() const { return units_; }
    const std::vector<QCheckBox*>& systems() const { return systems_; }

protected:
    bool eventFilter(QObject* o, QEvent* e) override;

signals:
    void visibilityChanged();
    void message(const QString& text);

private:
    app_widgets::AppSettings& settings_;
    bool syncing_ = false;
    QString shownStandard_;
    QComboBox* language_ = nullptr;
    QComboBox* separator_ = nullptr;
    QComboBox* standard_ = nullptr;
    QComboBox* projection_ = nullptr;
    QComboBox* units_ = nullptr;
    std::vector<QCheckBox*> systems_;
    std::vector<QString> systemLabels_;
    std::vector<QString> standardLabels_;
    QLabel* availability_ = nullptr;
    AvailabilitySource source_;
    std::vector<Field> fields_;
};

}
