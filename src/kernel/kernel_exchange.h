// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/cancel.h"
#include "base_error/error.h"
#include "kernel/exchange.h"
#include "kernel/kernel_export.h"
#include "kernel/kernel_fwd.h"
#include "kernel/shape.h"

#include <string>
#include <vector>

namespace construe::kernel {

class CONSTRUE_KERNEL_API KernelExchange {
public:

    virtual Result<std::string> shapeToBrep(const Shape& s) const = 0;
    virtual Result<Shape> shapeFromBrep(const std::string& text) const = 0;
    virtual Result<std::string> shapesToBlob(const std::vector<Shape>& shapes) const = 0;
    virtual Result<std::vector<Shape>> shapesFromBlob(const std::string& blob) const = 0;
    virtual Status writeStep(const std::string& path, const StepModel& model, const Cancel* cancel = nullptr) const = 0;
    virtual Result<StepModel> readStep(const std::string& path, const Cancel* cancel = nullptr) const = 0;
    virtual Status writeIges(const std::string& path, const StepModel& model,
                             const IgesWriteOptions& options = IgesWriteOptions()) const;
    virtual Result<StepModel> readIges(const std::string& path) const;

protected:
    ~KernelExchange() = default;
};

CONSTRUE_KERNEL_API const KernelExchange& exchange(const Kernel& k);

}
