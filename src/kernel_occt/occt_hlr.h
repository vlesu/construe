// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "kernel/projection.h"
#include "base_error/cancel.h"

#include <TopoDS_Shape.hxx>
#include <gp_Dir.hxx>
#include <gp_Trsf.hxx>

#include <functional>
#include <utility>
#include <vector>

namespace construe::kernel::occt {

void ensureSharedStatics();

void setOutlineHookForTest(std::function<void()> hook);

int exactIsoEdges(TopoDS_Shape& shape, const gp_Dir& toViewer);

void setExactIsoEdgesForTest(bool on);

Result<HlrProjection> hlrProject(const std::vector<std::pair<TopoDS_Shape, gp_Trsf>>& items, const ViewDirection& view,
                                 const HlrParams& params, const Cancel* cancel, size_t selected = 0);

struct OcctSectionCut {
    std::vector<std::pair<int, TopoDS_Shape>> bodies;
    std::vector<SectionRegion> regions;
};
Result<OcctSectionCut> sectionCutOcct(const std::vector<std::pair<TopoDS_Shape, gp_Trsf>>& items, const ViewDirection& view,
                                      const Point3& origin, double chordTol, const Cancel* cancel);

}
