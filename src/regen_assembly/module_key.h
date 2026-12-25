// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "regen_assembly/regen_assembly_export.h"

namespace construe::regen_assembly {

CONSTRUE_REGEN_ASSEMBLY_API const char* moduleKey();
CONSTRUE_REGEN_ASSEMBLY_API void setModuleKeyForTest(const char* key);

}
