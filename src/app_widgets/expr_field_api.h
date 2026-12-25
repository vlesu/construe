// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_widgets_export.h"

#include "expr/quantity.h"

#include <QLabel>
#include <QLineEdit>
#include <QTimer>

#include <vector>

#include <optional>
#include <string>

namespace construe::api {
class Session;
}

namespace construe::app {

}

namespace construe::app_widgets {

class CONSTRUE_APP_WIDGETS_API ExprField {
public:
    virtual ~ExprField();
    virtual QLineEdit* widget() = 0;
    virtual void setChecker(const api::Session* session, std::optional<expr::Dim> dim) = 0;
    virtual void setDim(std::optional<expr::Dim> dim) = 0;
    virtual void setAllowEmpty(bool allow) = 0;
    virtual void setEscapeReverts(bool on) = 0;
    virtual void setSelectAllOnFocus(bool on) = 0;
    virtual bool escapeReverts() const = 0;
    virtual void setNumberOnly(bool on = true) = 0;
    virtual bool numberOnly() const = 0;
    virtual std::optional<double> number() const = 0;
    virtual std::string expression() const = 0;
    virtual bool check() = 0;
    virtual void refresh() = 0;
    virtual bool valid() const = 0;
    virtual bool checkPending() const = 0;
    virtual bool changedSinceFocus() const = 0;
    virtual QString valueText() const = 0;
    virtual void setErrorText(const QString& text) = 0;
    static bool anyCheckPending();
    static std::vector<QTimer*> pendingCheckTimersForTest();
    static ExprField* of(const QWidget* w);
    virtual QMetaObject::Connection onChecked(QObject* receiver, std::function<void(bool)> slot) = 0;
    virtual QMetaObject::Connection onEnterRejected(QObject* receiver, std::function<void(const QString&)> slot) = 0;
};
CONSTRUE_APP_WIDGETS_API ExprField* createExprField(QWidget* parent = nullptr);

}
