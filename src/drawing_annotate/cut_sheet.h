// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "base_error/error.h"
#include "base_geom/math.h"
#include "doc/types.h"
#include "drawing_annotate/drawing_annotate_export.h"
#include "drawing_cut/cutting.h"
#include "drawing_views/build.h"
#include "drawing_views/graphics.h"
#include "regen/part_model.h"

#include <string>
#include <vector>

namespace construe::regen {
struct AssemblyState;
}

namespace construe::drawing {
namespace contract {

CONSTRUE_DRAWING_ANNOTATE_API std::optional<double> cutSheetThickness(const doc::Document& d, const doc::Sheet& sheet, const ModelProvider& models);
CONSTRUE_DRAWING_ANNOTATE_API Point2 cutRowPosition(const doc::Sheet& sheet, const SheetGraphics& g, double w, double h);
CONSTRUE_DRAWING_ANNOTATE_API void cutExtendBox(const Primitive& p, Point2& lo, Point2& hi);

struct CutBox {
    Point2 min{0, 0}, max{0, 0};
};
struct CutAssemblyItem {
    std::string key;
    CutPart part;
    std::string name, designation, material;
    std::string stock;
    int count = 1;
    bool mirrored = false;
};
struct CutAssembly {
    std::vector<CutAssemblyItem> items;
    std::vector<double> thicknesses;
    int nonSheet = 0;
};
CONSTRUE_DRAWING_ANNOTATE_API Result<CutAssembly> cutAssemblyItems(const doc::Document& d, const doc::Sheet& sheet, const doc::DrawingView& v,
                                                          const regen::AssemblyState& as, const ModelProvider& models);
CONSTRUE_DRAWING_ANNOTATE_API std::vector<CutBox> cutOccupied(const SheetGraphics& g);
CONSTRUE_DRAWING_ANNOTATE_API Point2 cutPlaceFree(const CutAssemblyItem& item, std::vector<CutBox>& occupied, bool* overflow = nullptr);

}
using namespace contract;
}
