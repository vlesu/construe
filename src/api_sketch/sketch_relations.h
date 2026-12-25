// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_sketch/api_sketch_export.h"
#include "base_json/json.h"
#include "sketch/data.h"
#include "sketch/sketch.h"

#include <string>
#include <vector>

namespace construe::api {
class Session;
}

namespace construe::api::sketchops {

CONSTRUE_API_SKETCH_API std::vector<Json> designRelations(const sketch::SketchData& d, const sketch::SolvedState& st, double tol);

CONSTRUE_API_SKETCH_API int addDesignRelations(Session& s, double tol);

CONSTRUE_API_SKETCH_API int addKeepingSolvable(Session& s, const std::vector<Json>& items);

}
