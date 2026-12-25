// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_mcp/api_mcp_export.h"
#include "base_json/json.h"

#include <cstddef>
#include <optional>
#include <string>

namespace construe::api_mcp {

inline constexpr std::size_t LIST_LIMIT = 20;
inline constexpr std::size_t RESPONSE_LIMIT = 20000;
inline constexpr int NUMBER_DIGITS = 7;
inline constexpr std::size_t BINARY_MIN = 512;
inline constexpr std::size_t ANSWERS_KEPT = 8;

CONSTRUE_API_MCP_API Json prepared(const Json& value, bool binary);
CONSTRUE_API_MCP_API double rounded(double v);
CONSTRUE_API_MCP_API std::size_t measure(const Json& value, std::size_t cap);
CONSTRUE_API_MCP_API bool fits(const Json& value, std::size_t limit = RESPONSE_LIMIT);
CONSTRUE_API_MCP_API std::optional<Json> part(const Json& root, const std::string& path, std::size_t offset,
                                              std::size_t limit = RESPONSE_LIMIT);
CONSTRUE_API_MCP_API Json clipped(const Json& value, std::size_t limit = RESPONSE_LIMIT);
CONSTRUE_API_MCP_API std::string utf8Prefix(const std::string& text, std::size_t bytes);

}
