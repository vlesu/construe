// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/button_tips_api.h"
#include <QBasicTimer>
#include <QElapsedTimer>
#include <QObject>
#include <QPoint>
#include <QPointer>

namespace construe::app {

class ButtonTips : public QObject, public app_widgets::ButtonTips {
public:
    QObject* object() override { return this; }
    static void install();

protected:
    bool eventFilter(QObject* o, QEvent* e) override;
    void timerEvent(QTimerEvent* e) override;

private:
    explicit ButtonTips(QObject* parent) : QObject(parent) {}
    void arm(QAbstractButton* b, const QPoint& global, bool immediate);
    void show();
    QBasicTimer timer_;
    QPointer<QAbstractButton> button_;
    QPoint global_;
    QPointer<QAbstractButton> shown_;
    QElapsedTimer hiddenAgo_;
};

}
