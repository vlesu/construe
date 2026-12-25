// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_agent/program_hooks.h"

#include <mutex>
#include <utility>

namespace construe::app {

namespace {

std::mutex mutex;
app_agent::BuildInfo build;
app_agent::RecoveryLookup recovery;

}

app_agent::BuildInfo buildInfo() {
    std::lock_guard lock(mutex);
    return build;
}

std::optional<app_agent::RecoveryCopy> findRecoveryCopy(const std::string& dataDir, long long pid) {
    app_agent::RecoveryLookup f;
    {
        std::lock_guard lock(mutex);
        f = recovery;
    }
    return f ? f(dataDir, pid) : std::nullopt;
}

}

namespace construe::app_agent {

void setBuildInfo(const BuildInfo& info) {
    std::lock_guard lock(construe::app::mutex);
    construe::app::build = info;
}

void setRecoveryLookup(RecoveryLookup lookup) {
    std::lock_guard lock(construe::app::mutex);
    construe::app::recovery = std::move(lookup);
}

}
