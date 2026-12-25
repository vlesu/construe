// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_widgets_export.h"

#include <span>
#include <string>
#include <tuple>

namespace construe::app {

struct PickTarget {
    enum class Kind { None, Face, Edge, Plane, Vertex, Origin, Axis, Region, Weld, SketchEntity };
    Kind kind = Kind::None;
    std::string body;
    std::string name;
    bool operator==(const PickTarget&) const = default;
    bool operator<(const PickTarget& o) const {
        return std::tie(kind, body, name) < std::tie(o.kind, o.body, o.name);
    }
};

CONSTRUE_APP_WIDGETS_API bool pickNameLess(const std::string& a, const std::string& b);

enum class SelectionFilter { All, Faces, Edges, Vertices, SketchesPlanes };
CONSTRUE_APP_WIDGETS_API std::span<const SelectionFilter> allSelectionFilters();
CONSTRUE_APP_WIDGETS_API bool selectionFilterPasses(SelectionFilter f, PickTarget::Kind k);

}
