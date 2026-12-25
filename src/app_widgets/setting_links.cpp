// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_widgets/setting_links.h"

#include <QLabel>

namespace construe::app {

namespace {
std::function<void(const QString&)>& settingLinkOpener() {
    static std::function<void(const QString&)> opener;
    return opener;
}
const void*& linkOwner() {
    static const void* owner = nullptr;
    return owner;
}
}

QString settingLinkHtml(const QString& message, const QString& key) {
    return QString("<a href=\"setting:%1\">%2</a>").arg(key.toHtmlEscaped(), message.toHtmlEscaped());
}

void setSettingLinkOpener(SettingLinkOpener opener, const void* owner) {
    settingLinkOpener() = std::move(opener);
    linkOwner() = owner;
}
const void* settingLinkOwner() { return linkOwner(); }

bool openSettingLink(const QString& href) {
    if (!href.startsWith("setting:") || !settingLinkOpener()) return false;
    settingLinkOpener()(href.mid(int(qstrlen("setting:"))));
    return true;
}

void enableSettingLinks(QLabel* label) {
    label->setTextInteractionFlags(Qt::LinksAccessibleByMouse | Qt::LinksAccessibleByKeyboard);
    label->setOpenExternalLinks(false);
    QObject::connect(label, &QLabel::linkActivated, label, [](const QString& href) { openSettingLink(href); });
}

}
