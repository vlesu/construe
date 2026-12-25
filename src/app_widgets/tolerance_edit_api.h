// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_widgets_export.h"

#include "base_json/json.h"

#include <QLineEdit>
#include <QMenu>
#include <QPointer>

#include <optional>

class QAction;

namespace construe::app {

}

namespace construe::app_widgets {

class CONSTRUE_APP_WIDGETS_API ToleranceEdit {
public:
    virtual ~ToleranceEdit();
    virtual QLineEdit* widget() = 0;
    virtual void showList() = 0;
    virtual QMenu* list() const = 0;
    virtual QAction* listAction() const = 0;
};
CONSTRUE_APP_WIDGETS_API ToleranceEdit* createToleranceEdit(QWidget* parent = nullptr);

class CONSTRUE_APP_WIDGETS_API ToleranceField {
public:
    virtual ~ToleranceField();
    virtual QLineEdit* widget() = 0;
    virtual void setTolerance(const Json* tolerance) = 0;
    static QString record(const Json& tolerance, bool angular = false);
    static ToleranceField* of(const QWidget* w);
    virtual std::optional<Json> tolerance() const = 0;
    virtual bool isEmpty() const = 0;
    virtual bool valid() const = 0;
    virtual QString error() const = 0;
    virtual void setRequired(bool on) = 0;
    virtual void setSizeAllowed(bool on) = 0;
    virtual void setAngular(bool on) = 0;
    virtual bool angular() const = 0;
    virtual void setAngleClassAllowed(bool on) = 0;
    virtual void setTipKey(const char* key) = 0;
    virtual void markError(const QString& text) = 0;
    virtual QMetaObject::Connection onToleranceEdited(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onAcceptRequested(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onEnterRejected(QObject* receiver, std::function<void(const QString&)> slot) = 0;
};
CONSTRUE_APP_WIDGETS_API ToleranceField* createToleranceField(QWidget* parent = nullptr);

}
