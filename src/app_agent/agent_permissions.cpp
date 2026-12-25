// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_agent/permissions.h"
#include "base_util/files.h"

#include <algorithm>
#include <cctype>
#include <filesystem>

namespace construe::app_agent {

std::string AgentPermissions::normalized(const std::string& path) {
    std::string p = path;
    if (const auto u = u8path(p); u.is_absolute()) {
        std::error_code ec;
        const auto c = std::filesystem::weakly_canonical(u, ec);
        p = ec ? u8str(u.lexically_normal()) : u8str(c);
    }
    std::replace(p.begin(), p.end(), '\\', '/');
    while (p.size() > 1 && p.back() == '/') p.pop_back();
#ifdef _WIN32
    for (auto& c : p) c = char(std::tolower(static_cast<unsigned char>(c)));
#endif
    return p;
}

AgentPermissions AgentPermissions::fromJson(const Json& j) {
    AgentPermissions out;
    if (!j.is_array()) return out;
    for (const auto& e : j)
        if (e.is_object() && e.contains("path") && e["path"].is_string())
            out.list_.push_back({e.value("clientId", ""), e.value("client", ""), e["path"].get<std::string>(), e.value("scope", "file") == "folder"});
    return out;
}

Json AgentPermissions::toJson() const {
    Json out = Json::array();
    for (const auto& p : list_)
        out.push_back({{"clientId", p.clientId}, {"client", p.client}, {"path", p.path}, {"scope", p.folder ? "folder" : "file"}});
    return out;
}

bool AgentPermissions::allows(const std::string& clientId, const std::string& path) const {
    const std::string p = normalized(path);
    if (p.empty()) return false;
    for (const auto& e : list_) {
        if (e.clientId != "*" && (clientId.empty() || e.clientId != clientId)) continue;
        const std::string a = normalized(e.path);
        if (p == a) return true;
        if (e.folder && p.size() > a.size() && p.compare(0, a.size(), a) == 0 && (p[a.size()] == '/' || a == "/")) return true;
    }
    return false;
}

void AgentPermissions::add(AgentPermission p) {
    for (const auto& e : list_)
        if (e.clientId == p.clientId && normalized(e.path) == normalized(p.path) && e.folder == p.folder) return;
    list_.push_back(std::move(p));
}

void AgentPermissions::revoke(size_t index) {
    if (index < list_.size()) list_.erase(list_.begin() + long(index));
}

}
