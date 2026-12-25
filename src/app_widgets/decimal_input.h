// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_widgets_export.h"

#include <QChar>
#include <QString>

class QComboBox;
class QLineEdit;

namespace construe::app {

enum class DecimalMode {
    Expression,
    Number,
};

CONSTRUE_APP_WIDGETS_API QChar separatorForSetting(const QString& setting, const QString& language);
CONSTRUE_APP_WIDGETS_API QChar uiDecimalSeparator();
CONSTRUE_APP_WIDGETS_API QString fixDecimalText(const QString& text, DecimalMode mode, QChar sep);
CONSTRUE_APP_WIDGETS_API QString withUiSeparator(QString text);

CONSTRUE_APP_WIDGETS_API void installDecimalInput(QLineEdit* field, DecimalMode mode);
CONSTRUE_APP_WIDGETS_API void installDecimalInput(QComboBox* editableCombo, DecimalMode mode);
CONSTRUE_APP_WIDGETS_API void reapplyDecimalInputs();

}
