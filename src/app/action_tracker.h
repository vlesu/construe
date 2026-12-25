// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_view/view_types.h"

#include <QObject>
#include <QPointer>
#include <QString>

#include <set>

class QAbstractButton;
class QAction;
class QWidget;

namespace construe::app {

QString selectionTraceText(const std::set<PickTarget>& selection);

class ActionTracker : public QObject {
    Q_OBJECT
public:
    static ActionTracker* install();
    static ActionTracker* instance();

    void trackTree(QObject* root);
    static bool tracked(const QObject* commandObject);
    static QString describe(const QObject* o);
    static bool valueTraceable(const QWidget* field);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    explicit ActionTracker(QObject* parent);
    void trackAction(QAction* a);
    void trackWidget(QWidget* w);
    void preRecordAction(QAction* a);
    void preRecordButton(QAbstractButton* b);
    void noteFieldLeft(QWidget* field);

    QPointer<QWidget> focusField_;
    size_t fieldHash_ = 0;
    const QEvent* lastKey_ = nullptr;
    quint64 lastKeyTimestamp_ = 0;
    QPointer<QWidget> lastKeyReceiver_;
    quint64 lastMouseTimestamp_ = 0;
    int lastMouseType_ = 0;
    QPointer<QWidget> lastMouseReceiver_;
};

}
