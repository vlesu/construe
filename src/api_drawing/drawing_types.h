// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/session_types.h"
#include "base_geom/math.h"
#include "doc/model.h"
#include "drawing_annotate/specs.h"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace construe::api_drawing {

using namespace construe::api;

struct ViewSections {
    bool found = false;
    std::optional<std::vector<std::string>> list;
    std::string baseElement, baseFile;
    bool baseFlat = false;
    std::vector<doc::Section> modelSections;
};

struct PartPick {
    std::string view, source, instance;
    Point2 target{0, 0};
};

struct DimensionVariants {
    std::vector<std::string> arrows, place, steps, tolerance;
    std::vector<std::string> jog;
    std::vector<std::string> holeSign;
    std::vector<std::string> commonShelf;
    std::vector<std::string> stagger;
    std::vector<std::string> terminator;
};

struct BalloonRow {
    std::string id, sheet, number;
};

struct SpecificationInfo {
    drawing::SpecContent content;
    int pages = 1;
};

struct MoldDrawing {
    std::string drawing, sheet, mainView, sectionView, movingView, specification;
};

struct CutNestSheet {
    std::string id;
    size_t parts = 0;
    double usage = 0;
};

struct CutNestResult {
    std::vector<CutNestSheet> sheets;
    size_t instances = 0;
};

struct CutPlanPart {
    std::string file, element, name;
    size_t views = 0;
};

struct PlacedBalloons {
    std::vector<std::string> marks, missing;
};

}
