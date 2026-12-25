// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_widgets/in_place_value_edit.h"
#include "app_widgets/expr_input.h"
#include "api/core.h"
#include "api_variables/variables.h"

#include "app_widgets/messages.h"
#include "app_widgets/popup_box.h"
#include "app_widgets/theme.h"

#include <QEvent>
#include <QKeyEvent>
#include <QRegularExpression>

#include <algorithm>

namespace construe::app {

InPlaceValueEdit::InPlaceValueEdit(api::Session& session, QWidget& host, QObject* parent)
    : QObject(parent), session_(session), host_(host) {}

ExprField* InPlaceValueEdit::openValue(const QString& objectName, const QString& text, bool angle, const QRectF& under) {
    return openField(objectName, text, angle ? expr::ANGLE : expr::LENGTH,
                     QPoint(int(under.center().x() - DIM_FIELD_W_PX / 2.0), int(under.bottom() + 2)), true);
}

ExprField* InPlaceValueEdit::openValueAt(const QString& objectName, const QString& text, std::optional<expr::Dim> dim,
                                         const QPointF& at, bool selectAll) {
    return openField(objectName, text, dim, at.toPoint(), selectAll);
}

ExprField* InPlaceValueEdit::openField(const QString& objectName, const QString& text, std::optional<expr::Dim> dim,
                                       QPoint topLeft, bool selectAll) {
    finish(false);
    dim_ = dim;
    auto* e = new ExprField(&host_);
    e->setObjectName(objectName);
    e->setEscapeReverts(false);
    if (dim) e->setChecker(&session_, *dim);
    e->setSelectAllOnFocus(selectAll);
    e->setFixedWidth(DIM_FIELD_W_PX);
    e->setText(text);
    moveInside(e, topLeft);
    e->show();
    e->setFocus();
    if (selectAll) {
        e->selectAll();
    } else {
        e->deselect();
        e->setCursorPosition(int(e->text().size()));
    }
    edit_ = e;
    connect(e, &QLineEdit::returnPressed, this, [this] { finish(true); });
    connect(e, &ExprField::enterRejected, this, &InPlaceValueEdit::hint);
    e->installEventFilter(this);
    return e;
}

ToleranceField* InPlaceValueEdit::openTolerance(const QString& text, bool sizeAllowed, bool angular) {
    if (!edit_) return nullptr;
    auto* t = new ToleranceField(&host_);
    t->setObjectName("dimensionTolerance");
    t->setPlaceholderText(txt("ui.sketch.tolerancePlaceholder"));
    t->setFixedWidth(DIM_TOL_FIELD_W_PX);
    t->setSizeAllowed(sizeAllowed);
    t->setAngular(angular);
    t->setAngleClassAllowed(angular);
    t->setText(text);
    tolShown_ = t->text().trimmed();
    const int pairW = DIM_FIELD_W_PX + 2 + DIM_TOL_FIELD_W_PX;
    if (edit_->x() + pairW > host_.width()) edit_->move(std::max(0, host_.width() - pairW), edit_->y());
    t->move(edit_->x() + DIM_FIELD_W_PX + 2, edit_->y());
    t->show();
    t->installEventFilter(this);
    connect(t, &ToleranceField::acceptRequested, this, [this] { finish(true); });
    connect(t, &ToleranceField::enterRejected, this, &InPlaceValueEdit::hint);
    tol_ = t;
    return t;
}

void InPlaceValueEdit::closeFields() {
    if (edit_) {
        edit_->hide();
        edit_->deleteLater();
    }
    if (tol_) {
        tol_->hide();
        tol_->deleteLater();
    }
    edit_ = nullptr;
    tol_ = nullptr;
}

bool InPlaceValueEdit::finish(bool apply) {
    if (!edit_) return true;
    ExprField* e = edit_;
    Entry in;
    if (apply && tol_ && tol_->text().trimmed() != tolShown_) {
        if (!tol_->valid()) {
            tol_->setFocus();
            emit hint(tol_->error());
            return false;
        }
        in.toleranceChanged = true;
        in.tolerance = tol_->tolerance();
    }
    in.value = e->expression();
    if (allowName_) {
        static const QRegularExpression named(QStringLiteral("^\\s*([A-Za-z_][A-Za-z0-9_]*)\\s*=(?!=)(.*)$"));
        if (const auto m = named.match(e->text()); m.hasMatch()) {
            in.name = m.captured(1).toStdString();
            in.value = normalizeExprInput(m.captured(2).trimmed());
        }
    }
    if (apply && !in.value.empty() && dim_) {
        auto check = api_variables::of(session_).checkExpression(in.value, *dim_);
        if (!check) {
            e->check();
            emit hint(errorText(check.error()));
            return false;
        }
        in.entered = check->value;
    }
    in.text = e->text().trimmed();
    if (apply && !accept(in)) return false;
    if (edit_ != e) return true;
    closeFields();
    host_.setFocus();
    if (apply) commit(in);
    return true;
}

bool InPlaceValueEdit::eventFilter(QObject* o, QEvent* ev) {
    if ((o == edit_ || (tol_ && o == tol_)) && ev->type() == QEvent::KeyPress) {
        const int k = static_cast<QKeyEvent*>(ev)->key();
        if (k == Qt::Key_Escape) {
            finish(false);
            escaped();
            return true;
        }
        if (k == Qt::Key_Return || k == Qt::Key_Enter) {
            o->event(ev);
            ev->accept();
            return true;
        }
        if ((k == Qt::Key_Tab || k == Qt::Key_Backtab) && tol_) {
            QLineEdit* next = o == edit_ ? static_cast<QLineEdit*>(tol_) : static_cast<QLineEdit*>(edit_);
            next->setFocus();
            next->selectAll();
            return true;
        }
    }
    return QObject::eventFilter(o, ev);
}

}
