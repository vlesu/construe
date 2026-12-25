// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/dialog_buttons_api.h"
#include <QWidget>

namespace construe::app {

class DialogButtons : public QWidget, public app_widgets::DialogButtons {
    Q_OBJECT
public:
    QWidget* widget() override { return this; }
    QMetaObject::Connection onAccepted(QObject* receiver, std::function<void()> slot) override;
    QMetaObject::Connection onCancelled(QObject* receiver, std::function<void()> slot) override;
    DialogButtons(const QString& okName, const QString& cancelName, QWidget* parent = nullptr);
    QPushButton* ok() const { return ok_; }
    QPushButton* cancel() const { return cancel_; }
    QPushButton* addAction(const QString& text, const QString& objectName, const QString& tip = {});

signals:
    void accepted();
    void cancelled();

private:
    QHBoxLayout* row_ = nullptr;
    int actions_ = 0;
    QPushButton* ok_ = nullptr;
    QPushButton* cancel_ = nullptr;
};

}
