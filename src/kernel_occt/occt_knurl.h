// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/cancel.h"

#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>
#include <gp_Ax3.hxx>

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace construe::kernel::occt {

struct KnurlParams {
    gp_Ax3 frame;
    double vertex = 0;
    double half = 0;
    double sideEnd = 0;
    double outer = 0;
    int count = 0;
    double z0 = 0, z1 = 0;
    double twist = 0;
    int systems = 1;
};

struct KnurlOrigin {
    enum class Kind { Body, Side, Cap } kind = Kind::Body;
    TopoDS_Face body;
    bool modified = false;
    int system = 0;
    int copy = 0;
    int side = 0;
};

struct KnurlResult {
    TopoDS_Shape solid;
    std::vector<std::pair<TopoDS_Face, std::vector<KnurlOrigin>>> faces;
};

std::optional<KnurlResult> knurlCut(const TopoDS_Shape& solid, const KnurlParams& p, const Cancel* cancel, std::string* why);

}
