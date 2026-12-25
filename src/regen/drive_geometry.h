// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_geom/math.h"
#include "drive/curve.h"
#include "kernel/profile.h"

#include <cmath>
#include <string>

namespace construe::regen::detail {

inline kernel::Loop3 toKernelLoop(const drive::Loop& l, const Plane& pl, const std::string& prefix) {
    kernel::Loop3 out;
    int n = 0;
    for (const auto& s : l) {
        kernel::Segment3 k;
        k.id = prefix + std::to_string(++n);
        if (s.kind == drive::Seg::Kind::Line) {
            k.kind = kernel::Segment3::Kind::Line;
            k.p1 = pl.toWorld(s.a), k.p2 = pl.toWorld(s.b);
        } else {
            k.kind = kernel::Segment3::Kind::Arc;
            k.center = pl.toWorld(s.center), k.radius = s.radius;
            k.start = pl.toWorld(s.ccw ? s.a : s.b), k.end = pl.toWorld(s.ccw ? s.b : s.a);
            k.reversed = !s.ccw;
        }
        out.segments.push_back(std::move(k));
    }
    return out;
}

inline kernel::Loop3 circleLoop(const Plane& pl, double r, const std::string& id) {
    kernel::Segment3 c;
    c.id = id;
    c.kind = kernel::Segment3::Kind::Circle;
    c.center = pl.origin, c.radius = r;
    kernel::Loop3 l;
    l.segments.push_back(c);
    return l;
}

inline drive::Loop polygon(const std::vector<Point2>& pts) {
    drive::Loop l;
    for (size_t i = 0; i < pts.size(); ++i) {
        drive::Seg s;
        s.kind = drive::Seg::Kind::Line;
        s.a = pts[i], s.b = pts[(i + 1) % pts.size()];
        l.push_back(s);
    }
    return l;
}

inline drive::Loop annulusSector(double r0, double r1, double t0, double t1) {
    auto P = [](double r, double a) { return Point2(r * std::cos(a), r * std::sin(a)); };
    drive::Seg outer, l1, inner, l2;
    outer.kind = drive::Seg::Kind::Arc, outer.radius = r1, outer.a = P(r1, t0), outer.b = P(r1, t1), outer.ccw = true;
    l1.kind = drive::Seg::Kind::Line, l1.a = P(r1, t1), l1.b = P(r0, t1);
    inner.kind = drive::Seg::Kind::Arc, inner.radius = r0, inner.a = P(r0, t1), inner.b = P(r0, t0), inner.ccw = false;
    l2.kind = drive::Seg::Kind::Line, l2.a = P(r0, t0), l2.b = P(r1, t0);
    return {outer, l1, inner, l2};
}

}
