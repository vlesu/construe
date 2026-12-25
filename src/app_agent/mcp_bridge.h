// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_agent/app_agent_export.h"

#include <QString>

#include <string>

namespace construe::app {

CONSTRUE_APP_AGENT_API std::string mcpClientId(const QString& dataDir);

CONSTRUE_APP_AGENT_API int runMcpBridge(int argc, char** argv);

}
