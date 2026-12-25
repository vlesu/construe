// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "kernel/shape.h"
#include "regen/assembly.h"
#include <optional>
#include "base_json/json.h"
#include "doc/types.h"
#include "kernel/kernel_fwd.h"
#include "regen/section_cuts.h"
#include "regen/state.h"

#include <string>
#include <vector>

namespace construe::regen {

void cutDrawingModel(const kernel::Kernel& k, const doc::Document& pd, const PartResult& pr, const std::vector<std::string>& ids,
                     DrawingModel& m);

}
