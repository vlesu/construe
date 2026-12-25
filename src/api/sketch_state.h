// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_geom/math.h"
#include "sketch/constraint.h"
#include "sketch/data.h"
#include "sketch/projection.h"
#include "sketch/result.h"

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace construe::api {

struct SketchState {
    uint64_t revision = 0;
    Plane frame;
    sketch::SketchResult result;
    std::map<std::string, sketch::Projection> projections;
    std::vector<sketch::Constraint> weak;
    std::set<std::string> weakAuxiliary;
    std::map<std::string, std::string> weakBases;
    int weakDof = 0;
    std::shared_ptr<const sketch::Underlay> underlay;
};

struct FullyDefineLayout {
    double textHeight = 0;
    double charWidth = 0;
    int maxRows = 0;
    bool besideElement = false;
};

struct RegionMesh {
    std::string regionId;
    std::vector<Point2> vertices;
    std::vector<std::array<int, 3>> triangles;
    Point2 interiorPoint = Point2::Zero();
};

struct TrimResult {
    std::vector<std::string> removedConstraints;
    std::vector<std::string> created;
};

struct ExtendResult {
    std::vector<std::string> extended;
    std::vector<std::pair<std::string, std::string>> skipped;
    std::vector<std::string> removedConstraints;
    std::vector<std::string> created;
};

struct SplitResult {
    std::vector<std::string> parts;
    std::vector<std::string> removedConstraints;
    std::vector<std::string> created;
};

struct SplineEditResult {
    std::vector<std::string> removedConstraints;
    std::vector<std::string> created;
    double deviation = 0;
    bool shapeChanged = false;
};

}
