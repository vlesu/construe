// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "kernel/kernel.h"
#include "kernel/kernel_face_copy.h"
#include "kernel/kernel_forming.h"
#include "kernel/kernel_helix.h"
#include "kernel/kernel_ray.h"
#include "kernel/kernel_mesh_shell.h"

namespace construe::kernel {

const KernelBuild& build(const Kernel& k) { return k; }
const KernelMeshShell* meshShell(const Kernel& k) { return dynamic_cast<const KernelMeshShell*>(&k); }
const KernelBoolean& booleans(const Kernel& k) { return k; }
const KernelTopology& topology(const Kernel& k) { return k; }
const KernelMass& mass(const Kernel& k) { return k; }
const KernelMeasure& measure(const Kernel& k) { return k; }
const KernelGeometry& geometry(const Kernel& k) { return k; }
const KernelProjection& projection(const Kernel& k) { return k; }
const KernelTessellation& tessellation(const Kernel& k) { return k; }
const KernelExchange& exchange(const Kernel& k) { return k; }
const KernelHealing& healing(const Kernel& k) { return k; }
const KernelDevelop& develop(const Kernel& k) { return k; }
const KernelIdentity& identity(const Kernel& k) { return k; }
const KernelFaceCopy* faceCopies(const Kernel& k) { return dynamic_cast<const KernelFaceCopy*>(&k); }
const KernelHelix* helix(const Kernel& k) { return dynamic_cast<const KernelHelix*>(&k); }
const KernelRay* rays(const Kernel& k) { return dynamic_cast<const KernelRay*>(&k); }
const KernelForming* forming(const Kernel& k) { return dynamic_cast<const KernelForming*>(&k); }

}

void std::default_delete<construe::kernel::Kernel>::operator()(construe::kernel::Kernel* k) const noexcept { delete k; }
