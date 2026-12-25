// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "sheet/sheet_export.h"

namespace construe::sheet {

CONSTRUE_SHEET_API const char* moduleKey();
CONSTRUE_SHEET_API void setModuleKeyForTest(const char* key);

}
