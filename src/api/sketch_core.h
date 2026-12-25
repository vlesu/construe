// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/sketch_state.h"
#include "base_error/error.h"
#include "doc/types.h"
#include "sketch/data.h"

#include <string>

namespace construe::api::sketchcore {

Result<doc::Document> withSketch(const doc::Document& base, const std::string& featureId, const sketch::SketchData& s);
void addWeakBaseEntities(sketch::SketchData& d, const SketchState& st);

}
