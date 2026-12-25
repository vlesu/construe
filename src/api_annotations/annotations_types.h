// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "base_geom/math.h"
#include "base_json/json.h"
#include "regen/assembly_model.h"

#include <optional>
#include <string>
#include <vector>

namespace construe::api_annotations {

struct AnnotationInfo {
    std::string id;
    Json def;
    std::optional<Error> error;
    std::string bodyId, face;
    std::optional<Point3> anchor;
    std::optional<Vec3> normal;
    std::optional<double> nominal, upper, lower;
    bool angular = false;
    std::vector<std::string> moreFaces;
    std::vector<Point3> moreAnchors;
    std::vector<std::string> moreBodies;
    regen::Motion3 move;
    bool partShown = true;
};

struct NestedAnnotation {
    AnnotationInfo info;
    std::string source;
    std::string instance;
};

}

namespace construe::api {
using AnnotationInfo = api_annotations::AnnotationInfo;
}
