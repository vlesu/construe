// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_widgets_export.h"

#include <QString>

#include <optional>
#include <string>

namespace construe::app {

CONSTRUE_APP_WIDGETS_API std::string normalizeExprInput(const QString& text);

CONSTRUE_APP_WIDGETS_API bool isPlainNumber(const std::string& normalized);

CONSTRUE_APP_WIDGETS_API std::optional<double> parseDecimal(const QString& text);

}
