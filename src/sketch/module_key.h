// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "sketch/sketch_export.h"

namespace construe::sketch {

CONSTRUE_SKETCH_API const char* moduleKey();
CONSTRUE_SKETCH_API void setModuleKeyForTest(const char* key);

}
