// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "regen/freeform_form.h"

#include "base_json/json.h"
#include "freeform/freeform.h"
#include "kernel/kernel_fwd.h"

#include <map>
#include <string>
#include <vector>

namespace construe::regen {

std::vector<freeform::Mirror> mirrorsOf(const FreeformRecord& r, const std::vector<Plane>& planes);

struct PartState;

}
