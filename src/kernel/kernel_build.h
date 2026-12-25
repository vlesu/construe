// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/cancel.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "kernel/history.h"
#include "kernel/kernel_export.h"
#include "kernel/kernel_fwd.h"
#include "kernel/operation_params.h"
#include "kernel/profile.h"
#include "kernel/shape.h"
#include "kernel/solid_spec.h"

#include <string>
#include <vector>

namespace construe::kernel {

class CONSTRUE_KERNEL_API KernelBuild {
public:

    virtual Result<OpResult> extrude(const Profile& p, const Extent& extent, bool reverse, const Cancel* cancel = nullptr) const = 0;
    virtual Result<OpResult> revolve(const Profile& p, const Axis& axis, const RevolveExtent& extent,
                                     const Cancel* cancel = nullptr) const = 0;
    virtual Result<OpResult> transform(const Shape& s, const Motion& m, const Cancel* cancel = nullptr) const = 0;
    virtual Result<OpResult> shell(const Shape& body, const std::vector<int>& removeFaces, double thickness, bool outward,
                                   const Cancel* cancel = nullptr) const = 0;
    virtual Result<OpResult> draft(const Shape& body, const std::vector<int>& faces, const Point3& neutralPoint, const Vec3& pull,
                                   double angle, const Cancel* cancel = nullptr) const = 0;
    virtual Result<OpResult> loft(const std::vector<Profile>& sections, const Cancel* cancel = nullptr) const = 0;
    virtual Result<OpResult> helicalSweep(const Profile& p, const Axis& axis, double pitch, double turns,
                                          const Cancel* cancel = nullptr) const = 0;
    virtual Result<OpResult> pipeSweep(const Profile& p, const std::vector<PathSegment>& path,
                                       const Cancel* cancel = nullptr) const = 0;
    virtual Result<OpResult> pipeSweepWith(const Profile& p, const std::vector<PathSegment>& path, const SweepOptions& o,
                                           const Cancel* cancel = nullptr) const;
    virtual Result<OpResult> loftAlong(const std::vector<Profile>& sections, const std::vector<PathSegment>& path, const SweepOptions& o,
                                       const Cancel* cancel = nullptr) const;
    virtual Result<Shape> solidFromFaces(const SolidSpec& spec, const Cancel* cancel = nullptr) const = 0;
    virtual Result<Shape> solidFromMesh(const MeshSpec& mesh, const Cancel* cancel = nullptr) const = 0;
    virtual Result<Shape> solidFromSurface(const BSplineSurfaceSpec& surface, const Cancel* cancel = nullptr) const;
    virtual Result<Shape> prismFromSurface(const BSplineSurfaceSpec& surface, const Vec3& dir, const Cancel* cancel = nullptr) const;

protected:
    ~KernelBuild() = default;
};

CONSTRUE_KERNEL_API const KernelBuild& build(const Kernel& k);

}
