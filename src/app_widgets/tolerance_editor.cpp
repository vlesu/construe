// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_widgets/tolerance_editor.h"

#include "app_widgets/dialog_buttons.h"
#include "app_widgets/messages.h"
#include "app_widgets/theme.h"
#include "pmi/pmi.h"
#include "api_annotations/annotations.h"

#include <QFormLayout>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace construe::app {

ToleranceEditor::ToleranceEditor(QWidget* parent) : QWidget(parent) {
    auto* form = new QFormLayout(this);
    form->setContentsMargins(0, 0, 0, 0);
    field_ = new ToleranceField;
    field_->setObjectName("tolField");
    field_->setRequired(true);
    field_->setPlaceholderText(txt("ui.sketch.tolerancePlaceholder"));
    field_->setTipKey("ui.feature.toleranceTip");
    form->addRow(txt("ui.common.tolerance"), field_);
    setFocusProxy(field_);
    preview_ = new QLabel;
    preview_->setObjectName("tolPreview");
    preview_->setWordWrap(true);
    form->addRow(preview_);
    connect(field_, &QLineEdit::textEdited, this, [this] { fieldTouched_ = true; });
    connect(field_, &ToleranceField::toleranceEdited, this, [this] {
        updatePreview();
        emit changed();
    });
}

void ToleranceEditor::load(const Json& fit, bool sizeAllowed, std::optional<double> nominal, const QString& label, bool angular) {
    nominal_ = nominal;
    label_ = label;
    {
        const QSignalBlocker b(field_);
        field_->setAngular(angular);
        field_->setAngleClassAllowed(angular);
        field_->setSizeAllowed(sizeAllowed);
        if (fit.contains("field") || fit.contains("upper") || pmi::angleClassFit(fit)) field_->setTolerance(&fit);
        else field_->setText(sizeAllowed ? QString("H7") : QString());
    }
    field_->setSizeAllowed(sizeAllowed);
    fieldTouched_ = fit.contains("field") || fit.contains("upper") || pmi::angleClassFit(fit);
    updatePreview();
}

void ToleranceEditor::setNominal(std::optional<double> nominal, const QString& label) {
    nominal_ = nominal;
    label_ = label;
    updatePreview();
}

void ToleranceEditor::suggestField(bool hole) {
    if (fieldTouched_) return;
    {
        const QSignalBlocker b(field_);
        field_->setText(hole ? "H7" : "h6");
    }
    field_->setSizeAllowed(true);
    updatePreview();
}

std::optional<Json> ToleranceEditor::tolerance(QString* error) const {
    if (auto t = field_->tolerance()) return t;
    if (error) *error = field_->error();
    return std::nullopt;
}

void ToleranceEditor::updatePreview() {
    QString err;
    const auto t = tolerance(&err);
    if (!t) {
        preview_->setStyleSheet(QString("color: %1").arg(COLOR_ERROR_TEXT.color.name()));
        preview_->setText(err);
        return;
    }
    std::optional<pmi::Deviations> d;
    if (t->contains("field")) {
        if (nominal_) {
            auto r = api_annotations::Annotations::fitDeviations((*t)["field"].get<std::string>(), *nominal_);
            if (!r) {
                preview_->setStyleSheet(QString("color: %1").arg(COLOR_ERROR_TEXT.color.name()));
                preview_->setText(errorText(r.error()));
                return;
            }
            d = *r;
        }
    } else if (pmi::angleClassFit(*t)) {
        if (angleLength_) {
            auto r = api_annotations::Annotations::angleClassDeviations((*t)["angleClass"].get<int>(), t->value("angleLayout", std::string("symmetric")), *angleLength_);
            if (!r) {
                preview_->setStyleSheet(QString("color: %1").arg(COLOR_ERROR_TEXT.color.name()));
                preview_->setText(errorText(r.error()));
                return;
            }
            d = *r;
        }
    } else {
        d = pmi::Deviations{(*t)["upper"].get<double>(), (*t)["lower"].get<double>()};
    }
    preview_->setStyleSheet(QString());
    const bool angular = field_->angular();
    QString text = label_ + QString::fromStdString(pmi::toleranceSuffix(*t, d, angular));
    auto dev = [angular](double v) {
        if (!angular) return QString::fromStdString(pmi::formatDeviation(v));
        const std::string b = api_annotations::Annotations::angleText(v, true);
        return QString::fromStdString(v > 0 && b != "0\xC2\xB0" ? "+" + b : b);
    };
    if (d) text += QString(": %1 / %2").arg(dev(d->upper), dev(d->lower));
    preview_->setText(text);
}

ToleranceBox::ToleranceBox(QWidget* parent) : PopupBox("toleranceBox", parent) {
    auto* col = new QVBoxLayout(this);
    auto* title = new QLabel(txt("ui.common.sizeTolerance"));
    QFont f = title->font();
    f.setBold(true);
    title->setFont(f);
    col->addWidget(title);
    editor_ = new ToleranceEditor;
    col->addWidget(editor_);
    connect(editor_->field(), &ToleranceField::enterRejected, this, [this](const QString& e) { error_->setText(e); });
    error_ = new QLabel;
    error_->setStyleSheet(QString("color: %1").arg(COLOR_ERROR_TEXT.color.name()));
    error_->setWordWrap(true);
    col->addWidget(error_);
    auto* buttons = new DialogButtons("tolOk", "tolCancel");
    ok_ = buttons->ok();
    cancel_ = buttons->cancel();
    remove_ = buttons->addAction(txt("ui.tolerance.remove"), "tolRemove");
    col->addWidget(buttons);
    connect(buttons, &DialogButtons::accepted, this, [this] { accept(); });
    connect(remove_, &QPushButton::clicked, this, [this] {
        hide();
        emit removed();
    });
    connect(buttons, &DialogButtons::cancelled, this, [this] { hide(); });
    hide();
}

void ToleranceBox::open(const QPoint& at, const Json& fit, bool exists, bool sizeAllowed, std::optional<double> nominal,
                        const QString& label, bool angular) {
    editor_->load(fit, sizeAllowed, nominal, label, angular);
    remove_->setVisible(exists);
    error_->clear();
    openAt(at);
    editor_->field()->setFocus();
    editor_->field()->selectAll();
}

void ToleranceBox::accept() {
    QString err;
    const auto t = editor_->tolerance(&err);
    if (!t) {
        error_->setText(err);
        return;
    }
    hide();
    emit accepted(*t);
}

}
