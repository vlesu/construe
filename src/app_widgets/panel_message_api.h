// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_widgets_export.h"

#include <QLabel>
#include <QString>

#include <map>
#include <string>

namespace construe::app {

CONSTRUE_APP_WIDGETS_API const std::map<std::string, QString>& settingMessages();
CONSTRUE_APP_WIDGETS_API QString settingMessage(const std::string& key, const std::map<std::string, QString>& subst = {});

enum class PanelMessageKind { Error, Warning, Info };

}

namespace construe::app_widgets {

class CONSTRUE_APP_WIDGETS_API PanelMessage {
public:
    using Kind = app::PanelMessageKind;
    virtual ~PanelMessage();
    virtual QLabel* widget() = 0;
    virtual void setMessage(const QString& text, Kind kind = Kind::Error) = 0;
    virtual void clearMessage() = 0;
    virtual Kind kind() const = 0;
};
CONSTRUE_APP_WIDGETS_API PanelMessage* createPanelMessage(const QString& objectName, QWidget* parent = nullptr);

}
