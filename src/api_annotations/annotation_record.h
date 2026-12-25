// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "base_json/json.h"
#include "doc/model.h"

#include <string>

namespace construe::api_annotations {

Result<doc::Document> applyElementRecord(const doc::Document& base, const std::string& collection, const Json& record,
                                         bool replace, std::string* recordPath);

Error recordError(const Error& e, const std::string& recordPath);

}
