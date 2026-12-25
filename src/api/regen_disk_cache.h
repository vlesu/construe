// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/api_export.h"
#include "base_json/json.h"
#include "doc/types.h"
#include "regen/rebuild.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "regen/assembly_model.h"
#include "base_geom/approx.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "kernel/operation_params.h"
#include "kernel/projection.h"
#include "kernel/shape.h"
#include "regen/names.h"
#include "kernel/history.h"
#include "kernel/kernel_fwd.h"
#include "sheet/sheet_fwd.h"
#include "sketch/projection.h"
#include "sketch/result.h"
#include "regen/part_model.h"

#include <cstdint>
#include <optional>
#include <string>

namespace construe::api {

CONSTRUE_API_API uint32_t regenDiskCacheFormat();
inline constexpr uint64_t REGEN_DISK_CACHE_MAX_BYTES = uint64_t(1) << 30;

CONSTRUE_API_API std::string documentCacheKeyText(const kernel::Kernel& k, const doc::Document& d, const regen::LinkMap& links,
                                 const std::string& selfPath);
CONSTRUE_API_API uint64_t documentCacheKey(const kernel::Kernel& k, const doc::Document& d, const regen::LinkMap& links,
                          const std::string& selfPath);
CONSTRUE_API_API std::string cacheFilePath(const std::string& dir, uint64_t key);

CONSTRUE_API_API std::string encodeCacheFile(uint64_t key, const std::string& payload);
CONSTRUE_API_API Result<std::string> decodeCacheFile(uint64_t key, const std::string& bytes);

}
