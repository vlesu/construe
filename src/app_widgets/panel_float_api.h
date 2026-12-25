// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_widgets_export.h"

#include <QList>
#include <QObject>
#include <QPointer>
#include <QRect>
#include <QWidget>

#include <QSplitter>

namespace construe::app {

}

namespace construe::app_widgets {

class CONSTRUE_APP_WIDGETS_API PanelFloatWindow {
public:
    virtual ~PanelFloatWindow();
    virtual QWidget* widget() = 0;
    virtual QMetaObject::Connection onDockRequested(QObject* receiver, std::function<void()> slot) = 0;
};
CONSTRUE_APP_WIDGETS_API PanelFloatWindow* createPanelFloatWindow(const QString& title, const QString& objectName, QWidget* owner);

class CONSTRUE_APP_WIDGETS_API PanelFloat {
public:
    virtual ~PanelFloat();
    virtual QObject* object() = 0;
    virtual QWidget* panel() const = 0;
    virtual QSplitter* host() const = 0;
    virtual QString name() const = 0;
    virtual PanelFloatWindow* window() const = 0;
    virtual QWidget* placeholder() const = 0;
    virtual bool isFloating() const = 0;
    virtual void setFloating(bool on) = 0;
    virtual void setWindowRect(const QRect& r) = 0;
    virtual QRect windowRect() const = 0;
    virtual QMetaObject::Connection onFloatingChanged(QObject* receiver, std::function<void(bool)> slot) = 0;
};
CONSTRUE_APP_WIDGETS_API PanelFloat* createPanelFloat(QWidget* panel, QSplitter* host, const QString& name, const QString& title, QWidget* owner);

}
