// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_widgets/pick_target.h"

#include "base_ids/ids.h"

#include <array>

namespace construe::app {

namespace {
constexpr std::array ALL_SELECTION_FILTERS = {SelectionFilter::All, SelectionFilter::Faces, SelectionFilter::Edges,
                                              SelectionFilter::Vertices, SelectionFilter::SketchesPlanes};
}

std::span<const SelectionFilter> allSelectionFilters() { return ALL_SELECTION_FILTERS; }

bool pickNameLess(const std::string& a, const std::string& b) {
    if (isSegmentId(a) && isSegmentId(b)) return compareIds(a, b) < 0;
    return a < b;
}

bool selectionFilterPasses(SelectionFilter f, PickTarget::Kind k) {
    using K = PickTarget::Kind;
    switch (f) {
        case SelectionFilter::All: return true;
        case SelectionFilter::Faces: return k == K::Face || k == K::Weld;
        case SelectionFilter::Edges: return k == K::Edge;
        case SelectionFilter::Vertices: return k == K::Vertex;
        case SelectionFilter::SketchesPlanes: return k == K::Plane || k == K::Axis || k == K::Origin || k == K::Region || k == K::SketchEntity;
    }
    return true;
}

}
