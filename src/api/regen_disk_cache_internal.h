// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/regen_disk_cache.h"
#include "base_error/error.h"
#include "kernel/kernel_fwd.h"
#include "regen/rebuild.h"

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace construe::api {

using CacheSections = std::vector<std::pair<std::string, std::string>>;
struct CacheContent {
    regen::CacheEntries entries;
    CacheSections sections;
};

std::string encodeCacheContainer(uint64_t key, const std::string& records, const CacheSections& sections);
Result<std::pair<std::string, CacheSections>> decodeCacheContainer(uint64_t key, const std::string& bytes);

Result<std::string> encodeEmbeddedCache(const kernel::Kernel& k, uint64_t key, const regen::CacheEntries& entries,
                                        const CacheSections& sections);
Result<CacheContent> decodeEmbeddedCache(const kernel::Kernel& k, const std::string& base64, uint64_t key);

std::optional<CacheContent> loadCacheFile(const kernel::Kernel& k, const std::string& dir, uint64_t key);
void storeCacheFile(const kernel::Kernel& k, const std::string& dir, uint64_t key, const regen::CacheEntries& entries,
                    const CacheSections& sections, uint64_t maxBytes);

inline constexpr uint32_t REGEN_DISK_CACHE_FORMAT = 29;

inline constexpr uint32_t GEOMETRY_CACHE_SECTIONS_FORMAT = 0x10000 + REGEN_DISK_CACHE_FORMAT;

}
