// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/cancel.h"
#include "base_error/error.h"
#include "kernel/healing.h"
#include "kernel/kernel_export.h"
#include "kernel/kernel_fwd.h"
#include "kernel/shape.h"

#include <optional>

namespace construe::kernel {

class CONSTRUE_KERNEL_API KernelHealing {
public:

    virtual ValidityReport checkValidity(const Shape& s) const = 0;
    virtual Result<HealResult> healShape(const Shape& s, double maxTolerance, const Cancel* cancel = nullptr) const = 0;
    virtual Result<std::vector<ShapeDefect>> analyzeShape(const Shape& s) const;
    virtual Result<std::optional<ShapeDefect>> selfIntersection(const Shape& s, const Cancel* cancel = nullptr) const;
    virtual Result<Shape> unifyFaces(const Shape& s) const;
    virtual Result<CanonicalFaces> canonicalFaces(const Shape& s, double tolerance) const;

protected:
    ~KernelHealing() = default;
};

CONSTRUE_KERNEL_API const KernelHealing& healing(const Kernel& k);

}
