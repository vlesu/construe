// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "femesh/femesh.h"
#include "kernel/queries.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <unordered_map>
#include <vector>

namespace construe::femesh::detail {

inline constexpr int FEMESH_ALGO_VERSION = 1;
inline constexpr double FEMESH_CHORD_REL = 0.02;
inline constexpr double FEMESH_ANGLE = 0.3;
inline constexpr double FEMESH_QUALITY_MIN = 0.02;
inline constexpr double FEMESH_VOLUME_TOL = 2e-3;
inline constexpr int FEMESH_WALL_LAYERS = 2;
inline constexpr double FEMESH_RADIUS_EDGE = 2.0;
inline constexpr int FEMESH_SIZE_GRID = 64;
inline constexpr int FEMESH_SMOOTH_PASSES = 4;
inline constexpr double FEMESH_WELD_REL = 1e-9;
inline constexpr double FEMESH_SKINNY_DEG = 20.0;
inline constexpr double FEMESH_SKINNY_MIN_REL = 0.3;
inline constexpr double FEMESH_COLLAPSE_REL = 0.25;
inline constexpr double FEMESH_CURVE_ANGLE = 0.5;
inline constexpr double FEMESH_FLIP_MIN_ANGLE = 0.01;

struct Surface {
    std::vector<Point3> points;
    std::vector<std::array<int, 3>> tris;
    std::vector<int> face;
    std::vector<int> faces;
};

class SizeField {
public:
    void build(const Point3& lo, const Point3& hi, double global, double growth);
    void addSource(const Point3& p, double h);
    void addSegment(const Point3& a, const Point3& b, double h);
    void addTriangle(const Point3& a, const Point3& b, const Point3& c, double h);
    void finish();
    double at(const Point3& p) const;
    double global() const { return global_; }
    double smallest() const { return smallest_; }
    double cell() const { return cell_; }

private:
    int index(int i, int j, int k) const { return (k * ny_ + j) * nx_ + i; }
    Point3 lo_ = Point3::Zero();
    double cell_ = 1, global_ = 1, growth_ = 1.3, smallest_ = 1;
    int nx_ = 1, ny_ = 1, nz_ = 1;
    std::vector<double> h_;
};

struct FaceGeometry {
    std::shared_ptr<const kernel::GeometryEvaluator> eval;
    Point3 project(const Point3& q) const;
};

void flipToDelaunay(Surface& s);

Result<Surface> surfaceMesh(const kernel::Kernel& k, const kernel::Shape& shape, const MeshParams& params, SizeField& field,
                            std::vector<FaceGeometry>& faces, const Cancel* cancel);

Point3 surfacePoint(const std::vector<FaceGeometry>& faces, int fa, int fb, const Point3& a, const Point3& b);

struct LinearMesh {
    std::vector<Point3> points;
    std::vector<std::array<int, 4>> tets;
    std::vector<int> region;
};
Result<LinearMesh> tetrahedralize(Surface& surface, const std::vector<FaceGeometry>& faces, const SizeField& field, int maxElements,
                                  const Cancel* cancel);

double radiusRatio(const Point3& a, const Point3& b, const Point3& c, const Point3& d);
double minDihedral(const Point3& a, const Point3& b, const Point3& c, const Point3& d);

}
