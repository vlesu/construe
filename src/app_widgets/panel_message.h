// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/panel_message_api.h"
#include <QLabel>
#include <QString>
#include <map>
#include <string>

namespace construe::app {

class PanelMessage : public QLabel, public app_widgets::PanelMessage {
    Q_OBJECT
public:
    QLabel* widget() override { return this; }
    using Kind = PanelMessageKind;
    explicit PanelMessage(const QString& objectName, QWidget* parent = nullptr);
    void setMessage(const QString& text, Kind kind = Kind::Error);
    void clearMessage() { setMessage({}); }
    Kind kind() const { return kind_; }

private:
    Kind kind_ = Kind::Error;
};

}
