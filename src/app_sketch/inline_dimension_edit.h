// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/expr_field_api.h"
#include "app_widgets/in_place_value_edit_api.h"
#include "app_widgets/tolerance_edit_api.h"
#include "base_error/error.h"

#include <QObject>
#include <QRectF>
#include <QString>

#include <array>
#include <optional>
#include <string>

namespace construe::api {
class Session;
}

namespace construe::app {

class InlineDimensionEdit : public QObject {
    Q_OBJECT
public:
    using Entry = app_widgets::InPlaceValueEdit::Entry;
    InlineDimensionEdit(api::Session& session, QWidget& host, QObject* parent = nullptr);

    void open(const std::string& constraintId, const std::string& original, bool angle, const QRectF& under,
              const std::optional<std::array<double, 2>>& weakLabel = std::nullopt);
    bool finish(bool apply) { return edit_->finish(apply); }
    bool isOpen() const { return edit_->isOpen(); }
    app_widgets::ExprField* editor() const { return edit_->editor(); }
    app_widgets::ToleranceField* toleranceEditor() const { return edit_->toleranceEditor(); }

signals:
    void applied();
    void hint(const QString& text);
    void commandFailed(const construe::Error& e, const QString& text = QString());

private:
    api::Session& session_;
    app_widgets::InPlaceValueEdit* edit_;
    void commit(const Entry& entry);
    std::string constraint_;
    std::string original_;
    QString shownText_;
    bool angle_ = false;
    bool weak_ = false;
    std::string offsetGroup_;
    std::optional<std::array<double, 2>> weakLabel_;
    std::string sketch_;
    std::optional<std::string> tolExisting_;
    std::optional<std::string> name_;
    void applyValue(const std::string& value, double entered);
};

}
