// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_service/app_service_export.h"

#include <functional>
#include <string>

class QLabel;

namespace construe::app_widgets {
class AppSettings;
}

namespace construe::app_service {

CONSTRUE_APP_SERVICE_API int initialSetupVersion();
CONSTRUE_APP_SERVICE_API bool initialSetupNeeded(const app_widgets::AppSettings& settings, int contentVersion);
CONSTRUE_APP_SERVICE_API void applyInitialSetupDefaults(app_widgets::AppSettings& settings, int territory);
CONSTRUE_APP_SERVICE_API void recordInitialSetupDone(app_widgets::AppSettings& settings, int contentVersion);
CONSTRUE_APP_SERVICE_API std::string effectiveLengthUnit(const app_widgets::AppSettings& settings);
struct NewDrawingFields {
    std::string standard;
    std::string projection;
};
CONSTRUE_APP_SERVICE_API NewDrawingFields newDrawingDefinition(const std::string& standard,
                                                               const std::string& projection);

using SettingLinkOpener = std::function<void(const std::string& key)>;
CONSTRUE_APP_SERVICE_API void setSettingLinkOpener(SettingLinkOpener opener, const void* owner = nullptr);
CONSTRUE_APP_SERVICE_API const void* settingLinkOwner();
CONSTRUE_APP_SERVICE_API void enableSettingLinks(QLabel* label);

CONSTRUE_APP_SERVICE_API std::string unitsStatusText(const std::string& lengthUnit, const std::string& angleUnit);
CONSTRUE_APP_SERVICE_API std::string cleanCommandLabel(const std::string& label);

CONSTRUE_APP_SERVICE_API int updateStartDelayMs();
CONSTRUE_APP_SERVICE_API bool updateUrlOverridden();
CONSTRUE_APP_SERVICE_API std::string runningAppImage();

}
