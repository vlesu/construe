// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/in_place_value_edit_api.h"
#include "app_widgets/expr_field.h"
#include "app_widgets/tolerance_edit.h"
#include <QObject>
#include <QPointer>
#include <QRectF>
#include <QString>
#include <optional>
#include <string>

namespace construe::app {

class InPlaceValueEdit : public QObject, public app_widgets::InPlaceValueEdit {
    Q_OBJECT
public:
    QObject* object() override { return this; }
    QMetaObject::Connection onHint(QObject* receiver, std::function<void(const QString&)> slot) override;
    QMetaObject::Connection onCommandFailed(QObject* receiver, std::function<void(const construe::Error&, const QString&)> slot) override;
    InPlaceValueEdit(api::Session& session, QWidget& host, QObject* parent = nullptr);

    bool finish(bool apply);
    bool isOpen() const { return edit_ != nullptr; }
    ExprField* editor() const { return edit_; }
    ToleranceField* toleranceEditor() const { return tol_; }

signals:
    void hint(const QString& text);
    void commandFailed(const construe::Error& e, const QString& text = QString());

protected:
    using Entry = InPlaceValueEditEntry;
    void allowName(bool on) { allowName_ = on; }
    ExprField* openValue(const QString& objectName, const QString& text, bool angle, const QRectF& under);
    ExprField* openValueAt(const QString& objectName, const QString& text, std::optional<expr::Dim> dim, const QPointF& at,
                           bool selectAll);
    ToleranceField* openTolerance(const QString& text, bool sizeAllowed, bool angular = false);
    virtual bool accept(const Entry&) { return true; }
    virtual void commit(const Entry& entry) = 0;
    virtual void escaped() {}
    api::Session& session() { return session_; }

    bool eventFilter(QObject* o, QEvent* ev) override;

private:
    ExprField* openField(const QString& objectName, const QString& text, std::optional<expr::Dim> dim, QPoint topLeft,
                         bool selectAll);
    void closeFields();
    api::Session& session_;
    QWidget& host_;
    QPointer<ExprField> edit_;
    QPointer<ToleranceField> tol_;
    std::optional<expr::Dim> dim_;
    QString tolShown_;
    bool allowName_ = false;
};

}
