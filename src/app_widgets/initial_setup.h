// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_widgets_export.h"

#include "app_widgets/app_settings_api.h"

#include <QLocale>
#include <QString>

#include <vector>

namespace construe::app {

CONSTRUE_APP_WIDGETS_API int initialSetupContentVersion();
inline constexpr const char* INITIAL_SETUP_RECORD = "initialSetup/version";

struct InitialSetupValues {
    QString language;
    QString decimalSeparator;
    QString drawingStandard;
    QString projection;
    QString lengthUnit;
    std::vector<bool> systems;
    bool operator==(const InitialSetupValues&) const = default;
};

CONSTRUE_APP_WIDGETS_API InitialSetupValues initialSetupDefaults(QLocale::Territory territory);

CONSTRUE_APP_WIDGETS_API bool standardAllowsProjectionChoice(const QString& standard);
CONSTRUE_APP_WIDGETS_API bool standardAllowsUnitChoice(const QString& standard);
CONSTRUE_APP_WIDGETS_API QString standardDefaultProjection(const QString& standard);
CONSTRUE_APP_WIDGETS_API QString standardDefaultLengthUnit(const QString& standard);
CONSTRUE_APP_WIDGETS_API QString effectiveProjection(const app_widgets::AppSettings& s);
CONSTRUE_APP_WIDGETS_API QString effectiveLengthUnit(const app_widgets::AppSettings& s);

struct NewDrawingFields {
    std::string standard;
    std::string projection;
};
CONSTRUE_APP_WIDGETS_API NewDrawingFields newDrawingDefinition(const QString& standard, const QString& projection);

CONSTRUE_APP_WIDGETS_API int initialSetupRecordedVersion(const app_widgets::AppSettings& s);
CONSTRUE_APP_WIDGETS_API bool initialSetupNeeded(const app_widgets::AppSettings& s, int contentVersion = initialSetupContentVersion());
CONSTRUE_APP_WIDGETS_API InitialSetupValues initialSetupValues(const app_widgets::AppSettings& s, QLocale::Territory territory);
CONSTRUE_APP_WIDGETS_API void applyInitialSetupValues(app_widgets::AppSettings& s, const InitialSetupValues& v);
CONSTRUE_APP_WIDGETS_API void recordInitialSetupDone(app_widgets::AppSettings& s, int contentVersion = initialSetupContentVersion());

}
