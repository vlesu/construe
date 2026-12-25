// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_catalog/api_catalog_export.h"
#include "base_error/error.h"
#include "base_json/json.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace construe::api {
class Session;
}

namespace construe::api_catalog {

CONSTRUE_API_CATALOG_API std::string version();
CONSTRUE_API_CATALOG_API int versionMajor();
CONSTRUE_API_CATALOG_API int versionMinor();
CONSTRUE_API_CATALOG_API bool compatible(const std::string& required);

struct CallOptions {
    std::optional<std::uint64_t> expectRevision;
};

CONSTRUE_API_CATALOG_API Json call(api::Session& session, const std::string& name, const Json& params,
                                   const CallOptions& options = {});
CONSTRUE_API_CATALOG_API std::optional<Json> callMeta(const std::string& name, const Json& params);

CONSTRUE_API_CATALOG_API std::vector<std::string> names();
CONSTRUE_API_CATALOG_API std::optional<Json> describe(const std::string& name);
CONSTRUE_API_CATALOG_API std::optional<Json> entry(const std::string& name);
CONSTRUE_API_CATALOG_API Json schema();
CONSTRUE_API_CATALOG_API Json excluded();
CONSTRUE_API_CATALOG_API Json expandSetup(const Json& setup);

CONSTRUE_API_CATALOG_API Json errorToJson(const Error& e);
CONSTRUE_API_CATALOG_API std::optional<Error> errorFromJson(const Json& j, Error* problem = nullptr);

CONSTRUE_API_CATALOG_API std::vector<std::pair<std::string, std::string>> filePaths(const std::string& name,
                                                                                  const Json& params);

struct Mismatch {
    std::string path;
    std::string detail;
    std::vector<std::string> allowed;
};
CONSTRUE_API_CATALOG_API std::optional<Mismatch> mismatch(const Json& schema, const Json& value);

CONSTRUE_API_CATALOG_API std::vector<std::pair<std::string, std::size_t>> areas();
CONSTRUE_API_CATALOG_API std::string firstLine(const std::string& text);

struct DefinitionKind {
    std::string kind;
    std::string description;
    Json schema;
};
CONSTRUE_API_CATALOG_API std::vector<DefinitionKind> kindsOf(const Json& schema);
CONSTRUE_API_CATALOG_API Result<Json> describeForAgent(const std::string& name, const std::string& kind);

}
