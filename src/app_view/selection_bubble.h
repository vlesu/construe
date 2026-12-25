// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_view/selection_hint.h"

#include <QFrame>
#include <QLabel>
#include <QPushButton>

namespace construe::app {

class SelectionBubble : public SelectionHint {
    Q_OBJECT
public:
    explicit SelectionBubble(QWidget* parent);
    void showAt(const QPoint& at, const QString& text, bool pending, int variants) override;
    QLabel* label() const override { return label_; }
    QPushButton* yesButton() const override { return yes_; }
    QPushButton* nextButton() const override { return next_; }
    QPushButton* resetButton() const override { return reset_; }

private:
    QLabel* label_;
    QPushButton *yes_, *next_, *reset_;
};

}
