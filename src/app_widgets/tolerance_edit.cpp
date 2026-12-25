// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_widgets/tolerance_edit.h"

#include "app_widgets/decimal_input.h"
#include "app_widgets/messages.h"
#include "app_widgets/popup_box.h"
#include "app_widgets/theme.h"
#include "pmi/pmi.h"
#include "api_annotations/annotations.h"

#include <QAction>
#include <QKeyEvent>
#include <QMenu>
#include <QPainter>
#include <QPixmap>

namespace construe::app {

namespace {

QIcon arrowIcon(const QColor& c) {
    QPixmap pm(12, 12);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(c);
    p.drawPolygon(QPolygonF({QPointF(2, 4), QPointF(10, 4), QPointF(6, 9)}));
    return QIcon(pm);
}

}

ToleranceEdit::ToleranceEdit(QWidget* parent) : QLineEdit(parent) {
    arrow_ = addAction(arrowIcon(palette().color(QPalette::Text)), QLineEdit::TrailingPosition);
    arrow_->setObjectName("toleranceList");
    arrow_->setToolTip(txt("ui.tolerance.listTip"));
    connect(arrow_, &QAction::triggered, this, &ToleranceEdit::showList);
}

void ToleranceEdit::showList() {
    if (menu_) menu_->close();
    auto* m = new QMenu(this);
    m->setObjectName("toleranceListMenu");
    m->setAttribute(Qt::WA_DeleteOnClose);
    auto group = [&](const char* title, const std::vector<std::string>& fields) {
        m->addSection(txt(title));
        for (const auto& f : fields) {
            const QString q = QString::fromStdString(f);
            QAction* a = m->addAction(q);
            a->setObjectName("toleranceField_" + q);
            connect(a, &QAction::triggered, this, [this, q] { pick(q); });
        }
    };
    group("ui.tolerance.listHole", api_annotations::Annotations::standardFields(true));
    group("ui.tolerance.listShaft", api_annotations::Annotations::standardFields(false));
    for (QAction* a : m->actions())
        if (!a->isSeparator() && a->text() == text().trimmed()) m->setActiveAction(a);
    menu_ = m;
    m->popup(mapToGlobal(QPoint(0, height())));
}

void ToleranceEdit::pick(const QString& field) {
    setText(field);
    emit textEdited(field);
    setFocus();
    selectAll();
}

void ToleranceEdit::keyPressEvent(QKeyEvent* e) {
    if (e->key() == Qt::Key_F4 || (e->key() == Qt::Key_Down && (e->modifiers() & Qt::AltModifier))) {
        showList();
        e->accept();
        return;
    }
    QLineEdit::keyPressEvent(e);
}

ToleranceField::ToleranceField(QWidget* parent) : ToleranceEdit(parent) {
    installDecimalInput(this, DecimalMode::Number);
    connect(this, &QLineEdit::textChanged, this, [this] {
        check();
        emit toleranceEdited();
    });
}

QString ToleranceField::record(const Json& tolerance, bool angular) {
    QString t = QString::fromStdString(pmi::toleranceSuffix(tolerance, std::nullopt, angular)).trimmed();
    if (tolerance.contains("field") && tolerance.value("showDeviations", false)) t += "()";
    return t;
}

void ToleranceField::setTolerance(const Json* tolerance) {
    const QString t = tolerance ? record(*tolerance, angular_) : QString();
    {
        const QSignalBlocker b(this);
        setText(t);
    }
    check();
}

std::optional<Json> ToleranceField::tolerance() const {
    if (!valid_) return std::nullopt;
    auto r = api_annotations::Annotations::parseTolerance(text().toStdString(), angular_);
    if (!r || !*r) return std::nullopt;
    return **r;
}

void ToleranceField::setRequired(bool on) {
    required_ = on;
    check();
}

void ToleranceField::setSizeAllowed(bool on) {
    sizeAllowed_ = on;
    check();
}

void ToleranceField::setTipKey(const char* key) {
    tipKey_ = key;
    if (valid_) setToolTip(txt(key));
}

void ToleranceField::markError(const QString& text) {
    valid_ = false;
    error_ = text;
    showError(true);
}

void ToleranceField::setAngular(bool on) {
    angular_ = on;
    listAction()->setVisible(!on);
    check();
}

void ToleranceField::setAngleClassAllowed(bool on) {
    angleClassAllowed_ = on;
    check();
}

void ToleranceField::check() {
    auto r = api_annotations::Annotations::parseTolerance(text().toStdString(), angular_);
    if (!r) error_ = errorText(r.error());
    else if (!*r && required_) error_ = txt("ui.tolerance.empty");
    else if (*r && (*r)->contains("field") && !sizeAllowed_) error_ = txt("ui.tolerance.fieldNeedsSize");
    else if (*r && pmi::angleClassFit(**r) && !angleClassAllowed_) error_ = txt("ui.tolerance.angleClassSketchOnly");
    else error_.clear();
    valid_ = error_.isEmpty();
    showError(!valid_);
}

void ToleranceField::showError(bool on) {
    markFieldError(this, on ? FieldMark::Error : FieldMark::None);
    setToolTip(on ? error_ : tipKey_ ? QString(txt(tipKey_)) : QString());
}

void ToleranceField::keyPressEvent(QKeyEvent* e) {
    if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) {
        check();
        if (!valid_) {
            e->accept();
            emit enterRejected(error_);
            return;
        }
        emit acceptRequested();
    }
    ToleranceEdit::keyPressEvent(e);
}

}
