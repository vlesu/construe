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

#include <vector>

namespace construe::cam {

struct FaceInfo {
    kernel::SurfaceInfo surface;
    Point3 centroid = Point3::Zero();
    double area = 0;
    std::vector<Point3> samples;
    std::vector<Vec3> normals;
    std::vector<Point3> points;
    double span = 0;
    bool concaveCylinder = false;
};

struct BodyInfo {
    std::vector<FaceInfo> faces;
    BBox3 box;
};

Result<BodyInfo> analyzeBody(const kernel::Kernel& k, const kernel::Shape& body, int samples, const Cancel* cancel);

struct HoleInfo {
    int face = 0;
    double diameter = 0;
    Vec3 axis = Vec3::UnitZ();
    Point3 entry = Point3::Zero();
    double depth = 0;
    bool through = false, flatBottom = false, inclinedEntry = false;
};
std::vector<HoleInfo> findHoles(const kernel::Kernel& k, const kernel::Shape& body, const BodyInfo& info);

std::vector<int> adjacentFaces(const kernel::Kernel& k, const kernel::Shape& body, int f);

std::pair<double, double> extent(const std::vector<Point3>& pts, const Vec3& d);

std::pair<int, double> firstHit(const kernel::Kernel& k, const kernel::Shape& body, const Point3& p, const Vec3& d);

}
