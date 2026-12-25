// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_util/base_util_export.h"

#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace construe {

CONSTRUE_BASE_UTIL_API std::string u8str(const std::filesystem::path& p);
CONSTRUE_BASE_UTIL_API std::filesystem::path u8path(const std::string& s);
CONSTRUE_BASE_UTIL_API std::string fileNameU8(const std::string& p);
CONSTRUE_BASE_UTIL_API std::string fileStem(const std::string& p);

CONSTRUE_BASE_UTIL_API std::vector<std::string> splitPathList(const std::string& s, char sep = ';');

CONSTRUE_BASE_UTIL_API std::optional<std::string> readFileBytes(const std::filesystem::path& p);

CONSTRUE_BASE_UTIL_API std::string absoluteU8(const std::string& p);
CONSTRUE_BASE_UTIL_API std::string relativeU8(const std::string& path, const std::string& base);

CONSTRUE_BASE_UTIL_API std::vector<std::pair<std::string, std::filesystem::path>> sortedSubdirs(const std::filesystem::path& dir);

}
