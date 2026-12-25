// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "regen/assembly_model.h"

#include <string>
#include <vector>

namespace construe::regen {

inline std::vector<std::string> refPrefixes(const std::string& path) {
    std::vector<std::string> out;
    for (size_t p = path.find('/'); p != std::string::npos; p = path.find('/', p + 1)) out.push_back(path.substr(0, p));
    return out;
}

}
