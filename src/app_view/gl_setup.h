// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_view/app_view_export.h"

namespace construe::app {

CONSTRUE_APP_VIEW_API void configureBeforeApplication(bool testMode);

CONSTRUE_APP_VIEW_API bool glVersionNeedsSoftware(const char* glVersion);
CONSTRUE_APP_VIEW_API bool shouldAutoSwitchToSoftwareGl(bool testMode, bool qtOpenGlSet, const char* probedVersion);
CONSTRUE_APP_VIEW_API const char* glAutoSoftwareVersion();
CONSTRUE_APP_VIEW_API const char* probeDesktopGlVersion();

}
