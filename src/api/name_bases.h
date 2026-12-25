// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/api_export.h"
#include "base_json/json.h"

#include <map>
#include <string>
#include <vector>

namespace construe::api {

CONSTRUE_API_API std::vector<std::string> nameBaseKeys();
CONSTRUE_API_API const std::map<std::string, std::string>& builtinNameBases();
CONSTRUE_API_API void setNameBases(std::map<std::string, std::string> table);
CONSTRUE_API_API std::string featureNameBaseKey(const Json& definition);
CONSTRUE_API_API std::string featureCutBaseKey(const Json& definition);

}
