// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/cancel.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "femesh/femesh_export.h"
#include "kernel/kernel_fwd.h"
#include "kernel/shape.h"

#include <array>
#include <vector>

namespace construe::femesh {

struct LocalSize {
    enum class Kind { Face, Edge, Vertex };
    Kind kind = Kind::Face;
    int index = 0;
    double size = 0;
};

struct MeshParams {
    double size = 0;
    double growth = 1.3;
    std::vector<LocalSize> local;
    int maxElements = 2000000;
};

struct BoundaryTriangle {
    std::array<int, 6> nodes{};
    int face = -1;
};

struct TetMesh {
    std::vector<Point3> nodes;
    std::vector<std::array<int, 10>> tets;
    std::vector<int> region;
    std::vector<BoundaryTriangle> boundary;
};

struct Quality {
    int nodes = 0, elements = 0;
    double worst = 1;
    double minDihedralDeg = 90;
    int below = 0;
    double belowShare = 0;
    bool jacobianPositive = true;
};

CONSTRUE_FEMESH_API Result<TetMesh> buildMesh(const kernel::Kernel& k, const kernel::Shape& shape, const MeshParams& params,
                                              const Cancel* cancel = nullptr);

CONSTRUE_FEMESH_API Quality quality(const TetMesh& mesh, double threshold = -1);

CONSTRUE_FEMESH_API double volume(const TetMesh& mesh);

CONSTRUE_FEMESH_API double qualityThreshold();
CONSTRUE_FEMESH_API double volumeTolerance();

struct ContactPair {
    int faceA = -1, faceB = -1;
    double area = 0;
};

CONSTRUE_FEMESH_API Result<std::vector<ContactPair>> contactPairs(const kernel::Kernel& k, const kernel::Shape& a,
                                                                  const kernel::Shape& b, double tolerance);

CONSTRUE_FEMESH_API int algoVersion();

}
