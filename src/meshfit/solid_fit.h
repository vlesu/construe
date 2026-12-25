// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/cancel.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "kernel/kernel_fwd.h"
#include "kernel/queries.h"
#include "kernel/shape.h"
#include "kernel/solid_spec.h"
#include "meshfit/meshfit_export.h"

#include <array>
#include <cstdint>
#include <vector>

namespace construe::meshfit {

using kernel::SurfaceSpec;
using Kind = kernel::SurfaceInfo::Kind;

struct Mesh {
    std::vector<Point3> vertices;
    std::vector<std::array<uint32_t, 3>> triangles;
};

#ifdef CONSTRUE_OPTIMIZED_BUILD
inline constexpr double MESHFIT_TIME_LIMIT = 120;
#else
inline constexpr double MESHFIT_TIME_LIMIT = 960;
#endif

struct Params {
    double distTol = 0;
    bool snapGrid = true;
};

struct Region {
    SurfaceSpec surface;
    std::vector<int> triangles;
    double maxDev = 0;
    bool mesh = false;
};

struct SolidFit {
    kernel::SolidSpec solid;
    std::vector<Region> regions;
    double distTol = 0;
    int meshFaces = 0;
};

struct FittedSolid {
    kernel::Shape shape;
    SolidFit fit;
    double deviation = 0;
};

struct MeshParts {
    std::vector<Mesh> shells;
    std::vector<Mesh> sheets;
};

struct ShellNest {
    int outer = 0;
    std::vector<int> cavities;
};

CONSTRUE_MESHFIT_API Result<std::vector<Mesh>> splitShells(const Mesh& mesh);
CONSTRUE_MESHFIT_API double meshVolume(const Mesh& mesh);
CONSTRUE_MESHFIT_API MeshParts splitParts(const Mesh& mesh);
CONSTRUE_MESHFIT_API Result<kernel::Shape> buildSheet(const kernel::Kernel& k, const Mesh& sheet, const Cancel* cancel = nullptr);
CONSTRUE_MESHFIT_API std::vector<ShellNest> nestShells(const std::vector<Mesh>& shells);
CONSTRUE_MESHFIT_API Result<kernel::Shape> cutCavities(const kernel::Kernel& k, const kernel::Shape& outer,
                                                      const std::vector<kernel::Shape>& cavities, const Cancel* cancel = nullptr);

CONSTRUE_MESHFIT_API Result<std::vector<Region>> segmentMesh(const Mesh& mesh, const Params& params = {},
                                                             const Cancel* cancel = nullptr);
CONSTRUE_MESHFIT_API Result<SolidFit> fitSolid(const Mesh& mesh, const Params& params = {},
                                               const Cancel* cancel = nullptr);
CONSTRUE_MESHFIT_API Result<FittedSolid> buildSolid(const kernel::Kernel& k, const Mesh& mesh, const Params& params = {},
                                                    const Cancel* cancel = nullptr);

CONSTRUE_MESHFIT_API double signedDistance(const SurfaceSpec& s, const Point3& p);
CONSTRUE_MESHFIT_API Vec3 surfaceNormal(const SurfaceSpec& s, const Point3& p);

}
