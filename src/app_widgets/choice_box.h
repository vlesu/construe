// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_widgets_export.h"

#include <QComboBox>
#include <QString>

#include <vector>

namespace construe::app {

class CONSTRUE_APP_WIDGETS_API ChoiceBox : public QComboBox {
    Q_OBJECT
public:
    struct Option {
        QString id;
        QString label;
        QString name;
        QString tip = {};
    };
    static constexpr int ITEM_NAME_ROLE = Qt::UserRole + 1;

    explicit ChoiceBox(const std::vector<Option>& options, QWidget* parent = nullptr);
    QString current() const;
    void setCurrent(const QString& id);
    int indexOfName(const QString& itemName) const;
    QString itemName(int index) const;
    bool chooseItem(const QString& itemName);
    static ChoiceBox* withItem(const QWidget* root, const QString& itemName);

signals:
    void chosen(const QString& id);
};

}
