// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/dimension_field_api.h"
#include "app_widgets/expr_field.h"
#include "app_widgets/tolerance_edit.h"
#include "doc/types.h"
#include <QLineEdit>
#include <QWidget>
#include <optional>
#include <string>

namespace construe::app {

class DimensionField : public QWidget, public app_widgets::DimensionField {
    Q_OBJECT
public:
    QWidget* widget() override { return this; }
    QMetaObject::Connection onToleranceEdited(QObject* receiver, std::function<void()> slot) override;
    QMetaObject::Connection onAcceptRequested(QObject* receiver, std::function<void()> slot) override;
    using Tolerance = DimensionFieldTolerance;
    DimensionField(const std::string& param, QWidget* value, Tolerance tolerance = Tolerance::With, QWidget* parent = nullptr);

    const std::string& param() const { return param_; }
    void setParam(const std::string& param) { param_ = param; }
    QWidget* valueWidget() const { return value_; }
    ExprField* expr() const { return qobject_cast<ExprField*>(value_); }
    ToleranceField* toleranceEdit() const { return tol_; }
    bool hasTolerance() const { return tol_ != nullptr; }

    void setTolerance(const Json* tolerance);
    std::optional<Json> tolerance() const { return tol_ ? tol_->tolerance() : kept_; }
    bool toleranceValid() const { return !tol_ || tol_->valid(); }
    void setAngular(bool on);
    QString toleranceError() const { return tol_ ? tol_->error() : QString(); }

    static DimensionField* of(const QWidget* value);

signals:
    void toleranceEdited();
    void acceptRequested();

private:
    std::string param_;
    QWidget* value_;
    ToleranceField* tol_ = nullptr;
    std::optional<Json> kept_;
};

}
