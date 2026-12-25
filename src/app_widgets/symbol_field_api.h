// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_widgets_export.h"

#include <QLineEdit>
#include <QString>

#include <functional>
#include <vector>

class QMenu;
class QToolButton;
class QWidget;

namespace construe::app {

struct InscriptionSymbol {
    const char* id;
    const char* text;
    const char* label;
};
CONSTRUE_APP_WIDGETS_API const std::vector<InscriptionSymbol>& inscriptionSymbols();
inline constexpr const char* INSCRIPTION_FIELD_PROPERTY = "inscriptionField";
inline constexpr const char* SYMBOL_ARROW_NAME = "symbolArrow";
inline constexpr const char* SYMBOL_MENU_NAME = "symbolMenu";

CONSTRUE_APP_WIDGETS_API void fillSymbolMenu(QMenu* menu, const std::function<void(const QString&)>& insert);

}

namespace construe::app_widgets {

class CONSTRUE_APP_WIDGETS_API SymbolLineEdit {
public:
    virtual ~SymbolLineEdit();
    virtual QLineEdit* widget() = 0;
    virtual void insertSymbol(const QString& s) = 0;
    virtual QToolButton* arrowButton() const = 0;
    virtual QMenu* symbolMenu() const = 0;
};
CONSTRUE_APP_WIDGETS_API SymbolLineEdit* createSymbolLineEdit(QWidget* parent = nullptr);

}
