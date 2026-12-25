// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_widgets_export.h"

#include <QString>

#include <functional>

class QLabel;

namespace construe::app {

CONSTRUE_APP_WIDGETS_API QString settingLinkHtml(const QString& message, const QString& key);
using SettingLinkOpener = std::function<void(const QString& key)>;
CONSTRUE_APP_WIDGETS_API void setSettingLinkOpener(SettingLinkOpener opener, const void* owner = nullptr);
CONSTRUE_APP_WIDGETS_API const void* settingLinkOwner();
CONSTRUE_APP_WIDGETS_API bool openSettingLink(const QString& href);
CONSTRUE_APP_WIDGETS_API void enableSettingLinks(QLabel* label);

}
