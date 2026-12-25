// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_catalog/codec.h"
#include "base_util/base64.h"

#include <functional>
#include <string>
#include <vector>

namespace construe::api {
class Session;
}

namespace construe::api::catalog {

using Answer = Result<Json>;

struct Param {
    std::string name;
    Json schema;
    bool required = true;
    std::string description;
    bool base64 = false;
};

class Args {
public:
    Args(const std::vector<Param>& params, const Json& values) : params_(params), values_(values) {}
    bool has(size_t i) const { return values_.contains(params_[i].name); }
    template <class T>
    T get(size_t i) const {
        if constexpr (std::is_same_v<T, std::string>)
            if (params_[i].base64) {
                const std::string text = catalog::decode<std::string>(values_[params_[i].name], "/" + params_[i].name);
                auto bytes = base64Decode(text);
                if (!bytes) fail("/" + params_[i].name, "expected Base64 text");
                return *bytes;
            }
        return catalog::decode<T>(values_[params_[i].name], "/" + params_[i].name);
    }

private:
    const std::vector<Param>& params_;
    const Json& values_;
};

struct Entry {
    std::string name;
    bool query = false;
    std::vector<Param> params;
    Json result;
    std::function<Answer(Session&, const Args&)> call;
    std::string description;
};

struct Exclusion {
    std::string name;
    std::string reason;
};

class Registry {
public:
    void add(Entry e) { entries_.push_back(std::move(e)); }
    void exclude(std::string name, std::string reason) { excluded_.push_back({std::move(name), std::move(reason)}); }
    const std::vector<Entry>& entries() const { return entries_; }
    std::vector<Entry>& entries() { return entries_; }
    const std::vector<Exclusion>& exclusions() const { return excluded_; }

private:
    std::vector<Entry> entries_;
    std::vector<Exclusion> excluded_;
};

void bindAll(Registry& r);

}
