// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "kernel/kernel_hlr_select.h"

#include "kernel/kernel.h"

#include <string>

namespace construe::kernel {

const KernelHlrSelect* hlrSelectOps(const Kernel& k) { return dynamic_cast<const KernelHlrSelect*>(&k); }

Result<HlrProjection> hiddenLineProjectionOf(const Kernel& k, const std::vector<PlacedShape>& items, const std::vector<int>& selected,
                                             const ViewDirection& view, const HlrParams& params, const Cancel* cancel) {
    const auto* s = hlrSelectOps(k);
    if (!s) return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("hiddenLineProjectionOf"));
    bool valid = !selected.empty();
    for (size_t i = 0; valid && i < selected.size(); ++i)
        valid = selected[i] >= 0 && size_t(selected[i]) < items.size() && (i == 0 || selected[i] > selected[i - 1]);
    if (!valid) return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("selected"));
    return s->hiddenLineProjectionOf(items, selected, view, params, cancel);
}

}
