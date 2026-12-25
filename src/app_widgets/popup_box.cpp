// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_widgets/popup_box.h"

#include "app_widgets/theme.h"

#include <QKeyEvent>

#include <algorithm>

namespace construe::app {

QPoint placeInside(const QWidget* w, QPoint p) {
    if (const QWidget* pw = w->parentWidget()) {
        p.setX(std::clamp(p.x(), 0, std::max(0, pw->width() - w->width())));
        p.setY(std::clamp(p.y(), 0, std::max(0, pw->height() - w->height())));
    }
    return p;
}

void moveInside(QWidget* w, QPoint p) { w->move(placeInside(w, p)); }

QString fieldMarkStyle(const QWidget* field, FieldMark mark) {
    if (mark == FieldMark::None) return {};
    const char* cls = field->inherits("QLineEdit") ? "QLineEdit"
                      : field->inherits("QComboBox") ? "QComboBox"
                      : field->inherits("QAbstractSpinBox") ? "QAbstractSpinBox"
                      : field->inherits("QTextEdit") ? "QTextEdit"
                      : field->inherits("QPlainTextEdit") ? "QPlainTextEdit" : "QWidget";
    return QString("%1 { border: %2px solid %3; }")
        .arg(cls)
        .arg(FIELD_MARK_BORDER_PX)
        .arg((mark == FieldMark::Error ? COLOR_ERROR : COLOR_WARNING).color.name());
}

void markFieldError(QWidget* field, FieldMark mark) {
    field->setProperty(FIELD_MARK_PROPERTY, int(mark));
    field->setStyleSheet(fieldMarkStyle(field, mark));
}

PopupBox::PopupBox(const QString& objectName, QWidget* parent) : QFrame(parent) {
    setObjectName(objectName);
    setFrameShape(QFrame::StyledPanel);
    setAutoFillBackground(true);
}

void PopupBox::openAt(QPoint p) {
    adjustSize();
    moveInside(this, p);
    show();
    raise();
}

void PopupBox::keyPressEvent(QKeyEvent* e) {
    if (e->key() == Qt::Key_Escape) {
        cancelBox();
        return;
    }
    if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) {
        if (isVisible()) acceptBox();
        return;
    }
    QFrame::keyPressEvent(e);
}

void markFieldError(QWidget* field, bool error) { markFieldError(field, error ? FieldMark::Error : FieldMark::None); }

}
