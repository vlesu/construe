// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "base_error/error.h"

namespace construe {

Error::Error(std::string c) : code(std::move(c)) {}

Error& Error::with(const std::string& key, ParamValue value) {
    params[key] = std::move(value);
    return *this;
}

Error& Error::withObject(const std::string& id) {
    params["id"] = id;
    if (!params.count("ids")) params["ids"] = std::vector<std::string>{id};
    return *this;
}

Error& Error::at(std::string jsonPointer) {
    path = std::move(jsonPointer);
    return *this;
}

const std::string* Error::stringParam(const std::string& key) const {
    auto it = params.find(key);
    if (it == params.end()) return nullptr;
    return std::get_if<std::string>(&it->second);
}

std::optional<double> Error::numberParam(const std::string& key) const {
    auto it = params.find(key);
    if (it == params.end()) return std::nullopt;
    if (auto* d = std::get_if<double>(&it->second)) return *d;
    return std::nullopt;
}

Status okStatus() { return Unit{}; }

}
