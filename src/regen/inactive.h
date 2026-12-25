// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "doc/types.h"
#include "regen/regen_export.h"

#include <set>
#include <string>

namespace construe::regen {

struct AssemblyState;

CONSTRUE_REGEN_API bool refersToSuppressedInstance(const doc::Element& asmEl, const AssemblyState& a, const std::string& value);

CONSTRUE_REGEN_API std::set<std::string> inactiveObjects(const doc::Element& asmEl, const AssemblyState& a);

}
