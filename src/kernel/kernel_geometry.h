// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "base_geom/math.h"
#include "kernel/kernel_export.h"
#include "kernel/kernel_fwd.h"
#include "kernel/queries.h"
#include "kernel/shape.h"

#include <memory>
#include <vector>

namespace construe::kernel {

class KernelGeometry {
public:

    virtual Vec3 faceNormalAt(const Shape& s, int face, const Point3& p) const = 0;
    virtual double distanceToFace(const Shape& s, int face, const Point3& p) const = 0;
    virtual Point3 closestPointOnFace(const Shape& s, int face, const Point3& p) const = 0;
    virtual double distanceToEdge(const Shape& s, int edge, const Point3& p) const = 0;
    virtual bool rayHitsShape(const Shape& s, const Point3& p, const Vec3& d, double tMin) const = 0;
    virtual SurfaceInfo faceSurface(const Shape& s, int face) const = 0;
    virtual CurveInfo edgeCurve(const Shape& s, int logicalEdge) const = 0;
    virtual Result<std::shared_ptr<const GeometryEvaluator>> faceEvaluator(const Shape& s, int face) const = 0;
    virtual Result<std::shared_ptr<const GeometryEvaluator>> edgeEvaluator(const Shape& s, int logicalEdge) const = 0;
    virtual Result<Point3> extremePoint(const Shape& s, const CurveSet& q, const Vec3& dir) const = 0;
    virtual Result<std::vector<std::vector<Point3>>> curvePoints(const Shape& s, const CurveSet& q, double deflection) const = 0;

protected:
    ~KernelGeometry() = default;
};

CONSTRUE_KERNEL_API const KernelGeometry& geometry(const Kernel& k);

}
