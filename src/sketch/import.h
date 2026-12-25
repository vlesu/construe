// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "sketch/data.h"
#include "sketch/sketch_export.h"

#include <string>
#include <utility>
#include <vector>

namespace construe::sketch {

struct ImportGlue {
    std::vector<Entity> entities;
    std::vector<std::pair<std::string, std::string>> coincident;
    std::vector<std::pair<std::string, std::string>> tangent;
    int duplicates = 0;
};

CONSTRUE_SKETCH_API ImportGlue glueImport(std::vector<Entity> entities,
                                          const std::vector<std::pair<std::string, std::string>>& tangents, double tol);

}
