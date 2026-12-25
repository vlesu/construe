// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "drawing_cut/drawing_cut_export.h"
#include "drawing_cut/cutting.h"
#include "drawing_cut/cut_list.h"

#include <string>
#include <vector>

namespace construe::doc {
struct Document;
struct Element;
}
namespace construe::regen {
struct PartState;
}
namespace construe::kernel {
class Kernel;
}

namespace construe::drawing {

CONSTRUE_DRAWING_CUT_API std::string cutRowName(const CutRow& r);

}
