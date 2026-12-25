// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_agent/app_agent_export.h"

#include <functional>
#include <optional>
#include <string>

namespace construe::app_agent {

CONSTRUE_APP_AGENT_API int runMcpBridge(int argc, char** argv);
CONSTRUE_APP_AGENT_API int runMcpReplay(int argc, char** argv);
struct HeadlessHooks {
    std::function<void(const std::string& text)> startupFailed;
    std::function<void()> started;
};
CONSTRUE_APP_AGENT_API int runHeadlessWith(int argc, char** argv, const HeadlessHooks& hooks);
CONSTRUE_APP_AGENT_API int runHeadless(int argc, char** argv);

CONSTRUE_APP_AGENT_API std::string mcpClientId(const std::string& dataDir);

struct BuildInfo {
    long long number = 0;
    std::string commit;
};
CONSTRUE_APP_AGENT_API void setBuildInfo(const BuildInfo& info);

struct RecoveryCopy {
    std::string file, original;
};
using RecoveryLookup = std::function<std::optional<RecoveryCopy>(const std::string& dataDir, long long pid)>;
CONSTRUE_APP_AGENT_API void setRecoveryLookup(RecoveryLookup lookup);

}
