// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_features/api_features_export.h"

#include "base_error/error.h"
#include "base_json/json.h"
#include "elastic/elastic.h"

#include <string>

namespace construe::api_features {

CONSTRUE_API_FEATURES_API std::string wireName(elastic::Wire w);
CONSTRUE_API_FEATURES_API std::string endsName(elastic::Ends e);
CONSTRUE_API_FEATURES_API Json paramsJson(const elastic::Params& p);
CONSTRUE_API_FEATURES_API Result<elastic::Params> paramsOf(const Json& j);
CONSTRUE_API_FEATURES_API Json springJson(const elastic::Spring& s);
CONSTRUE_API_FEATURES_API Json stateJson(const elastic::State& s);
CONSTRUE_API_FEATURES_API Json variantJson(const elastic::Variant& v);
CONSTRUE_API_FEATURES_API Result<elastic::Variant> variantOf(const Json& j);
CONSTRUE_API_FEATURES_API Result<elastic::Requirement> requirementOf(const Json& j);

}
