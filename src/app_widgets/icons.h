// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_widgets_export.h"

#include <QIcon>
#include <QString>

#include <string>

namespace construe::app {

CONSTRUE_APP_WIDGETS_API QIcon commandIcon(const QString& name);
CONSTRUE_APP_WIDGETS_API QString featureIconName(const std::string& type, const std::string& mode = {});
enum class FeatureIconLook { Plain, Suppressed, Warning, Error };
CONSTRUE_APP_WIDGETS_API QIcon featureIcon(const std::string& type, const std::string& mode = {}, FeatureIconLook look = FeatureIconLook::Plain);
CONSTRUE_APP_WIDGETS_API QString constraintSymbol(const QString& type);
CONSTRUE_APP_WIDGETS_API QIcon appIcon();
inline constexpr int APP_ICON_SIZES[] = {16, 24, 32, 48, 64, 128, 256};

}
