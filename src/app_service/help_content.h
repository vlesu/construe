// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_service/app_service_export.h"

#include <QIcon>
#include <QString>
#include <QStringList>

#include <vector>

namespace construe::app {

struct HelpCommand {
    QString object;
    QString label;
    QString tooltip;
    QIcon icon;
    QString group;
};

struct HelpTopic {
    QString id;
    QString section;
    QString title;
    QString body;
    bool markdown = false;
    QString anchor;
};

CONSTRUE_APP_SERVICE_API QStringList helpLanguages();
CONSTRUE_APP_SERVICE_API QString helpDirectory();
CONSTRUE_APP_SERVICE_API QString helpGuide(const QString& lang);
CONSTRUE_APP_SERVICE_API QString cleanCommandLabel(const QString& label);
CONSTRUE_APP_SERVICE_API QStringList guideParagraphs(const QString& guide, const QString& label, int limit = 3);
CONSTRUE_APP_SERVICE_API QString helpCommandsHtml(const std::vector<HelpCommand>& commands, const QString& guide, const QString& lang,
                         const QString& title = QString());

CONSTRUE_APP_SERVICE_API QString guideSlug(const QString& heading);
CONSTRUE_APP_SERVICE_API std::vector<HelpTopic> guideTopics(const QString& guide);
CONSTRUE_APP_SERVICE_API QString helpGroupTitle(const QString& group, const QString& lang);
CONSTRUE_APP_SERVICE_API std::vector<HelpTopic> commandTopics(const std::vector<HelpCommand>& commands, const QString& guide, const QString& lang);
CONSTRUE_APP_SERVICE_API QString hotkeysHtml(const QString& lang);
CONSTRUE_APP_SERVICE_API std::vector<HelpTopic> helpTopics(const QString& guide, const std::vector<HelpCommand>& commands, const QString& lang);

}
