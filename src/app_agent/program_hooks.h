// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_agent/modes.h"

#include <optional>
#include <string>

namespace construe::app {

app_agent::BuildInfo buildInfo();
std::optional<app_agent::RecoveryCopy> findRecoveryCopy(const std::string& dataDir, long long pid);

}
