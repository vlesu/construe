// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_sketch/api_sketch_export.h"
#include "sketch/sketch.h"

#include <string>
#include <vector>

namespace construe::api::sketchops {

struct SignatureFit {
    enum class Kind {
        None,
        Prefix,
        Complete,
        Open,
    };
    Kind kind = Kind::None;
    int more = 0;
};
CONSTRUE_API_SKETCH_API SignatureFit constraintSignatureFit(const sketch::SketchData& d, const std::string& type, const std::vector<std::string>& ids);

}
