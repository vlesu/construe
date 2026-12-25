// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_widgets_export.h"

#include <QFrame>
#include <QPoint>
#include <QString>

class QWidget;

namespace construe::app {

CONSTRUE_APP_WIDGETS_API QPoint placeInside(const QWidget* w, QPoint p);
CONSTRUE_APP_WIDGETS_API void moveInside(QWidget* w, QPoint p);
enum class FieldMark { None, Error, Warning };
inline constexpr const char* FIELD_MARK_PROPERTY = "construeFieldMark";
CONSTRUE_APP_WIDGETS_API void markFieldError(QWidget* field, FieldMark mark);
CONSTRUE_APP_WIDGETS_API void markFieldError(QWidget* field, bool error);
CONSTRUE_APP_WIDGETS_API QString fieldMarkStyle(const QWidget* field, FieldMark mark);

class CONSTRUE_APP_WIDGETS_API PopupBox : public QFrame {
    Q_OBJECT
public:
    PopupBox(const QString& objectName, QWidget* parent);

protected:
    void openAt(QPoint p);
    virtual void acceptBox() = 0;
    virtual void cancelBox() = 0;
    void keyPressEvent(QKeyEvent* e) override;
};

}
