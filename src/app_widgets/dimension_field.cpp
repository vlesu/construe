// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_widgets/dimension_field.h"

#include "app_widgets/messages.h"
#include "app_widgets/panel_header.h"
#include "app_widgets/theme.h"

#include <QHBoxLayout>

namespace construe::app {

DimensionField::DimensionField(const std::string& param, QWidget* value, Tolerance tolerance, QWidget* parent)
    : QWidget(parent), param_(param), value_(value) {
    setObjectName("dimensionField");
    auto* l = new QHBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(2);
    l->addWidget(value, 1);
    setFocusProxy(value);
    if (tolerance == Tolerance::Without) return;
    tol_ = new ToleranceField;
    tol_->setObjectName("dimensionTolerance");
    tol_->setPlaceholderText(txt("ui.sketch.tolerancePlaceholder"));
    tol_->setTipKey("ui.feature.toleranceTip");
    tol_->setFixedWidth(DIM_TOL_FIELD_W_PX);
    tol_->setProperty(PanelHeader::PANEL_OWN_ENTER, true);
    l->addWidget(tol_);
    connect(tol_, &ToleranceField::toleranceEdited, this, &DimensionField::toleranceEdited);
    connect(tol_, &ToleranceField::acceptRequested, this, &DimensionField::acceptRequested);
}

void DimensionField::setTolerance(const Json* tolerance) {
    if (tol_) return tol_->setTolerance(tolerance);
    kept_ = tolerance ? std::optional<Json>(*tolerance) : std::nullopt;
}

void DimensionField::setAngular(bool on) {
    if (!tol_ || tol_->angular() == on) return;
    const bool valid = tol_->valid();
    const std::optional<Json> shown = tol_->tolerance();
    tol_->setAngular(on);
    if (valid && shown) tol_->setTolerance(&*shown);
}

DimensionField* DimensionField::of(const QWidget* value) {
    return value ? qobject_cast<DimensionField*>(value->parentWidget()) : nullptr;
}

void markNotDimension(QWidget* field) { field->setProperty("construeNotDimension", true); }
bool isNotDimension(const QWidget* field) { return field && field->property("construeNotDimension").toBool(); }

}
