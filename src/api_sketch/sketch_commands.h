// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_json/json.h"
#include "doc/types.h"
#include "sketch/sketch.h"

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace construe::api {

using Json = construe::Json;

using ProjectionResolver =
    std::function<std::optional<sketch::SketchData>(const doc::Document& d, const doc::Feature& f, sketch::SketchData sd)>;

struct SketchAddResult {
    sketch::SketchData data;
    std::map<std::string, std::string> response;
};
Result<SketchAddResult> sketchAddItems(doc::Document& nd, const std::string& featureId, const Json& items,
                                       const ProjectionResolver& projections);
Result<sketch::SketchData> sketchApplyUpdate(const doc::Document& d, const std::string& featureId, const Json& changes,
                                             const sketch::SketchData* base = nullptr);
Result<sketch::SketchData> sketchApplyDelete(sketch::SketchData sd, const std::vector<std::string>& ids);
Result<doc::Document> withSketch(const doc::Document& base, const std::string& featureId, const sketch::SketchData& s);

}
