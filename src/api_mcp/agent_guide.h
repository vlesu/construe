// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_mcp/api_mcp_export.h"

#include <string>
#include <vector>

namespace construe::api_mcp {

CONSTRUE_API_MCP_API std::string guide(const std::string& topic = {});
CONSTRUE_API_MCP_API std::string guideAnswer(const std::string& topic);
CONSTRUE_API_MCP_API std::vector<std::string> guideTopics();

}
