// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include <string>
#include <vector>

namespace construe::api {

struct DuplicateMerge {
    std::string removed, kept;
    bool refused = false;
};

struct TransformResult {
    std::vector<std::string> created, removed;
};

}
