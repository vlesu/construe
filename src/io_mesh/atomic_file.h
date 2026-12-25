// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "io_mesh/io_mesh_export.h"

#include <string>

namespace construe::exchange {

CONSTRUE_IO_MESH_API Status writeFileAtomic(const std::string& path, const std::string& bytes);

}
