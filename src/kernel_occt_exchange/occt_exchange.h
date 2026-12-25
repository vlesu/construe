// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/cancel.h"
#include "base_error/error.h"

#include <TopoDS_Shape.hxx>
#include <gp_Trsf.hxx>

#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace construe::kernel_occt_exchange {

struct OccStepProduct {
    std::string name;
    std::optional<std::string> color;
    TopoDS_Shape shape;
    std::vector<std::pair<TopoDS_Shape, std::string>> faceColors;
    std::vector<std::tuple<int, gp_Trsf, std::string>> components;
};

Status stepWrite(const std::string& path, const std::vector<OccStepProduct>& products, int root, const Cancel* cancel = nullptr);
Result<std::pair<std::vector<OccStepProduct>, int>> stepRead(const std::string& path, const Cancel* cancel = nullptr);

inline constexpr double OCCT_IGES_SEW_TOL = 1e-3;
struct OccIgesRead {
    std::vector<OccStepProduct> products;
    int root = 0;
    int sewn = 0;
    int openFaces = 0;
    int sheets = 0;
};
Status igesWrite(const std::string& path, const std::vector<OccStepProduct>& products, int root, bool surfacesOnly = false);
Result<OccIgesRead> igesRead(const std::string& path);

}
