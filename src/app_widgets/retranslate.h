// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_widgets_export.h"

#include <QString>

namespace construe::app {

CONSTRUE_APP_WIDGETS_API QString retranslatedText(const QString& s, const QString& from, const QString& to);

CONSTRUE_APP_WIDGETS_API void retranslateWidgets(const QString& from, const QString& to);

}
