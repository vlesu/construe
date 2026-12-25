// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_geom/math.h"
#include "kernel/kernel_export.h"
#include "kernel/kernel_fwd.h"
#include "kernel/queries.h"
#include "kernel/shape.h"

namespace construe::kernel {

class KernelMeasure {
public:

    virtual BBox3 bbox(const Shape& s) const = 0;
    virtual double faceArea(const Shape& s, int face) const = 0;
    virtual Point3 faceCentroid(const Shape& s, int face) const = 0;
    virtual double edgeLength(const Shape& s, int edge) const = 0;
    virtual Point3 edgeCentroid(const Shape& s, int edge) const = 0;
    virtual Point3 edgeMidpoint(const Shape& s, int edge) const = 0;
    virtual Point3 vertexPoint(const Shape& s, int vertex) const = 0;
    virtual double distanceToShape(const Shape& s, const Point3& p) const = 0;
    virtual ShapeDistance shapeDistance(const Shape& a, const SubShapeRef& ra, const Shape& b, const SubShapeRef& rb) const = 0;

protected:
    ~KernelMeasure() = default;
};

CONSTRUE_KERNEL_API const KernelMeasure& measure(const Kernel& k);

}
