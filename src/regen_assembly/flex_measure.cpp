// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen_assembly/assembly_solve.h"

#include <algorithm>
#include <cmath>

namespace construe::regen {

namespace {

using K = MatePrimitive::Kind;

bool isLine(const MatePrimitive& p) { return p.kind == K::Axis || p.kind == K::Line; }

std::optional<Vec3> directionOf(const MatePrimitive& p) {
    if (p.kind == K::Point) return std::nullopt;
    return p.w.normalized();
}

double pointLine(const Vec3& x, const MatePrimitive& l) {
    const Vec3 w = l.w.normalized();
    const Vec3 d = x - l.p;
    return (d - d.dot(w) * w).norm();
}

}

std::optional<double> flexMeasure(const kernel::Kernel& k, const AssemblyState& st, const std::string& a, const std::string& b,
                                  const std::string& kind) {
    const auto pa = worldMatePrimitive(k, st, a);
    const auto pb = worldMatePrimitive(k, st, b);
    if (!pa || !pb) return std::nullopt;
    if (kind == "angle") {
        const auto da = directionOf(*pa), db = directionOf(*pb);
        if (!da || !db) return std::nullopt;
        return std::acos(std::clamp(da->dot(*db), -1.0, 1.0));
    }
    if (kind == "axisDistance") {
        if (!isLine(*pa) || !isLine(*pb)) return std::nullopt;
        const Vec3 n = pa->w.normalized().cross(pb->w.normalized());
        if (n.norm() < 1e-9) return pointLine(pb->p, *pa);
        return std::abs((pb->p - pa->p).dot(n.normalized()));
    }
    if (pa->kind == K::Plane) return std::abs((pb->p - pa->p).dot(pa->w.normalized()));
    if (pb->kind == K::Plane) return std::abs((pa->p - pb->p).dot(pb->w.normalized()));
    if (isLine(*pa) && pb->kind == K::Point) return pointLine(pb->p, *pa);
    if (isLine(*pb) && pa->kind == K::Point) return pointLine(pa->p, *pb);
    return (pb->p - pa->p).norm();
}

}
