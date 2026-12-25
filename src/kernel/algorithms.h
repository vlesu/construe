// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "base_geom/math.h"
#include "kernel/kernel_export.h"
#include "kernel/kernel_fwd.h"
#include "kernel/profile.h"
#include "kernel/queries.h"
#include "kernel/shape.h"

#include <functional>
#include <optional>
#include <utility>

namespace construe::kernel {

CONSTRUE_KERNEL_API Vec3 seamDirection(const Vec3& dir);

CONSTRUE_KERNEL_API Result<ProfileInfo> validateProfile(const Profile& p, Profile* normalized = nullptr);

CONSTRUE_KERNEL_API CanonicalTopology canonicalTopology(const Kernel& k, const Shape& s);

CONSTRUE_KERNEL_API std::vector<int> chainOrder(const LogicalEdge& L, const std::function<std::pair<int, int>(int)>& edgeVertices);
CONSTRUE_KERNEL_API std::vector<int> chainOrder(const Kernel& k, const Shape& s, const LogicalEdge& L);

CONSTRUE_KERNEL_API double throughAllDepth(const Kernel& k, const Shape& bounds, const Point3& origin, const Vec3& direction);

CONSTRUE_KERNEL_API Point3 logicalEdgeKey(const Kernel& k, const Shape& s, const LogicalEdge& e);

CONSTRUE_KERNEL_API std::optional<std::pair<double, double>> axialRange(const Kernel& k, const Shape& sh, int face, const Point3& p, const Vec3& a);
CONSTRUE_KERNEL_API bool nearestParameters(const GeometryEvaluator& g, const Point3& q, double* prm);

inline constexpr int KERNEL_OUTLINE_GRID = 96;
inline constexpr double KERNEL_OUTLINE_TOL = 1e-4;
inline constexpr int KERNEL_OUTLINE_REFINE = 40;
inline constexpr int KERNEL_OUTLINE_MARGIN = 2;
CONSTRUE_KERNEL_API std::vector<std::vector<Point3>> faceSilhouette(const Kernel& k, const Shape& s, int face, const Vec3& d);
CONSTRUE_KERNEL_API std::vector<std::vector<Point3>> facePlaneSection(const Kernel& k, const Shape& s, int face, const Point3& O, const Vec3& n);

}
