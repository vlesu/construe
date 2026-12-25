// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/cancel.h"
#include "base_error/error.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_export.h"
#include "kernel/shape.h"
#include "kernel/solid_spec.h"

namespace construe::kernel {

class CONSTRUE_KERNEL_API KernelMeshShell {
public:
    virtual Result<Shape> shellFromMesh(const MeshSpec& mesh, const Cancel* cancel = nullptr) const = 0;

protected:
    ~KernelMeshShell() = default;
};

CONSTRUE_KERNEL_API const KernelMeshShell* meshShell(const Kernel& k);

}
