// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/panel_float_api.h"
#include <QList>
#include <QObject>
#include <QPointer>
#include <QRect>
#include <QWidget>
#include <QSplitter>

namespace construe::app {

class PanelFloatWindow : public QWidget, public app_widgets::PanelFloatWindow {
    Q_OBJECT
public:
    QWidget* widget() override { return this; }
    QMetaObject::Connection onDockRequested(QObject* receiver, std::function<void()> slot) override;
    PanelFloatWindow(const QString& title, const QString& objectName, QWidget* owner);

signals:
    void dockRequested();

protected:
    void closeEvent(QCloseEvent* e) override;
};

class PanelFloat : public QObject, public app_widgets::PanelFloat {
    Q_OBJECT
public:
    QObject* object() override { return this; }
    QMetaObject::Connection onFloatingChanged(QObject* receiver, std::function<void(bool)> slot) override;
    PanelFloat(QWidget* panel, QSplitter* host, const QString& name, const QString& title, QWidget* owner);

    QWidget* panel() const { return panel_; }
    QSplitter* host() const { return host_; }
    QString name() const { return name_; }
    PanelFloatWindow* window() const { return window_; }
    QWidget* placeholder() const { return placeholder_; }
    bool isFloating() const { return floating_; }
    void setFloating(bool on);
    void setWindowRect(const QRect& r) { windowRect_ = r; }
    QRect windowRect() const;

signals:
    void floatingChanged(bool on);

protected:
    bool eventFilter(QObject* o, QEvent* e) override;

private:
    QPointer<QWidget> panel_;
    QPointer<QSplitter> host_;
    QString name_;
    PanelFloatWindow* window_ = nullptr;
    QWidget* placeholder_ = nullptr;
    bool floating_ = false;
    bool moving_ = false;
    QRect windowRect_;
    QList<int> hostSizes_;
};

}
