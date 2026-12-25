// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_json/base_json_export.h"

#include "base_error/error.h"

#include <nlohmann/json.hpp>

#include <string>

namespace construe {

using Json = nlohmann::ordered_json;

CONSTRUE_BASE_JSON_API Result<Json> parseJsonStrict(const std::string& text);

CONSTRUE_BASE_JSON_API bool isIntegral(const Json& j);

CONSTRUE_BASE_JSON_API std::string jsonString(const std::string& s);

}
