// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "base_json/json.h"
#include "doc/model.h"

#include <string>

namespace construe::api_freeform {

inline Error notFound(const std::string& id) { return Error("API_NOT_FOUND").with("id", id); }
inline Error badArg(const std::string& name) { return Error("API_INVALID_ARGUMENT").with("name", name); }
inline Error unavailable(const std::string& detail) { return Error("API_STATE_UNAVAILABLE").with("detail", detail); }

int insertionIndex(const doc::Element& el);

Result<Json> featureRecord(const Json& def, const std::string& id, const std::string& name, bool suppressed);

Result<doc::Document> applyFeatureRecord(const doc::Document& base, const std::string& id, const Json& fj, int index, bool replace);

}
