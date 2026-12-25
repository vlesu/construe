// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_widgets_export.h"

#include "app_widgets/expr_field_api.h"
#include "app_widgets/popup_box.h"

#include <QComboBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>

#include <string>

namespace construe::app {

struct PrimitiveBoxValues {
    bool star = false;
    bool slot = false;
    int count = 6;
    bool inscribed = true;
    QString d1, d2;
};

}

namespace construe::app_widgets {

class CONSTRUE_APP_WIDGETS_API PrimitiveBox {
public:
    using Values = app::PrimitiveBoxValues;
    virtual ~PrimitiveBox();
    virtual QFrame* widget() = 0;
    virtual void open(const QPoint& at, const Values& v) = 0;
    virtual Values values() const = 0;
    virtual void markError(const std::string& name) = 0;
    virtual QMetaObject::Connection onAccepted(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onCancelled(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onUnlinkRequested(QObject* receiver, std::function<void()> slot) = 0;
};
CONSTRUE_APP_WIDGETS_API PrimitiveBox* createPrimitiveBox(QWidget* parent);

}
