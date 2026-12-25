// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/api_export.h"

#include "base_json/json.h"
#include "doc/types.h"

#include <string>

namespace construe::api {

CONSTRUE_API_API void convertUnitless(std::string& text, doc::ExprDim dim, const std::string& fromLength, const std::string& fromAngle,
                     const std::string& toLength, const std::string& toAngle);

CONSTRUE_API_API void convertUnitless(std::string& text, doc::ExprDim dim, const doc::Document& from, const doc::Document& to);

}
