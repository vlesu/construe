// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/expr_field_api.h"
#include "app_widgets/in_place_value_edit_api.h"

#include <QObject>
#include <QPointF>

#include <functional>
#include <optional>

namespace construe::api {
class Session;
}

namespace construe::app {

class DrawInputEdit {
public:
    DrawInputEdit(api::Session& session, QWidget& host)
        : edit_(app_widgets::createInPlaceValueEdit(
              session, host,
              {[this](const app_widgets::InPlaceValueEdit::Entry&) { return !onAccept || onAccept(); },
               [](const app_widgets::InPlaceValueEdit::Entry&) {},
               [this] {
                   if (onEscape) onEscape();
               }},
              &owner_)) {}
    DrawInputEdit(const DrawInputEdit&) = delete;
    DrawInputEdit& operator=(const DrawInputEdit&) = delete;

    static constexpr int CURSOR_OFFSET_PX = 16;
    app_widgets::ExprField* open(const QString& text, std::optional<expr::Dim> dim, const QPointF& cursor, bool selectAll) {
        return edit_->openValueAt("drawInput", text, dim, cursor + QPointF(CURSOR_OFFSET_PX, CURSOR_OFFSET_PX), selectAll);
    }
    bool finish(bool apply) { return edit_->finish(apply); }
    bool isOpen() const { return edit_->isOpen(); }
    app_widgets::ExprField* editor() const { return edit_->editor(); }
    app_widgets::InPlaceValueEdit& edit() { return *edit_; }

    std::function<bool()> onAccept;
    std::function<void()> onEscape;

private:
    QObject owner_;
    app_widgets::InPlaceValueEdit* edit_;
};

}
