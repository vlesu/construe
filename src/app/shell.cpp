// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app/shell.h"

#include "app/launch.h"

namespace construe::app_shell {

int launch(int argc, char** argv) { return construe::app::launch(argc, argv); }

}
