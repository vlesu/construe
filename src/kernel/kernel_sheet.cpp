// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "kernel/kernel_sheet.h"

#include "kernel/kernel.h"

namespace construe::kernel {

const KernelSheet* sheetOps(const Kernel& k) { return dynamic_cast<const KernelSheet*>(&k); }

Result<OpResult> thickenSheet(const Kernel& k, const SheetSpec& sheet, double thickness, SheetSide side, const Cancel* cancel) {
    if (const auto* s = sheetOps(k)) return s->thickenSheet(sheet, thickness, side, cancel);
    return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("thickenSheet"));
}

Result<OpResult> trimBySheet(const Kernel& k, const Shape& body, const SheetSpec& sheet, bool keepNormal, const Cancel* cancel) {
    if (const auto* s = sheetOps(k)) return s->trimBySheet(body, sheet, keepNormal, cancel);
    return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("trimBySheet"));
}

}
