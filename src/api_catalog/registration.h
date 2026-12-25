// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_catalog/api_catalog_export.h"
#include "base_error/error.h"
#include "base_json/json.h"

#include <functional>
#include <string>
#include <vector>

namespace construe::api {
class Session;
}

namespace construe::api_catalog {

struct ParamSpec {
    std::string name;
    Json schema;
    bool required = true;
    std::string description;
};

using CallFn = std::function<Result<Json>(api::Session& session, const Json& params)>;

struct CommandSpec {
    std::string name;
    bool query = false;
    std::vector<ParamSpec> params;
    Json result;
    std::string description;
    CallFn call;
    bool ownWarnings = false;
};

struct ExclusionSpec {
    std::string name;
    std::string reason;
};

using WarningsFn = std::function<std::vector<Error>(api::Session& session)>;

struct ThemeSpec {
    std::string theme;
    std::vector<CommandSpec> commands;
    std::vector<ExclusionSpec> excluded;
    WarningsFn takeWarnings;
};

CONSTRUE_API_CATALOG_API Status registerTheme(ThemeSpec spec);
CONSTRUE_API_CATALOG_API Status registerThemePart(ThemeSpec spec, const std::string& part);
CONSTRUE_API_CATALOG_API void unregisterThemePart(const std::string& theme, const std::string& part);
CONSTRUE_API_CATALOG_API void unregisterTheme(const std::string& theme);
CONSTRUE_API_CATALOG_API std::vector<std::string> registeredThemes();

CONSTRUE_API_CATALOG_API Error invalidParams(const std::string& path, const std::string& detail,
                                             const std::vector<std::string>& allowed = {});

}
