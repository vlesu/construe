// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_view/selection_filter.h"
#include "api_geometry/geometry.h"

#include <algorithm>

namespace construe::app {

const char* selectionFilterName(SelectionFilter f) {
    switch (f) {
        case SelectionFilter::All: return "All";
        case SelectionFilter::Faces: return "Faces";
        case SelectionFilter::Edges: return "Edges";
        case SelectionFilter::Vertices: return "Vertices";
        case SelectionFilter::SketchesPlanes: return "SketchesPlanes";
    }
    return "All";
}

const char* selectionFilterLabel(SelectionFilter f) {
    switch (f) {
        case SelectionFilter::All: return "ui.selFilter.all";
        case SelectionFilter::Faces: return "ui.selFilter.faces";
        case SelectionFilter::Edges: return "ui.selFilter.edges";
        case SelectionFilter::Vertices: return "ui.selFilter.vertices";
        case SelectionFilter::SketchesPlanes: return "ui.selFilter.sketchesPlanes";
    }
    return "ui.selFilter.all";
}

QString selectionFilterIcon(SelectionFilter f) { return QString("selFilter_") + selectionFilterName(f); }

QString selectionFilterKeySetting(SelectionFilter f) { return QString("keys/selFilter") + selectionFilterName(f); }

bool selectionFilterConflict(SelectionFilter f, const std::vector<PickTarget::Kind>& fieldKinds) {
    if (fieldKinds.empty()) return false;
    return std::none_of(fieldKinds.begin(), fieldKinds.end(), [f](PickTarget::Kind k) { return selectionFilterPasses(f, k); });
}

}
