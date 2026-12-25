// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_widgets_export.h"

#include "app_widgets/expr_input.h"
#include "app_widgets/popup_box.h"
#include "app_widgets/tolerance_edit_api.h"
#include "base_json/json.h"

#include <QLabel>
#include <QPushButton>
#include <QWidget>

#include <optional>

namespace construe::app {

}

namespace construe::app_widgets {

class CONSTRUE_APP_WIDGETS_API ToleranceEditor {
public:
    virtual ~ToleranceEditor();
    virtual QWidget* widget() = 0;
    virtual void load(const Json& fit, bool sizeAllowed, std::optional<double> nominal, const QString& label, bool angular = false) = 0;
    virtual void setNominal(std::optional<double> nominal, const QString& label) = 0;
    virtual void setAngleLength(std::optional<double> length) = 0;
    virtual void suggestField(bool hole) = 0;
    virtual std::optional<Json> tolerance(QString* error) const = 0;
    virtual ToleranceField* field() const = 0;
    virtual QMetaObject::Connection onChanged(QObject* receiver, std::function<void()> slot) = 0;
};
CONSTRUE_APP_WIDGETS_API ToleranceEditor* createToleranceEditor(QWidget* parent = nullptr);

class CONSTRUE_APP_WIDGETS_API ToleranceBox {
public:
    virtual ~ToleranceBox();
    virtual QFrame* widget() = 0;
    virtual void open(const QPoint& at, const Json& fit, bool exists, bool sizeAllowed, std::optional<double> nominal, const QString& label, bool angular = false) = 0;
    virtual ToleranceEditor* editor() const = 0;
    virtual QMetaObject::Connection onAccepted(QObject* receiver, std::function<void(const Json&)> slot) = 0;
    virtual QMetaObject::Connection onRemoved(QObject* receiver, std::function<void()> slot) = 0;
};
CONSTRUE_APP_WIDGETS_API ToleranceBox* createToleranceBox(QWidget* parent);

}
