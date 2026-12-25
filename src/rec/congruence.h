// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "kernel/kernel_fwd.h"
#include "kernel/operation_params.h"
#include "kernel/shape.h"
#include "rec/rec_export.h"

#include <optional>
#include <vector>

namespace construe::rec {

CONSTRUE_REC_API std::optional<kernel::Motion> congruentMotion(const kernel::Kernel& k, const kernel::Shape& a,
                                                               const kernel::Shape& b);

struct CongruenceEntry {
    int group = 0;
    kernel::Motion motion;
};
CONSTRUE_REC_API std::vector<CongruenceEntry> groupCongruent(const kernel::Kernel& k,
                                                             const std::vector<kernel::Shape>& shapes);

}
