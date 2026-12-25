// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/cancel.h"
#include "base_error/error.h"
#include "kernel/develop.h"

#include <Geom_Surface.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>

#include <vector>

namespace construe::kernel::occt {

struct DevelopedPiece {
    TopoDS_Shape solid;
    TopoDS_Face base;
    std::vector<std::pair<TopoDS_Shape, TopoDS_Shape>> edges;
};

struct MappedFace {
    TopoDS_Face face;
    std::vector<std::pair<TopoDS_Shape, TopoDS_Shape>> edges;
    Handle(Geom_Surface) surface;
    double coneRho0 = 0, coneURef = 0;
    Vec2 coneRef = Vec2(0, 1);
    double uCentre = 0;
};
Result<MappedFace> mapFace(const TopoDS_Face& planar, const Plane& frame, const DevelopMap& map, double inner);

Result<std::vector<DevelopedSection>> sectionOfMappedFace(const TopoDS_Shape& tool, const MappedFace& face, const DevelopMap& map,
                                                       const Cancel* cancel);

Result<std::vector<DevelopedPiece>> developFaces(const std::vector<TopoDS_Face>& planar, const Plane& frame, const DevelopMap& map,
                                                 double inner, double thickness, const Cancel* cancel);

Result<RuledDevelopment> developRuledFace(const TopoDS_Face& face, int index, double tol, const Cancel* cancel);

Result<Developability> developabilityOf(const TopoDS_Face& face, int index);

}
