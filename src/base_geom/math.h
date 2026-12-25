// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include <Eigen/Core>
#include <Eigen/Geometry>

namespace construe {

using Vec2 = Eigen::Vector2d;
using Vec3 = Eigen::Vector3d;
using Point2 = Eigen::Vector2d;
using Point3 = Eigen::Vector3d;
using Mat2 = Eigen::Matrix2d;
using Mat3 = Eigen::Matrix3d;
using Quat = Eigen::Quaterniond;
using Transform3 = Eigen::Isometry3d;
using BBox2 = Eigen::AlignedBox2d;
using BBox3 = Eigen::AlignedBox3d;

static_assert(alignof(Vec2) <= alignof(double), "Eigen over-alignment is on: EIGEN_MAX_STATIC_ALIGN_BYTES=0 lost");
static_assert(alignof(Transform3) <= alignof(double), "Eigen over-alignment is on: EIGEN_MAX_STATIC_ALIGN_BYTES=0 lost");
static_assert(alignof(Eigen::Quaterniond) <= alignof(double),
              "Eigen over-alignment is on: EIGEN_MAX_STATIC_ALIGN_BYTES=0 lost");
static_assert(alignof(Eigen::Matrix2d) <= alignof(double),
              "Eigen over-alignment is on: EIGEN_MAX_STATIC_ALIGN_BYTES=0 lost");
static_assert(alignof(Eigen::Vector4d) <= alignof(double),
              "Eigen over-alignment is on: EIGEN_MAX_STATIC_ALIGN_BYTES=0 lost");
static_assert(alignof(Eigen::Matrix4d) <= alignof(double),
              "Eigen over-alignment is on: EIGEN_MAX_STATIC_ALIGN_BYTES=0 lost");

struct Plane {
    Point3 origin = Point3::Zero();
    Vec3 x = Vec3::UnitX();
    Vec3 y = Vec3::UnitY();
    Vec3 normal = Vec3::UnitZ();

    Point3 toWorld(const Point2& uv) const { return origin + uv.x() * x + uv.y() * y; }

    Point2 toLocal(const Point3& p) const {
        const Vec3 d = p - origin;
        return {d.dot(x), d.dot(y)};
    }
};

}
