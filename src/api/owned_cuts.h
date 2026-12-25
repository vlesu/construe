// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/api_export.h"

#include "base_json/json.h"
#include "doc/types.h"

#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace construe::api {

struct OwnedConnection {
    enum class Kind {
        Report,
        Keep,
        Suppress,
        Remove,
    };
    Kind kind = Kind::Remove;
    std::string name;
    Json report;
};

struct OwnedScope {
    std::string assembly;
    std::string ownerFile;
    std::string partKey;
    std::function<bool(const doc::Feature&)> owned;
    std::vector<std::pair<std::string, OwnedConnection>> connections;
    bool all = true;
    std::function<std::string(const std::string&)> title;
};

CONSTRUE_API_API bool ownedCutAlive(const doc::Document& d, const doc::Feature& f);

CONSTRUE_API_API bool syncOwnedCuts(doc::Document& pd, const OwnedScope& scope);

CONSTRUE_API_API void insertAtRollback(doc::Element& el, std::shared_ptr<const doc::Feature> f);

CONSTRUE_API_API bool jsonNear(const Json& a, const Json& b, double tol);

}
