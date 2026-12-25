// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "base_json/json.h"
#include "doc/schema.h"
#include "doc/unknown_fields.h"

#include <cstddef>
#include <string>

namespace construe::doc {

struct SchemaAccess {
    static const Schema::Impl& impl(const Schema& s);
};

Status validateElement(const Schema& schema, const Json& element, const std::string& path, const std::string& collection = {},
                       size_t record = 0);

UnknownFields extractUnknown(const Schema& schema, Json& tree);

void normalizeFeatureIntegers(const Schema& schema, Json& tree);

}
