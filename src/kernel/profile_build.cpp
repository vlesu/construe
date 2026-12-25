// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "kernel/profile_build.h"

#include <string>
#include <vector>

namespace construe::kernel {

Profile polygonProfile(const Plane& pl, const std::vector<Point3>& pts, int firstId, bool skipDegenerate) {
    Profile p;
    p.plane = pl;
    for (size_t i = 0; i < pts.size(); ++i) {
        const Point3& a = pts[i];
        const Point3& b = pts[(i + 1) % pts.size()];
        if (skipDegenerate && (b - a).norm() < 1e-12) continue;
        Segment3 s;
        s.id = "s" + std::to_string(firstId + int(i));
        s.kind = Segment3::Kind::Line;
        s.p1 = a;
        s.p2 = b;
        p.outer.segments.push_back(s);
    }
    return p;
}

}
