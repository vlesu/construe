// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "regen/assembly_model.h"
#include "regen/regen_export.h"

#include <string>
#include <vector>

namespace construe::kernel {
class Kernel;
}
namespace construe::doc {
struct Exploded;
}

namespace construe::regen {

inline constexpr double EXPLODE_LINE_MIN = 0.001;

struct ExplodeLine {
    std::string path;
    std::vector<Point3> points;
};

CONSTRUE_REGEN_API std::vector<ExplodeLine> explodeLines(const kernel::Kernel& k, const AssemblyState& st, const doc::Exploded& view);

}
