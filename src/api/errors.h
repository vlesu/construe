// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "base_json/json.h"

#include <string>

namespace construe::api {

inline Error apiError(const char* code) { return Error(code); }
inline Error notFound(const std::string& id) { return Error("API_NOT_FOUND").with("id", id); }
inline Error badArg(const std::string& name) { return Error("API_INVALID_ARGUMENT").with("name", name); }
inline Error invalidItems(const std::string& id, const std::string& detail) {
    return Error("API_INVALID_ITEMS").with("id", id).with("detail", detail);
}
inline Error notPart(const std::string& id) { return Error("API_NOT_PART").with("id", id); }
inline Error notAssembly(const std::string& id) { return Error("API_NOT_ASSEMBLY").with("id", id); }
inline Error notDrawing(const std::string& id) { return Error("API_NOT_DRAWING").with("id", id); }
inline Error notSpecification(const std::string& id) { return Error("API_NOT_SPECIFICATION").with("id", id); }
inline Error notBody(const std::string& id) { return Error("API_NOT_BODY").with("id", id); }
inline Error invalidDefinition(const std::string& detail, const std::string& path = {}) {
    Error e("API_INVALID_DEFINITION");
    e.with("detail", detail);
    if (!path.empty()) e.at(path);
    return e;
}

inline void mergePatch(Json& target, const Json& patch) {
    for (auto it = patch.begin(); it != patch.end(); ++it) {
        if (it.value().is_null()) target.erase(it.key());
        else target[it.key()] = it.value();
    }
}

inline std::string schemaPathIn(const Error& e, const std::string& prefix) {
    const std::string p = e.path.value_or("");
    return p.rfind(prefix, 0) == 0 ? p.substr(prefix.size()) : std::string();
}

}
