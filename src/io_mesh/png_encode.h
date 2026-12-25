// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "io_mesh/io_mesh_export.h"

#include <cstdint>
#include <string>
#include <vector>

namespace construe::exchange {

CONSTRUE_IO_MESH_API std::string encodePng(int width, int height, const std::vector<uint8_t>& rgba);

}
