// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_sketch/app_sketch_export.h"
#include "app_sketch/tools.h"

#include <string_view>
#include <vector>

namespace construe::app {

struct SketchToolTraits {
    std::string_view name;
    bool draws = false;
    bool construction = false;
    bool sizeInput = false;
    bool equalSnap = false;
    bool selectActions = false;
    bool gathers = false;
    bool targetPreview = false;
};

CONSTRUE_APP_SKETCH_API const SketchToolTraits& sketchToolTraits(SketchTool t);
CONSTRUE_APP_SKETCH_API const std::vector<SketchTool>& allSketchTools();

}
