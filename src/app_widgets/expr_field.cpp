// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_widgets/expr_field.h"

#include "app_widgets/decimal_input.h"
#include "app_widgets/expr_input.h"
#include "app_widgets/messages.h"
#include "app_widgets/name_completer.h"
#include "app_widgets/popup_box.h"
#include "app_widgets/theme.h"
#include "api_variables/variables.h"
#include "api/core.h"

#include <QFocusEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QSet>

namespace construe::app {

namespace {
QSet<const ExprField*>& fields() {
    static QSet<const ExprField*> all;
    return all;
}
}

ExprField::ExprField(QWidget* parent) : QLineEdit(parent), value_(new QLabel(this)) {
    fields().insert(this);
    installDecimalInput(this, DecimalMode::Expression);
    value_->setObjectName("exprValue");
    value_->setAttribute(Qt::WA_TransparentForMouseEvents);
    value_->setStyleSheet(QString("color: %1; background: transparent; border: none;").arg(COLOR_DISABLED_TEXT.color.name()));
    value_->hide();
    typed_.setSingleShot(true);
    typed_.setInterval(EXPR_CHECK_DEBOUNCE_MS);
    set_.setSingleShot(true);
    set_.setInterval(0);
    new NameCompleter(this, [this] {
        return session_ && !numberOnly_ ? api_variables::of(*session_).expressionNames() : std::vector<api::ExpressionName>{};
    });
    connect(&typed_, &QTimer::timeout, this, [this] { check(); });
    connect(&set_, &QTimer::timeout, this, [this] { check(); });
    connect(this, &QLineEdit::textChanged, this, [this] {
        if (numberOnly_) {
            check();
            return;
        }
        if (session_ && !typed_.isActive()) set_.start();
    });
    connect(this, &QLineEdit::textEdited, this, [this] {
        set_.stop();
        if (session_ && !numberOnly_) typed_.start();
    });
}

ExprField::~ExprField() { fields().remove(this); }

void ExprField::setChecker(const api::Session* session, std::optional<expr::Dim> dim) {
    session_ = session;
    dim_ = dim;
    check();
}

void ExprField::setDim(std::optional<expr::Dim> dim) {
    if (dim_ == dim) return;
    dim_ = dim;
    check();
}

std::string ExprField::expression() const { return normalizeExprInput(text()); }

void ExprField::setNumberOnly(bool on) {
    if (numberOnly_ == on) return;
    numberOnly_ = on;
    installDecimalInput(this, on ? DecimalMode::Number : DecimalMode::Expression);
    check();
}

std::optional<double> ExprField::number() const { return parseDecimal(text()); }

bool ExprField::check() {
    typed_.stop();
    set_.stop();
    if (numberOnly_) {
        valid_ = (allowEmpty_ && text().trimmed().isEmpty()) || number().has_value();
        showValue({});
        markFieldError(this, valid_ ? FieldMark::None : FieldMark::Error);
        setToolTip(valid_ ? QString() : txt("ui.common.notANumber"));
        emit checked(valid_);
        return valid_;
    }
    if (!session_) {
        valid_ = true;
        emit checked(true);
        return true;
    }
    const std::string e = expression();
    if (allowEmpty_ && e.empty()) {
        valid_ = true;
        markFieldError(this, FieldMark::None);
        setToolTip({});
        showValue({});
        emit checked(true);
        return true;
    }
    auto q = api_variables::of(*session_).checkExpression(e, dim_);
    valid_ = bool(q);
    if (q) {
        if (!property("previewMark").isValid()) {
            markFieldError(this, FieldMark::None);
            setToolTip({});
        }
        showValue(isPlainNumber(e) ? QString() : "= " + formatNumber(q->valueInDocUnits));
    } else {
        showValue({});
        markFieldError(this, FieldMark::Error);
        setToolTip(errorText(q.error()));
    }
    emit checked(valid_);
    return valid_;
}

void ExprField::refresh() {
    if (!checkPending()) check();
}

void ExprField::setErrorText(const QString& text) {
    valid_ = false;
    showValue({});
    markFieldError(this, FieldMark::Error);
    setToolTip(text);
}

bool ExprField::anyCheckPending() {
    for (const ExprField* f : fields())
        if (f->checkPending()) return true;
    return false;
}

std::vector<QTimer*> ExprField::pendingCheckTimersForTest() {
    std::vector<QTimer*> v;
    for (const ExprField* f : fields())
        for (const QTimer* t : {&f->typed_, &f->set_})
            if (t->isActive()) v.push_back(const_cast<QTimer*>(t));
    return v;
}

void ExprField::keyPressEvent(QKeyEvent* e) {
    if ((e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) && (session_ || numberOnly_) && !check()) {
        e->accept();
        emit enterRejected(toolTip());
        return;
    }
    if (e->key() == Qt::Key_Escape && escapeReverts_ && text() != focusText_) {
        setText(focusText_);
        selectAll();
        e->accept();
        return;
    }
    QLineEdit::keyPressEvent(e);
}

void ExprField::focusInEvent(QFocusEvent* e) {
    QLineEdit::focusInEvent(e);
    focusText_ = text();
    if (!selectAllOnFocus_) return;
    if (e->reason() == Qt::MouseFocusReason) selectOnRelease_ = true;
    else selectAll();
}

void ExprField::mouseReleaseEvent(QMouseEvent* e) {
    QLineEdit::mouseReleaseEvent(e);
    if (selectOnRelease_ && !hasSelectedText()) selectAll();
    selectOnRelease_ = false;
}

void ExprField::resizeEvent(QResizeEvent* e) {
    QLineEdit::resizeEvent(e);
    layoutValue();
}

void ExprField::showValue(const QString& text) {
    value_->setText(text);
    value_->setVisible(!text.isEmpty());
    layoutValue();
}

void ExprField::layoutValue() {
    if (value_->isHidden()) {
        setTextMargins(0, 0, 0, 0);
        return;
    }
    value_->adjustSize();
    const int w = value_->sizeHint().width();
    value_->setGeometry(width() - w - 4, 0, w, height());
    setTextMargins(0, 0, w + 4, 0);
}

}
