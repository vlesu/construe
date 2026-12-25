// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/rich_text_field_api.h"
#include "font/font.h"
#include <QTextEdit>
#include <QToolButton>
#include <QWidget>
#include <string>
#include <utility>
#include <vector>

namespace construe::app {

class RichTextField : public QWidget, public app_widgets::RichTextField {
    Q_OBJECT
public:
    QWidget* widget() override { return this; }
    QMetaObject::Connection onHeightChanged(QObject* receiver, std::function<void()> slot) override;
    RichTextField(const QString& textName, const QString& prefix, QWidget* parent = nullptr);
    QTextEdit* edit() const { return text_; }
    QToolButton* symbolsButton() const { return symbols_; }
    std::pair<std::string, std::vector<font::StyleSpan>> value() const { return textWithStyles(*text_->document()); }
    void setValue(const std::string& text, const std::vector<font::StyleSpan>& styles);
    void enableAlignment();
    std::vector<std::string> aligns() const { return blockAligns(*text_->document()); }
    void setAligns(const std::vector<std::string>& aligns);
    void setMinimumTextWidth(int px);
    void fitHeight();

signals:
    void heightChanged();

protected:
    bool eventFilter(QObject* o, QEvent* e) override;

private:
    void applyStyle(int which, bool on);
    void syncStyleButtons();
    void applyAlign(Qt::Alignment a);
    int maxHeight() const;
    QTextEdit* text_;
    QToolButton *bold_, *italic_, *underline_;
    QToolButton* symbols_;
    QToolButton *alignLeft_ = nullptr, *alignCenter_ = nullptr, *alignRight_ = nullptr;
    QHBoxLayout* styleRow_;
    QString prefix_;
    QWidget* grip_;
    int manualHeight_ = 0;
    QPoint gripFrom_;
    int gripHeight0_ = 0, gripWidth0_ = 0;
};

}
