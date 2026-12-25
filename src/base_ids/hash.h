// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_ids/base_ids_export.h"

#include <cstdint>
#include <string>
#include <span>
#include <string_view>

namespace construe {

CONSTRUE_BASE_IDS_API uint64_t hash64(std::span<const uint8_t> bytes);
CONSTRUE_BASE_IDS_API uint64_t hash64(std::string_view text);

CONSTRUE_BASE_IDS_API uint64_t hashCombine(uint64_t h, uint64_t v);
CONSTRUE_BASE_IDS_API uint64_t hashCombine(uint64_t h, std::string_view v);
CONSTRUE_BASE_IDS_API uint64_t hashCombine(uint64_t h, double v);

CONSTRUE_BASE_IDS_API std::string sha256Hex(std::string_view bytes);

}
