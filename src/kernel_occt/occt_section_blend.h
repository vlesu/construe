// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/cancel.h"
#include "base_error/error.h"

#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>
#include <TopoDS_Wire.hxx>

#include <string>
#include <utility>
#include <vector>

namespace construe::kernel::occt {

struct SectionBlendSolid {
    TopoDS_Shape solid;
    std::vector<std::pair<TopoDS_Face, std::string>> labels;
    bool cut = true;
    TopoDS_Shape sector;
};

enum class SectionKind { Fillet, Chamfer };

Result<SectionBlendSolid> edgeSectionBlend(const TopoDS_Shape& body, const TopoDS_Wire& spine, const TopoDS_Face& fa,
                                           const TopoDS_Face& fb, const std::vector<std::pair<double, double>>& law,
                                           SectionKind kind, const Cancel* cancel);

Result<std::vector<std::pair<double, double>>> edgeSectionLimits(const TopoDS_Shape& body, const TopoDS_Wire& spine,
                                                                 const TopoDS_Face& fa, const TopoDS_Face& fb, double size,
                                                                 int samples, SectionKind kind, const Cancel* cancel);

Result<SectionBlendSolid> fullRoundSectionBlend(const TopoDS_Shape& body, const TopoDS_Wire& spine, const TopoDS_Face& side1,
                                                const TopoDS_Face& side2, const TopoDS_Face& middle, const Cancel* cancel);

}
