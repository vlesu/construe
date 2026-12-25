// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_widgets_export.h"

#include <QIcon>
#include <QListWidget>

#include <string>
#include <vector>

namespace construe::app {

class CONSTRUE_APP_WIDGETS_API CheckList : public QListWidget {
    Q_OBJECT
public:
    struct Item {
        QString id;
        QString text;
        bool checked = false;
        bool enabled = true;
        QIcon icon = {};
    };
    explicit CheckList(const QString& objectName, QWidget* parent = nullptr);
    void setItems(const std::vector<Item>& items);
    std::vector<std::string> checkedIds() const;
    int checkedCount() const;
    void setAllChecked(bool on);
    void toggleRow(int row);

signals:
    void changed();

protected:
    void keyPressEvent(QKeyEvent* e) override;
};

}
