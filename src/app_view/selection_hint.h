// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_view/app_view_export.h"

#include <QFrame>
#include <QPoint>
#include <QString>

class QLabel;
class QPushButton;

namespace construe::app {

class CONSTRUE_APP_VIEW_API SelectionHint : public QFrame {
    Q_OBJECT
public:
    ~SelectionHint() override;
    virtual void showAt(const QPoint& at, const QString& text, bool pending, int variants) = 0;
    virtual QLabel* label() const = 0;
    virtual QPushButton* yesButton() const = 0;
    virtual QPushButton* nextButton() const = 0;
    virtual QPushButton* resetButton() const = 0;

signals:
    void yes();
    void next();
    void reset();

protected:
    explicit SelectionHint(QWidget* parent);
};

CONSTRUE_APP_VIEW_API SelectionHint* createSelectionHint(QWidget* parent);

}
