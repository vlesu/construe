// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "cam/cam_export.h"
#include "cam/machining.h"
#include "cam/planning.h"

#include "base_error/cancel.h"
#include "base_error/error.h"
#include "cutsim/stock.h"
#include "kernel/kernel_fwd.h"
#include "kernel/shape.h"

#include <cstddef>
#include <limits>
#include <vector>

namespace construe::cam {

struct SimulationParams {
    double step = 0.5;
    double tolerance = 0.05;
    double chord = 0.05;
    size_t limit = std::numeric_limits<size_t>::max();
};

struct SimCollision {
    size_t setup = 0;
    std::string operation;
    cutsim::Collision at;
};

struct MachiningSimulation {
    bool lathe = false;
    size_t segments = 0;
    size_t total = 0;
    size_t setup = 0;
    std::string operation;
    Point3 tool = Point3::Zero();
    std::vector<SimCollision> collisions;
    cutsim::Comparison comparison;
    cutsim::SurfaceMesh surface;
    double volume = 0, partVolume = 0;
};

CONSTRUE_CAM_API Result<MachiningSimulation> simulateMachining(const kernel::Kernel& k, const Machining& m, const kernel::Shape& part,
                                                               const StockShape& stock, const std::vector<std::vector<OperationPath>>& paths,
                                                               const SimulationParams& p, const Cancel* cancel = nullptr);

}
