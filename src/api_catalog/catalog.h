// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "base_json/json.h"

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace construe::api {
class Session;
}

namespace construe::api::catalog {

using Json = construe::Json;

inline constexpr int VERSION_MAJOR = 9;
inline constexpr int VERSION_MINOR = 28;
std::string version();

struct CallOptions {
    std::optional<std::uint64_t> expectRevision;
};

Json call(Session& session, const std::string& name, const Json& params, const CallOptions& options = {});
std::optional<Json> callMeta(const std::string& name, const Json& params);

std::vector<std::string> names();
std::optional<Json> describe(const std::string& name);
std::optional<Json> entry(const std::string& name);
Json schema();
Json excluded();
bool compatible(const std::string& required);
Json errorToJson(const Error& e);
Error errorFromJson(const Json& j, const std::string& path = "");
Json exampleOf(const Json& typeSchema);

std::vector<std::pair<std::string, std::string>> filePaths(const std::string& name, const Json& params);

std::vector<std::pair<std::string, size_t>> areas();
std::string firstLine(const std::string& text);
struct DefinitionKind {
    std::string kind;
    std::string description;
    Json schema;
};
std::vector<DefinitionKind> kindsOf(const Json& schema);
std::string definitionParam(const std::string& name);
Result<Json> describeForAgent(const std::string& name, const std::string& kind);

}
