// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/cancel.h"
#include "base_error/error.h"

#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>

#include <string>
#include <utility>
#include <vector>

namespace construe::kernel::occt {

struct FaceBlendSolid {
    std::vector<TopoDS_Shape> solids;
    std::vector<std::pair<TopoDS_Face, std::string>> labels;
    bool cut = true;
    std::vector<TopoDS_Shape> sectors;
};

Result<FaceBlendSolid> faceBlendSolid(const TopoDS_Shape& body, const std::vector<TopoDS_Face>& faces1,
                                      const std::vector<TopoDS_Face>& faces2, double radius, const Cancel* cancel, bool extend = true,
                                      int corner = 0, bool narrow = true, bool* narrowed = nullptr);

}
