// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "kernel/tolerances.h"

namespace construe::kernel {

bool toleranceGrew(double result, double operands) {
    return result > KERNEL_ENTITY_TOL_WARN && result > operands;
}

}
