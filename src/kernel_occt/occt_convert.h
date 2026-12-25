// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "kernel/profile.h"
#include "kernel/projection.h"

#include <gp_Ax2.hxx>
#include <gp_Circ.hxx>
#include <gp_Dir.hxx>
#include <gp_Elips.hxx>
#include <gp_Pnt.hxx>
#include <gp_Vec.hxx>

#include <algorithm>
#include <cmath>

namespace construe::kernel::occt {

inline gp_Pnt toPnt(const Point3& p) { return gp_Pnt(p.x(), p.y(), p.z()); }
inline gp_Dir toDir(const Vec3& v) { return gp_Dir(v.x(), v.y(), v.z()); }
inline gp_Vec toVec(const Vec3& v) { return gp_Vec(v.x(), v.y(), v.z()); }
inline Point3 fromPnt(const gp_Pnt& p) { return {p.X(), p.Y(), p.Z()}; }
inline Vec3 fromDir(const gp_Dir& d) { return {d.X(), d.Y(), d.Z()}; }

inline constexpr double UNIT_VECTOR_TOL = 1e-9;

inline bool isUnit(const Vec3& v) { return v.allFinite() && std::abs(v.norm() - 1) <= UNIT_VECTOR_TOL; }

inline gp_Ax2 viewFrame(const ViewDirection& view, const gp_Pnt& origin = gp_Pnt(0, 0, 0)) {
    return gp_Ax2(origin, toDir(view.toViewer), toDir(view.up.cross(view.toViewer)));
}

inline gp_Circ segmentCircle(const Segment3& s, const Plane& plane) {
    return gp_Circ(gp_Ax2(toPnt(s.center), toDir(plane.normal), toDir(plane.x)), s.radius);
}

inline gp_Elips segmentEllipse(const Segment3& s, const Plane& plane) {
    const bool swap = s.radius < s.minorRadius;
    const Vec3 major = swap ? Vec3(plane.normal.cross(s.xDir)) : s.xDir;
    return gp_Elips(gp_Ax2(toPnt(s.center), toDir(plane.normal), toDir(major)), std::max(s.radius, s.minorRadius),
                    std::min(s.radius, s.minorRadius));
}

}
