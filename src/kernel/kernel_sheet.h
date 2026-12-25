// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/cancel.h"
#include "base_error/error.h"
#include "kernel/history.h"
#include "kernel/kernel_export.h"
#include "kernel/kernel_fwd.h"
#include "kernel/shape.h"
#include "kernel/solid_spec.h"

#include <optional>
#include <vector>

namespace construe::kernel {

struct SheetSpec {
    std::optional<BSplineSurfaceSpec> surface;
    Shape body;
    std::vector<int> faces;
};
enum class SheetSide { Normal, Reverse, Symmetric };

class CONSTRUE_KERNEL_API KernelSheet {
public:
    virtual Result<OpResult> thickenSheet(const SheetSpec& sheet, double thickness, SheetSide side, const Cancel* cancel = nullptr) const = 0;
    virtual Result<OpResult> trimBySheet(const Shape& body, const SheetSpec& sheet, bool keepNormal, const Cancel* cancel = nullptr) const = 0;

protected:
    ~KernelSheet() = default;
};

CONSTRUE_KERNEL_API const KernelSheet* sheetOps(const Kernel& k);
CONSTRUE_KERNEL_API Result<OpResult> thickenSheet(const Kernel& k, const SheetSpec& sheet, double thickness, SheetSide side,
                                                  const Cancel* cancel = nullptr);
CONSTRUE_KERNEL_API Result<OpResult> trimBySheet(const Kernel& k, const Shape& body, const SheetSpec& sheet, bool keepNormal,
                                                 const Cancel* cancel = nullptr);

}
