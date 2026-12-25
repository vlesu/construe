// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "kernel/kernel_export.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_info.h"

namespace construe::kernel {

class KernelIdentity {
public:
    virtual KernelInfo info() const = 0;

protected:
    ~KernelIdentity() = default;
};

CONSTRUE_KERNEL_API const KernelIdentity& identity(const Kernel& k);

}
