// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/text_box_api.h"
#include "base_geom/math.h"
#include "font/font.h"
#include "sketch/data.h"
#include "app_widgets/expr_field.h"
#include "app_widgets/popup_box.h"
#include "app_widgets/rich_text_field.h"
#include <QCheckBox>
#include <QComboBox>
#include <QLineEdit>
#include <QPushButton>
#include <QTextEdit>
#include <QToolButton>
#include <functional>
#include <string>
#include <vector>

namespace construe::app {

class TextBox : public PopupBox, public app_widgets::TextBox {
    Q_OBJECT
public:
    QFrame* widget() override { return this; }
    QMetaObject::Connection onAccepted(QObject* receiver, std::function<void(const TextBox::Values&)> slot) override;
    using Values = TextBoxValues;
    TextBox(api::Session& session, QWidget* parent);
    void open(const QPoint& at, const Values& v);
    QTextEdit* textField() const { return text_; }

signals:
    void accepted(const TextBox::Values& v);

protected:
    void acceptBox() override { accept(); }
    void cancelBox() override;
    bool eventFilter(QObject* o, QEvent* e) override;

private:
    void accept();
    void placeAt(QPoint p);
    api::Session& session_;
    RichTextField* field_;
    QTextEdit* text_;
    ExprField *height_, *angle_;
    QComboBox* font_;
    QComboBox* align_;
    QCheckBox* kerning_;
    QCheckBox* styleFiles_;
    QCheckBox* exactCurves_;
    QCheckBox* fallbackFonts_;
    int fallbackVersion_ = font::textFallbackVersion();
    QPushButton* ok_;
};

}
