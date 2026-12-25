// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "appearance/appearance_export.h"

#include <cstdint>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace construe::appearance {

struct Image {
    int width = 0, height = 0;
    std::vector<uint8_t> rgba;
};

CONSTRUE_APPEARANCE_API Result<Image> decodePng(std::string_view data);
CONSTRUE_APPEARANCE_API std::optional<std::pair<int, int>> pngSize(std::string_view data);

CONSTRUE_APPEARANCE_API std::optional<std::vector<uint8_t>> zlibInflate(std::string_view data);

}
