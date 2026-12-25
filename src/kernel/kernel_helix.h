// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/cancel.h"
#include "base_error/error.h"
#include "kernel/history.h"
#include "kernel/kernel_export.h"
#include "kernel/kernel_fwd.h"
#include "kernel/operation_params.h"
#include "kernel/profile.h"

namespace construe::kernel {

inline constexpr double KERNEL_HELIX_MAX_TAPER = 1.0;

class CONSTRUE_KERNEL_API KernelHelix {
public:
    virtual Result<OpResult> taperedHelicalSweep(const Profile& p, const Axis& axis, double pitch, double turns, double taper,
                                                 const Cancel* cancel = nullptr) const = 0;

protected:
    ~KernelHelix() = default;
};

CONSTRUE_KERNEL_API const KernelHelix* helix(const Kernel& k);

}
