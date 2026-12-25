// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "regen/regen_export.h"

#include <string>

namespace construe::regen {

CONSTRUE_REGEN_API const char* moduleKey();
CONSTRUE_REGEN_API void setModuleKeyForTest(const char* key);
CONSTRUE_REGEN_API std::string codeKeys();

}
