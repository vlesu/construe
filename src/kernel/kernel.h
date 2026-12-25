// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "kernel/kernel_build.h"
#include "kernel/kernel_boolean.h"
#include "kernel/kernel_topology.h"
#include "kernel/kernel_mass.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_projection.h"
#include "kernel/kernel_tessellation.h"
#include "kernel/kernel_exchange.h"
#include "kernel/kernel_healing.h"
#include "kernel/kernel_develop.h"
#include "kernel/kernel_identity.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_info.h"

namespace construe::kernel {

class Kernel : public KernelBuild,
               public KernelBoolean,
               public KernelTopology,
               public KernelMass,
               public KernelMeasure,
               public KernelGeometry,
               public KernelProjection,
               public KernelTessellation,
               public KernelExchange,
               public KernelHealing,
               public KernelDevelop,
               public KernelIdentity {
public:
    virtual ~Kernel() = default;
};

}
