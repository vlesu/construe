// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_json/json.h"

#include <string>
#include <utility>
#include <vector>

namespace construe::api_mcp {

inline Json field(const Json& o, const char* key) {
    if (!o.is_object()) return nullptr;
    const auto it = o.find(key);
    return it == o.end() ? Json() : *it;
}

inline bool isId(const std::string& s) {
    size_t i = 0;
    while (i < s.size() && s[i] >= 'a' && s[i] <= 'z') ++i;
    if (i == 0 || i > 3 || i == s.size()) return false;
    size_t j = i;
    while (j < s.size() && s[j] >= '0' && s[j] <= '9') ++j;
    if (j == i) return false;
    if (j == s.size()) return true;
    if (s.substr(0, i) != "m" || s[j] != '-' || s.size() != j + 7) return false;
    for (size_t k = j + 1; k < s.size(); ++k)
        if (!((s[k] >= '0' && s[k] <= '9') || (s[k] >= 'a' && s[k] <= 'f'))) return false;
    return true;
}

inline bool isLibraryCopy(const std::string& s) {
    const size_t at = s.find('@');
    if (at == std::string::npos || at == 0 || s.size() - at < 9) return false;
    for (size_t i = at + 1; i < s.size(); ++i)
        if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f'))) return false;
    return s.find_first_of(" /\\\"") == std::string::npos;
}

inline std::vector<std::pair<std::string, bool>> tokens(const std::string& s) {
    std::vector<std::pair<std::string, bool>> out;
    auto word = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-'; };
    for (size_t i = 0; i < s.size();) {
        const bool w = word(s[i]);
        size_t j = i;
        while (j < s.size() && word(s[j]) == w) ++j;
        out.emplace_back(s.substr(i, j - i), w);
        i = j;
    }
    return out;
}

inline bool isVolatileKey(const std::string& k) {
    return k == "pid" || k == "time" || k == "since" || k == "revision" || k == "firstRevision" || k == "lastRevision";
}

inline bool referenceable(const std::string& k) {
    return !k.empty() && k.find_first_of(".${}") == std::string::npos;
}

inline bool isDecision(const Json& d) {
    return d.is_string() && (d == "allowFile" || d == "allowFolder" || d == "deny");
}

inline std::string workVariable(const std::string& s, const std::string& work) {
    if (work.empty() || s.size() < work.size()) return s;
    std::string slashed = s;
    for (char& c : slashed)
        if (c == '\\') c = '/';
    if (slashed.compare(0, work.size(), work) != 0) return s;
    if (slashed.size() > work.size() && slashed[work.size()] != '/') return s;
    return "${work}" + slashed.substr(work.size());
}

inline std::pair<std::string, std::string> jobStateOf(const Json& text) {
    if (!text.is_object()) return {};
    auto of = [](const Json& o) -> std::pair<std::string, std::string> {
        if (o.is_object() && o.value("job", Json()).is_string() && o.value("state", Json()).is_string())
            return {o["job"].get<std::string>(), o["state"].get<std::string>()};
        return {};
    };
    if (auto top = of(text); !top.first.empty()) return top;
    return of(text.value("result", Json()));
}

}
