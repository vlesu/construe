// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "kernel/kernel_export.h"
#include "kernel/kernel_fwd.h"
#include "kernel/queries.h"
#include "kernel/shape.h"

namespace construe::kernel {

class CONSTRUE_KERNEL_API KernelMass {
public:

    virtual MassProperties massProperties(const Shape& s) const = 0;
    virtual double volume(const Shape& s) const;

protected:
    ~KernelMass() = default;
};

CONSTRUE_KERNEL_API const KernelMass& mass(const Kernel& k);

}
