// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_agent/app_agent_export.h"
#include "base_json/json.h"

#include <string>
#include <vector>

namespace construe::app_agent {

struct AgentPermission {
    std::string clientId, client, path;
    bool folder = false;
};

class CONSTRUE_APP_AGENT_API AgentPermissions {
public:
    static AgentPermissions fromJson(const Json& j);
    Json toJson() const;
    bool allows(const std::string& clientId, const std::string& path) const;
    void add(AgentPermission p);
    void revoke(size_t index);
    const std::vector<AgentPermission>& list() const { return list_; }

    static std::string normalized(const std::string& path);

private:
    std::vector<AgentPermission> list_;
};

}
