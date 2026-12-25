// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "base_json/json.h"
#include "doc/model.h"

#include <string>
#include <utility>
#include <vector>

namespace construe::api_sketch {

Result<std::pair<doc::Document, std::string>> insertSketchFeature(const doc::Document& d, const Json& plane,
                                                                  const std::vector<Json>& aux);

Result<doc::Document> applyFeatureJson(const doc::Document& d, const std::string& id, const Json& fj, int index, bool replace);
int insertionIndex(const doc::Element& el);

doc::Document replaceFeature(doc::Document d, const doc::Feature& f);

}
