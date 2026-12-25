// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "base_error/error.h"
#include "base_geom/math.h"
#include "regen/frame_profile.h"
#include "sketch/sketch.h"

#include <array>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace construe::regen::frame {

inline constexpr double FRAME_JOINT_TOL = 1e-6;
inline constexpr double FRAME_MIN_LENGTH = 1e-6;
inline constexpr double FRAME_PARALLEL_TOL = 1e-9;
inline constexpr double FRAME_MIN_CUT_COS = 0.0174524;
inline constexpr double FRAME_EXTEND_MARGIN = 1.0;
inline constexpr double FRAME_TRIM_TOL = 1e-5;
inline constexpr double FRAME_TRIM_MIN_VOLUME = 1e-6;
inline constexpr double FRAME_SPLINE_TOL = 1e-4;
inline constexpr int FRAME_SPLINE_SAMPLES = 64;
inline constexpr int FRAME_SPLINE_POINTS = 32;
inline constexpr double FRAME_BEND_RADIUS_TOL = 0.01;

struct Placement {
    Point2 anchor = Point2::Zero();
    Point2 offset = Point2::Zero();
    double angle = 0;
    bool mirror = false;
    Point2 apply(const Point2& s) const;
};

struct MemberFrame {
    Point3 origin = Point3::Zero();
    Vec3 x = Vec3::UnitX(), y = Vec3::UnitY(), z = Vec3::UnitZ();
    Point3 toWorld(const Point3& local) const { return origin + local.x() * x + local.y() * y + local.z() * z; }
    Vec3 dirToWorld(const Vec3& v) const { return v.x() * x + v.y() * y + v.z() * z; }
    Point3 toLocal(const Point3& w) const {
        const Vec3 d = w - origin;
        return {d.dot(x), d.dot(y), d.dot(z)};
    }
    Vec3 dirToLocal(const Vec3& v) const { return {v.dot(x), v.dot(y), v.dot(z)}; }
};
MemberFrame memberFrame(const Point3& start, const Point3& end, const Vec3& sketchNormal);

struct EndPlane {
    Point3 q = Point3::Zero();
    Vec3 m = Vec3::UnitZ();
};

struct EndInfo {
    Vec3 u = Vec3::UnitZ();
    std::vector<Vec3> corners;
};

enum class Corner { Miter, Butt1, Butt2, None };
enum class JointKind { Processed, Free, Overlap };

struct JointResult {
    JointKind kind = JointKind::Free;
    EndPlane a, b;
};
JointResult joint(const Point3& P, const EndInfo& a, const EndInfo& b, Corner corner, double gap);

}
