// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_widgets_export.h"

#include "app_widgets/commands_table.h"

#include <QKeySequence>
#include <QList>
#include <QString>
#include <QStringList>

#include <functional>
#include <map>
#include <string>
#include <string_view>

namespace construe::app {

CONSTRUE_APP_WIDGETS_API const CommandSpec* commandSpec(std::string_view objectName);
CONSTRUE_APP_WIDGETS_API QString commandTitle(const CommandSpec& c, const QString& lang = QString());
CONSTRUE_APP_WIDGETS_API int commandVariantCount(const CommandSpec& c);
CONSTRUE_APP_WIDGETS_API QString commandVariantTitle(const CommandSpec& c, int variant, const QString& lang = QString());
CONSTRUE_APP_WIDGETS_API QString commandFullTitle(const CommandSpec& c, const QString& lang = QString());
CONSTRUE_APP_WIDGETS_API QString commandKey(const CommandSpec& c);
CONSTRUE_APP_WIDGETS_API bool macKeyLabels();
CONSTRUE_APP_WIDGETS_API void setMacKeyLabelsForTest(bool on);
CONSTRUE_APP_WIDGETS_API QString keyLabel(const QString& key, bool mac = macKeyLabels());
CONSTRUE_APP_WIDGETS_API QString macKeyText(const QString& text);
CONSTRUE_APP_WIDGETS_API QString commandSystemKey(const CommandSpec& c, bool mac);
CONSTRUE_APP_WIDGETS_API void setCommandKeyOverrides(std::map<std::string, QString, std::less<>> keys);
CONSTRUE_APP_WIDGETS_API QString commandEffectiveKey(const CommandSpec& c);
CONSTRUE_APP_WIDGETS_API QString commandEffectiveKeyOf(std::string_view object, const QString& fallback);
CONSTRUE_APP_WIDGETS_API QList<QKeySequence> commandShortcuts(const CommandSpec& c);
CONSTRUE_APP_WIDGETS_API QString commandKeyLabel(const CommandSpec& c);
CONSTRUE_APP_WIDGETS_API QString commandMenuText(const CommandSpec& c, const QString& lang = QString());
CONSTRUE_APP_WIDGETS_API QString commandTooltip(const CommandSpec& c, const QString& lang = QString());
CONSTRUE_APP_WIDGETS_API QString commandParent(const CommandSpec& c);
CONSTRUE_APP_WIDGETS_API QString commandHelpSection(const CommandSpec& c, const QString& lang);
CONSTRUE_APP_WIDGETS_API QString guideSectionIn(const QString& sectionRu, const QString& lang);
CONSTRUE_APP_WIDGETS_API QStringList commandSearchWords(const CommandSpec& c);

}
