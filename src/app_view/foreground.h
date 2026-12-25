// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_view/app_view_export.h"

#include <QStringList>

class QWidget;

namespace construe::app {

CONSTRUE_APP_VIEW_API void bringToFront(QWidget* w);

CONSTRUE_APP_VIEW_API void cloakWindow(QWidget* w);
CONSTRUE_APP_VIEW_API void installTestWindowCloak();

CONSTRUE_APP_VIEW_API QStringList shownTopLevelWindows(const QWidget* keep);
CONSTRUE_APP_VIEW_API void closeOtherTopLevelWindows(const QWidget* keep);

}
