// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_widgets_export.h"

#include "font/font.h"

#include <QTextEdit>
#include <QToolButton>
#include <QWidget>

#include <string>
#include <utility>
#include <vector>

class QHBoxLayout;
class QTextDocument;

namespace construe::app {

CONSTRUE_APP_WIDGETS_API std::pair<std::string, std::vector<font::StyleSpan>> textWithStyles(const QTextDocument& d);
CONSTRUE_APP_WIDGETS_API void setTextWithStyles(QTextDocument& d, const std::string& text, const std::vector<font::StyleSpan>& styles);
CONSTRUE_APP_WIDGETS_API std::vector<std::string> blockAligns(const QTextDocument& d);
CONSTRUE_APP_WIDGETS_API void setBlockAligns(QTextDocument& d, const std::vector<std::string>& aligns);

}

namespace construe::app_widgets {

class CONSTRUE_APP_WIDGETS_API RichTextField {
public:
    virtual ~RichTextField();
    virtual QWidget* widget() = 0;
    virtual QTextEdit* edit() const = 0;
    virtual QToolButton* symbolsButton() const = 0;
    virtual std::pair<std::string, std::vector<font::StyleSpan>> value() const = 0;
    virtual void setValue(const std::string& text, const std::vector<font::StyleSpan>& styles) = 0;
    virtual void enableAlignment() = 0;
    virtual std::vector<std::string> aligns() const = 0;
    virtual void setAligns(const std::vector<std::string>& aligns) = 0;
    virtual void setMinimumTextWidth(int px) = 0;
    virtual void fitHeight() = 0;
    virtual QMetaObject::Connection onHeightChanged(QObject* receiver, std::function<void()> slot) = 0;
};
CONSTRUE_APP_WIDGETS_API RichTextField* createRichTextField(const QString& textName, const QString& prefix, QWidget* parent = nullptr);

}
