// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_net/api_net_export.h"
#include "base_error/error.h"
#include "base_json/json.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace construe::api {
class Session;
}

namespace construe::api_net {

using Json = construe::Json;

CONSTRUE_API_NET_API Result<Json> find(const Json& params);
CONSTRUE_API_NET_API void setInterfaceWords(std::map<std::string, std::vector<std::string>> words);
CONSTRUE_API_NET_API std::vector<std::string> requests();
CONSTRUE_API_NET_API std::string errorHint(const std::string& code);
CONSTRUE_API_NET_API Json metrics(api::Session& session);
CONSTRUE_API_NET_API std::optional<std::string> absolutePath(const std::string& path, const std::string& documentFolder);
CONSTRUE_API_NET_API int64_t nowMs();

}
