// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/api_export.h"

#include "base_error/error.h"
#include "base_json/json.h"
#include "doc/types.h"

#include <map>
#include <string>

namespace construe::api {

CONSTRUE_API_API Result<std::string> checkedObjectName(const std::string& name);
CONSTRUE_API_API std::set<std::string> localQualifiers(const doc::Document& d);
CONSTRUE_API_API int rewriteInstanceQualifiers(doc::Document& d, const std::map<std::string, std::string>& before);

}
