// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_json/json.h"
#include "doc/types.h"
#include "kernel/kernel_fwd.h"

#include <string>

namespace construe::api {

inline constexpr int SEAM_NAMES_SCHEMA_VERSION = 8;

int fileSchemaVersion(const std::string& path);

int migrateSeamNames(const kernel::Kernel& k, doc::Document& d);

}
