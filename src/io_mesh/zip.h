// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "io_mesh/io_mesh_export.h"

#include <string>
#include <utility>
#include <vector>

namespace construe::exchange {

CONSTRUE_IO_MESH_API std::string zipStored(const std::vector<std::pair<std::string, std::string>>& parts);
CONSTRUE_IO_MESH_API Result<std::vector<std::pair<std::string, std::string>>> unzip(const std::string& bytes);
CONSTRUE_IO_MESH_API Result<std::string> inflateRaw(const std::string& data);

}
