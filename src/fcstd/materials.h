// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_json/json.h"
#include "fcstd/fcstd_export.h"

#include <optional>
#include <string>

namespace construe::fcstd {

CONSTRUE_FCSTD_API std::optional<Json> freecadLibraryCard(const std::string& uuid);
CONSTRUE_FCSTD_API Json freecadCardMaterial(const Json& card);
CONSTRUE_FCSTD_API std::optional<std::string> freecadCardOf(const Json& material);

}
