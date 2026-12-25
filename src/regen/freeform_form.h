// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "base_json/json.h"
#include "base_geom/math.h"
#include "freeform/freeform.h"
#include "kernel/kernel_fwd.h"
#include "regen/regen_export.h"

#include <map>
#include <string>
#include <vector>

namespace construe::regen {

struct PartState;

struct FreeformRecord {
    freeform::Cage cage;
    std::vector<Json> planes;
    std::vector<std::map<std::string, std::string, freeform::IdLess>> pairs;
    std::vector<Json> bindings;
    std::map<std::string, std::string> faceNames;
    int next = 1;
};

CONSTRUE_REGEN_API FreeformRecord readFreeform(const Json& def);

CONSTRUE_REGEN_API void writeFreeform(Json& def, const freeform::Cage& cage, const std::vector<std::map<std::string, std::string, freeform::IdLess>>& pairs,
                   const std::map<std::string, std::string>& faceNames, int next);

CONSTRUE_REGEN_API freeform::Binding bindingOf(const Json& b);

CONSTRUE_REGEN_API Result<Plane> freeformPlane(const kernel::Kernel& k, const PartState& in, const Json& ref);

CONSTRUE_REGEN_API Result<std::vector<freeform::Mirror>> freeformMirrors(const kernel::Kernel& k, const PartState& in, const FreeformRecord& r);

}
