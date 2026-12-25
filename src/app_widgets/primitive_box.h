// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/primitive_box_api.h"
#include "app_widgets/expr_field.h"
#include "app_widgets/popup_box.h"
#include <QComboBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <string>

namespace construe::app {

class PrimitiveBox : public PopupBox, public app_widgets::PrimitiveBox {
    Q_OBJECT
public:
    QFrame* widget() override { return this; }
    QMetaObject::Connection onAccepted(QObject* receiver, std::function<void()> slot) override;
    QMetaObject::Connection onCancelled(QObject* receiver, std::function<void()> slot) override;
    QMetaObject::Connection onUnlinkRequested(QObject* receiver, std::function<void()> slot) override;
    using Values = PrimitiveBoxValues;
    explicit PrimitiveBox(QWidget* parent);
    void open(const QPoint& at, const Values& v);
    Values values() const;
    void markError(const std::string& name);

signals:
    void accepted();
    void cancelled();
    void unlinkRequested();

protected:
    void acceptBox() override { emit accepted(); }
    void cancelBox() override { emit cancelled(); }

private:
    Values values_;
    QLabel* title_;
    QFormLayout* form_;
    QSpinBox* count_;
    QComboBox* kind_;
    ExprField *d1_, *d2_;
};

}
