// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_service/app_service_export.h"

#include <QString>

namespace construe::app {

CONSTRUE_APP_SERVICE_API void installLogFile(const QString& dataDir);
CONSTRUE_APP_SERVICE_API void installCrashHandler(const QString& dataDir);

}
