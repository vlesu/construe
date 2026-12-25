// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_widgets/panel_message.h"

#include "app_widgets/messages.h"
#include "app_widgets/setting_links.h"
#include "app_widgets/theme.h"

namespace construe::app {

PanelMessage::PanelMessage(const QString& objectName, QWidget* parent) : QLabel(parent) {
    setObjectName(objectName);
    setWordWrap(true);
    setTextFormat(Qt::PlainText);
    enableSettingLinks(this);
    hide();
}

void PanelMessage::setMessage(const QString& text, Kind kind) {
    kind_ = kind;
    setTextFormat(text.startsWith("<a href=\"setting:") ? Qt::RichText : Qt::PlainText);
    setStyleSheet(kind == Kind::Error     ? QString("color: %1").arg(COLOR_ERROR_TEXT.color.name())
                  : kind == Kind::Warning ? QString("background: %1; color: %2;").arg(COLOR_WARNING_BANNER_BG.color.name(), COLOR_DIM.color.name())
                                          : QString());
    setText(text);
    setVisible(!text.isEmpty());
}

const std::map<std::string, QString>& settingMessages() {
    static const std::map<std::string, QString> m = {
        {"ui.library.empty", "library/directories"},
        {"ui.solution.empty", "library/directories"},
        {"ui.library.noUserFolder", "library/userDirectory"},
        {"ui.import.tolerance", "import/healTolerance"},
        {"ui.initialSetup.later", "ui/language"},
    };
    return m;
}

QString settingMessage(const std::string& key, const std::map<std::string, QString>& subst) {
    const QString t = text(key, subst);
    const auto it = settingMessages().find(key);
    return it == settingMessages().end() ? t : settingLinkHtml(t, it->second);
}

}
