// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_json/json.h"

#include <optional>
#include <set>
#include <string>
#include <vector>

namespace construe::api::catalog {

using Json = construe::Json;

const Json& notes();
const Json& definitions();
const Json& resolved(const Json& schema);
std::set<std::string> referencedDefinitions(const Json& schema);
Json definitionsOf(const Json& schema);
std::string withoutReferences(const std::string& text);
void dropReferences(Json& schema);
void annotateUnits(Json& schema, const std::string& owner);

struct Mismatch {
    std::string path;
    std::string detail;
    std::vector<std::string> allowed;
};
std::optional<Mismatch> mismatch(const Json& schema, const Json& value, const std::string& path = "");

Json expandSetup(const Json& setup);

}
