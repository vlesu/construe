// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/cancel.h"
#include "base_error/error.h"
#include "kernel/kernel_export.h"
#include "kernel/kernel_fwd.h"
#include "kernel/projection.h"

#include <vector>

namespace construe::kernel {

class CONSTRUE_KERNEL_API KernelHlrSelect {
public:
    virtual Result<HlrProjection> hiddenLineProjectionOf(const std::vector<PlacedShape>& items, const std::vector<int>& selected,
                                                         const ViewDirection& view, const HlrParams& params,
                                                         const Cancel* cancel = nullptr) const = 0;

protected:
    ~KernelHlrSelect() = default;
};

CONSTRUE_KERNEL_API const KernelHlrSelect* hlrSelectOps(const Kernel& k);
CONSTRUE_KERNEL_API Result<HlrProjection> hiddenLineProjectionOf(const Kernel& k, const std::vector<PlacedShape>& items,
                                                                 const std::vector<int>& selected, const ViewDirection& view,
                                                                 const HlrParams& params, const Cancel* cancel = nullptr);

}
