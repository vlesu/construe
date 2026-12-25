// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/cancel.h"
#include "base_error/error.h"
#include "kernel/kernel_export.h"
#include "kernel/kernel_fwd.h"
#include "kernel/shape.h"
#include "kernel/tessellation.h"

namespace construe::kernel {

class KernelTessellation {
public:

    virtual Result<Tessellation> tessellate(const Shape& body, const TessParams& params,
                                            const Cancel* cancel = nullptr) const = 0;

protected:
    ~KernelTessellation() = default;
};

CONSTRUE_KERNEL_API const KernelTessellation& tessellation(const Kernel& k);

}
