// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_widgets_export.h"

#include "app_widgets/expr_field_api.h"
#include "app_widgets/tolerance_edit_api.h"
#include "doc/types.h"

#include <QLineEdit>
#include <QWidget>

#include <optional>
#include <string>

namespace construe::app {

CONSTRUE_APP_WIDGETS_API void markNotDimension(QWidget* field);
CONSTRUE_APP_WIDGETS_API bool isNotDimension(const QWidget* field);

enum class DimensionFieldTolerance { With, Without };

}

namespace construe::app_widgets {

class CONSTRUE_APP_WIDGETS_API DimensionField {
public:
    using Tolerance = app::DimensionFieldTolerance;
    virtual ~DimensionField();
    virtual QWidget* widget() = 0;
    virtual const std::string& param() const = 0;
    virtual void setParam(const std::string& param) = 0;
    virtual QWidget* valueWidget() const = 0;
    virtual ExprField* expr() const = 0;
    virtual ToleranceField* toleranceEdit() const = 0;
    virtual bool hasTolerance() const = 0;
    virtual void setTolerance(const Json* tolerance) = 0;
    virtual std::optional<Json> tolerance() const = 0;
    virtual bool toleranceValid() const = 0;
    virtual void setAngular(bool on) = 0;
    virtual QString toleranceError() const = 0;
    static DimensionField* of(const QWidget* value);
    virtual QMetaObject::Connection onToleranceEdited(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onAcceptRequested(QObject* receiver, std::function<void()> slot) = 0;
};
CONSTRUE_APP_WIDGETS_API DimensionField* createDimensionField(const std::string& param, QWidget* value, DimensionField::Tolerance tolerance = DimensionField::Tolerance::With, QWidget* parent = nullptr);

}
