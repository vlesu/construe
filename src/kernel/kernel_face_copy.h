// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "base_geom/math.h"
#include "kernel/kernel_export.h"
#include "kernel/kernel_fwd.h"
#include "kernel/shape.h"

#include <string>

namespace construe::kernel {

class KernelFaceCopy {
public:

    virtual Result<Shape> faceCopy(const Shape& s, int face) const = 0;
    virtual Result<Shape> faceFromBrep(const std::string& text) const = 0;
    virtual Result<Shape> facePrism(const Shape& face, const Vec3& v) const = 0;

protected:
    ~KernelFaceCopy() = default;
};

CONSTRUE_KERNEL_API const KernelFaceCopy* faceCopies(const Kernel& k);

}
