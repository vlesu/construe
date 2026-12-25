// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_agent/app_agent_export.h"

#include <string>
#include <vector>

namespace construe::app_agent {

enum class Harness { ClaudeDesktop, ClaudeCode, Codex };

CONSTRUE_APP_AGENT_API std::string harnessName(Harness h);
CONSTRUE_APP_AGENT_API std::string harnessConfigPath(Harness h);
CONSTRUE_APP_AGENT_API std::string harnessPermissionPath(Harness h);

struct HarnessWrite {
    bool ok = false;
    std::string path;
    std::string detail;
    std::string permissionPath;
    std::string deniedRule;
};
CONSTRUE_APP_AGENT_API HarnessWrite writeHarnessConfig(Harness h, const std::string& program);

struct HarnessRefresh {
    std::vector<std::string> rewritten;
    std::vector<std::string> failed;
};
CONSTRUE_APP_AGENT_API HarnessRefresh refreshHarnessConfigs(const std::string& program, const std::vector<std::string>& ownCommands);
CONSTRUE_APP_AGENT_API std::string connectionSettingsText(const std::string& program, const std::string& commandLabel,
                                                          const std::string& serverLabel);

}
