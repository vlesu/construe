// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/expr_field_api.h"
#include "expr/quantity.h"
#include <QLabel>
#include <QLineEdit>
#include <QTimer>
#include <vector>
#include <optional>
#include <string>

namespace construe::app {

class ExprField : public QLineEdit, public app_widgets::ExprField {
    Q_OBJECT
public:
    QLineEdit* widget() override { return this; }
    QMetaObject::Connection onChecked(QObject* receiver, std::function<void(bool)> slot) override;
    QMetaObject::Connection onEnterRejected(QObject* receiver, std::function<void(const QString&)> slot) override;
    explicit ExprField(QWidget* parent = nullptr);
    ~ExprField() override;

    void setChecker(const api::Session* session, std::optional<expr::Dim> dim);
    void setDim(std::optional<expr::Dim> dim);
    void setAllowEmpty(bool allow) {
        allowEmpty_ = allow;
        if (numberOnly_) check();
    }
    void setEscapeReverts(bool on) { escapeReverts_ = on; }
    void setSelectAllOnFocus(bool on) { selectAllOnFocus_ = on; }
    bool escapeReverts() const { return escapeReverts_; }
    void setNumberOnly(bool on = true);
    bool numberOnly() const { return numberOnly_; }
    std::optional<double> number() const;

    std::string expression() const;
    bool check();
    void refresh();
    bool valid() const { return valid_; }
    bool checkPending() const { return typed_.isActive() || set_.isActive(); }
    bool changedSinceFocus() const { return hasFocus() && text() != focusText_; }
    QString valueText() const { return !value_->isHidden() ? value_->text() : QString(); }
    void setErrorText(const QString& text);

    static bool anyCheckPending();
    static std::vector<QTimer*> pendingCheckTimersForTest();

signals:
    void checked(bool ok);
    void enterRejected(const QString& error);

protected:
    void keyPressEvent(QKeyEvent* e) override;
    void focusInEvent(QFocusEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void resizeEvent(QResizeEvent* e) override;

private:
    void showValue(const QString& text);
    void layoutValue();

    const api::Session* session_ = nullptr;
    std::optional<expr::Dim> dim_;
    bool allowEmpty_ = false;
    bool numberOnly_ = false;
    bool escapeReverts_ = true;
    bool selectAllOnFocus_ = true;
    bool valid_ = true;
    bool selectOnRelease_ = false;
    QString focusText_;
    QLabel* value_;
    QTimer typed_;
    QTimer set_;
};

}
