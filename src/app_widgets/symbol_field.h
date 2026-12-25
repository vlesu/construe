// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/symbol_field_api.h"
#include <QLineEdit>
#include <QString>
#include <functional>
#include <vector>

namespace construe::app {

class SymbolLineEdit : public QLineEdit, public app_widgets::SymbolLineEdit {
    Q_OBJECT
public:
    QLineEdit* widget() override { return this; }
    explicit SymbolLineEdit(QWidget* parent = nullptr);
    void insertSymbol(const QString& s);
    QToolButton* arrowButton() const;
    QMenu* symbolMenu() const { return menu_; }

private:
    void showMenu();
    QAction* arrow_;
    QMenu* menu_;
};

}
