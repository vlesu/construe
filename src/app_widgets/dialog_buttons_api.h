// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_widgets_export.h"

#include <QWidget>

class QHBoxLayout;
class QPushButton;

namespace construe::app {

}

namespace construe::app_widgets {

class CONSTRUE_APP_WIDGETS_API DialogButtons {
public:
    virtual ~DialogButtons();
    virtual QWidget* widget() = 0;
    virtual QPushButton* ok() const = 0;
    virtual QPushButton* cancel() const = 0;
    virtual QPushButton* addAction(const QString& text, const QString& objectName, const QString& tip = {}) = 0;
    virtual QMetaObject::Connection onAccepted(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onCancelled(QObject* receiver, std::function<void()> slot) = 0;
};
CONSTRUE_APP_WIDGETS_API DialogButtons* createDialogButtons(const QString& okName, const QString& cancelName, QWidget* parent = nullptr);

}
