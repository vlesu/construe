// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_widgets/text_box.h"
#include "app_widgets/decimal_input.h"
#include "api/core.h"
#include "api_variables/variables.h"

#include "app_widgets/dialog_buttons.h"
#include "app_widgets/expr_input.h"
#include "app_widgets/messages.h"
#include "app_widgets/theme.h"
#include "font/font.h"
#include "api_drawing/presentation.h"

#include <QFontMetrics>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QTextBlock>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextDocument>
#include <QVBoxLayout>

#include <array>
#include <cmath>

namespace construe::app {

TextBox::TextBox(api::Session& session, QWidget* parent) : PopupBox("textEditor", parent), session_(session) {
    auto* col = new QVBoxLayout(this);
    auto* form = new QFormLayout;
    col->addLayout(form);
    field_ = new RichTextField("textValue", "text");
    field_->setMinimumTextWidth(TEXT_EDIT_MIN_WIDTH_PX);
    text_ = field_->edit();
    text_->installEventFilter(this);
    connect(field_, &RichTextField::heightChanged, this, [this] {
        if (isVisible()) placeAt(pos());
    });
    form->addRow(txt("ui.common.text"), field_);
    font_ = new QComboBox;
    font_->setObjectName("textFont");
    form->addRow(txt("ui.common.font"), font_);
    height_ = new ExprField;
    height_->setObjectName("textHeight");
    form->addRow(txt("ui.common.height"), height_);
    angle_ = new ExprField;
    angle_->setObjectName("textAngle");
    for (ExprField* f : {height_, angle_}) {
        f->setNumberOnly();
        f->setEscapeReverts(false);
    }
    form->addRow(txt("ui.common.angle"), angle_);
    align_ = new QComboBox;
    align_->setObjectName("textAlign");
    align_->addItem(txt("ui.text.alignLeft"), QString());
    align_->addItem(txt("ui.text.alignCenter"), QStringLiteral("center"));
    align_->addItem(txt("ui.text.alignRight"), QStringLiteral("right"));
    form->addRow(txt("ui.text.align"), align_);
    kerning_ = new QCheckBox(txt("ui.text.kerning"));
    kerning_->setObjectName("textKerning");
    form->addRow(QString(), kerning_);
    styleFiles_ = new QCheckBox(txt("ui.text.styleFiles"));
    styleFiles_->setObjectName("textStyleFiles");
    styleFiles_->setToolTip(txt("ui.text.styleFilesTip"));
    form->addRow(QString(), styleFiles_);
    exactCurves_ = new QCheckBox(txt("ui.text.exactCurves"));
    exactCurves_->setObjectName("textExactCurves");
    exactCurves_->setToolTip(txt("ui.text.exactCurvesTip"));
    form->addRow(QString(), exactCurves_);
    fallbackFonts_ = new QCheckBox(txt("ui.text.fallbackFonts"));
    fallbackFonts_->setObjectName("textFallbackFonts");
    fallbackFonts_->setToolTip(txt("ui.text.fallbackFontsTip"));
    form->addRow(QString(), fallbackFonts_);
    auto* buttons = new DialogButtons("textOk", QString());
    ok_ = buttons->ok();
    ok_->setToolTip("OK (Ctrl+Enter)");
    col->addWidget(buttons);
    connect(buttons, &DialogButtons::accepted, this, [this] { accept(); });
    hide();
}

bool TextBox::eventFilter(QObject* o, QEvent* e) {
    if (o == text_ && e->type() == QEvent::ShortcutOverride) {
        auto* k = static_cast<QKeyEvent*>(e);
        const bool enter = k->key() == Qt::Key_Return || k->key() == Qt::Key_Enter;
        const bool ctrl = k->modifiers() & Qt::ControlModifier;
        if (ctrl && enter) {
            e->accept();
            return true;
        }
        if (k->key() == Qt::Key_Escape) {
            e->accept();
            cancelBox();
            return true;
        }
    }
    if (o == text_ && e->type() == QEvent::KeyPress) {
        auto* k = static_cast<QKeyEvent*>(e);
        const bool enter = k->key() == Qt::Key_Return || k->key() == Qt::Key_Enter;
        if (enter && (k->modifiers() & Qt::ControlModifier)) {
            accept();
            return true;
        }
        if (k->key() == Qt::Key_Escape) {
            cancelBox();
            return true;
        }
    }
    return PopupBox::eventFilter(o, e);
}

void TextBox::open(const QPoint& at, const Values& v) {
    const auto u = api_variables::of(session_).units();
    font_->clear();
    for (const auto& n : api_drawing::Presentation::fonts()) font_->addItem(QString::fromStdString(n));
    int fi = font_->findText(QString::fromStdString(v.font));
    if (fi < 0 && !v.font.empty()) {
        font_->addItem(QString::fromStdString(v.font));
        fi = font_->count() - 1;
    }
    if (fi < 0) fi = font_->findText(QString::fromStdString(api_drawing::Presentation::defaultFont()));
    font_->setCurrentIndex(std::max(fi, 0));
    field_->setValue(v.text, v.styles);
    height_->setText(plainNumber(v.heightMm / expr::lengthFactor(u.length)));
    angle_->setText(plainNumber(v.angleRad / expr::angleFactor(u.angle)));
    align_->setCurrentIndex(std::max(0, align_->findData(QString::fromStdString(v.align == "left" ? std::string() : v.align))));
    kerning_->setChecked(v.kerning);
    styleFiles_->setChecked(v.styleFiles);
    exactCurves_->setChecked(v.exactCurves);
    fallbackVersion_ = v.fallbackFonts;
    fallbackFonts_->setChecked(false);
    fallbackFonts_->setVisible(v.fallbackFonts <= 0);
    for (QWidget* f : {static_cast<QWidget*>(text_), static_cast<QWidget*>(height_), static_cast<QWidget*>(angle_)}) markFieldError(f, false);
    openAt(at + QPoint(12, 12));
    field_->fitHeight();
    text_->setFocus();
    text_->selectAll();
}

void TextBox::placeAt(QPoint p) {
    adjustSize();
    moveInside(this, p);
}

void TextBox::accept() {
    const auto u = api_variables::of(session_).units();
    bool ok = true;
    Values v;
    auto [plain, spans] = textWithStyles(*text_->document());
    v.text = plain;
    v.styles = spans;
    v.font = font_->currentText().toStdString();
    v.align = align_->currentData().toString().toStdString();
    v.kerning = kerning_->isChecked();
    v.styleFiles = styleFiles_->isChecked();
    v.exactCurves = exactCurves_->isChecked();
    v.fallbackFonts = fallbackVersion_ > 0 ? fallbackVersion_ : fallbackFonts_->isChecked() ? font::textFallbackVersion() : 0;
    if (QString::fromStdString(plain).trimmed().isEmpty()) markFieldError(text_, true), ok = false;
    const auto hv = height_->number(), av = angle_->number();
    const bool okH = hv.has_value(), okA = av.has_value();
    const double h = hv.value_or(0) * expr::lengthFactor(u.length);
    const double a = av.value_or(0) * expr::angleFactor(u.angle);
    if (!okH || !(h > 0)) markFieldError(height_, true), ok = false;
    if (!okA) markFieldError(angle_, true), ok = false;
    if (!ok) return;
    v.heightMm = h;
    v.angleRad = a;
    hide();
    emit accepted(v);
}

void TextBox::cancelBox() {
    hide();
    if (parentWidget()) parentWidget()->setFocus();
}

}
