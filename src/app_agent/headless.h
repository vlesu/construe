// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_agent/modes.h"

namespace construe::app {

int runHeadless(int argc, char** argv, const app_agent::HeadlessHooks& hooks);
int runHeadless(int argc, char** argv);

}
