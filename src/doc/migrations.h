// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_json/json.h"
#include "doc/doc_export.h"

#include <vector>

namespace construe::doc {

struct Migration {
    int from = 0;
    const char* name = "";
    const char* summary = "";
    void (*apply)(Json&) = nullptr;
};

CONSTRUE_DOC_API const std::vector<Migration>& migrations();

CONSTRUE_DOC_API void migrateToCurrent(Json& j);

CONSTRUE_DOC_API void migrateLegacyFeatures(Json& j);

CONSTRUE_DOC_API void migrateSheetSettings(Json& j);
CONSTRUE_DOC_API void migrateDuplicateOwnedCuts(Json& j);

CONSTRUE_DOC_API void migrateTwoSidedExtrudeSides(Json& j);

}
