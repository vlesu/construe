// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "regen/assembly.h"
#include "kernel/operation_params.h"
#include "regen/assembly_model.h"

#include <Eigen/Core>

namespace construe::regen {

inline Eigen::Matrix3d reflectionMatrix(const Vec3& n) { return Eigen::Matrix3d::Identity() - 2 * n * n.transpose(); }

}
