// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "kernel/surface_axis.h"

#include <optional>

namespace construe::kernel {

bool hasRevolutionAxis(const SurfaceInfo& s) {
    using K = SurfaceInfo::Kind;
    return s.kind == K::Cylinder || s.kind == K::Cone || s.kind == K::Torus || (s.kind == K::Other && s.otherKind == "revolution");
}

std::optional<AxisLine> revolutionAxis(const SurfaceInfo& s) {
    if (!hasRevolutionAxis(s) || s.dir.norm() <= 0) return std::nullopt;
    return AxisLine{s.point, s.dir.normalized()};
}

std::optional<AxisLine> circleAxis(const CurveInfo& c) {
    if (c.kind != CurveInfo::Kind::Circle || c.axis.norm() <= 0) return std::nullopt;
    return AxisLine{c.center, c.axis.normalized()};
}

const char* noAxisDetail(const SurfaceInfo& s) {
    return s.kind == SurfaceInfo::Kind::Sphere ? "sphere has no axis" : "face has no axis";
}

}
