// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_widgets/decimal_input.h"

#include "base_util/number_format.h"

#include <QComboBox>
#include <QLineEdit>
#include <QPointer>
#include <QRegularExpression>
#include <QValidator>

#include <vector>

namespace construe::app {

namespace {

class DecimalValidator : public QValidator {
public:
    DecimalValidator(DecimalMode mode, QObject* parent) : QValidator(parent), mode_(mode) {}
    DecimalMode mode() const { return mode_; }
    State validate(QString& input, int&) const override {
        input = fixDecimalText(input, mode_, uiDecimalSeparator());
        return Acceptable;
    }

private:
    DecimalMode mode_;
};

std::vector<QPointer<QLineEdit>>& installed() {
    static std::vector<QPointer<QLineEdit>> all;
    return all;
}

}

QChar separatorForSetting(const QString& setting, const QString& language) {
    if (setting == "comma") return ',';
    if (setting == "point") return '.';
    return language == "ru" ? QChar(',') : QChar('.');
}

QChar uiDecimalSeparator() { return QChar::fromLatin1(displayDecimalSeparator()); }

QString fixDecimalText(const QString& text, DecimalMode mode, QChar sep) {
    if (mode == DecimalMode::Expression) {
        static const QRegularExpression number(
            QStringLiteral("^\\s*(=\\s*)?[+\\-\\x{2212}]?(\\d+([.,]\\d*)?|[.,]\\d+)([eE][+-]?\\d*)?\\s*(mm|cm|m|in|ft|deg|rad)?\\s*$"));
        if (!number.match(text).hasMatch()) return text;
    }
    QString out = text;
    for (QChar& c : out)
        if (c == '.' || c == ',') c = sep;
    return out;
}

QString withUiSeparator(QString text) {
    const QChar sep = uiDecimalSeparator();
    if (sep != '.') text.replace('.', sep);
    return text;
}

void installDecimalInput(QLineEdit* field, DecimalMode mode) {
    if (!field) return;
    field->setValidator(new DecimalValidator(mode, field));
    auto& all = installed();
    std::erase_if(all, [](const QPointer<QLineEdit>& p) { return p.isNull(); });
    all.emplace_back(field);
    const QString fixed = fixDecimalText(field->text(), mode, uiDecimalSeparator());
    if (fixed != field->text()) field->setText(fixed);
}

void installDecimalInput(QComboBox* editableCombo, DecimalMode mode) {
    if (editableCombo && editableCombo->lineEdit()) installDecimalInput(editableCombo->lineEdit(), mode);
}

void reapplyDecimalInputs() {
    auto& all = installed();
    std::erase_if(all, [](const QPointer<QLineEdit>& p) { return p.isNull(); });
    for (const auto& p : all) {
        const auto* v = dynamic_cast<const DecimalValidator*>(p->validator());
        if (!v) continue;
        const QString fixed = fixDecimalText(p->text(), v->mode(), uiDecimalSeparator());
        if (fixed == p->text()) continue;
        const int pos = p->cursorPosition();
        p->setText(fixed);
        p->setCursorPosition(pos);
    }
}

}
