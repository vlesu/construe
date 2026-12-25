// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "toolpath/operations.h"
#include "toolpath/toolpath_internal.h"

#include "base_geom/geom2.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_tessellation.h"
#include "kernel/tessellation.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace construe::toolpath {

namespace {

constexpr double NEG = -std::numeric_limits<double>::infinity();

template <class F>
double concaveMax(F f, double a, double b, double* at = nullptr) {
    const double g = (std::sqrt(5.0) - 1) / 2;
    double x1 = b - g * (b - a), x2 = a + g * (b - a);
    double f1 = f(x1), f2 = f(x2);
    for (int i = 0; i < TOOLPATH_SEARCH_STEPS; ++i) {
        if (f1 < f2) {
            a = x1, x1 = x2, f1 = f2, x2 = a + g * (b - a), f2 = f(x2);
        } else {
            b = x2, x2 = x1, f2 = f1, x1 = b - g * (b - a), f1 = f(x1);
        }
    }
    double best = std::max({f(a), f(b), f1, f2});
    if (at) *at = best == f(a) ? a : best == f(b) ? b : (f1 > f2 ? x1 : x2);
    return best;
}

double triangleContact(const ToolShape& tool, const Point2& xy, const Point3& A, const Point3& B, const Point3& C) {
    const double R = tool.diameter / 2;
    double best = NEG;
    auto value = [&](const Point3& q) {
        const double r = std::hypot(q.x() - xy.x(), q.y() - xy.y());
        if (r > R) return NEG;
        return q.z() - cutterHeightAt(tool, r);
    };
    for (const Point3* v : {&A, &B, &C}) best = std::max(best, value(*v));
    for (const auto& [P, Q] : {std::pair{&A, &B}, std::pair{&B, &C}, std::pair{&C, &A}}) {
        const Vec2 d(Q->x() - P->x(), Q->y() - P->y());
        const Vec2 w(P->x() - xy.x(), P->y() - xy.y());
        const double a = d.squaredNorm(), b = 2 * w.dot(d), c = w.squaredNorm() - R * R;
        if (a < 1e-18) continue;
        const double disc = b * b - 4 * a * c;
        if (disc < 0) continue;
        const double s0 = std::max(0.0, (-b - std::sqrt(disc)) / (2 * a)), s1 = std::min(1.0, (-b + std::sqrt(disc)) / (2 * a));
        if (s0 > s1) continue;
        best = std::max(best, concaveMax([&](double s) { return value(*P + (*Q - *P) * s); }, s0, s1));
    }
    const Vec3 nrm = (B - A).cross(C - A);
    if (std::abs(nrm.z()) > 1e-12) {
        const Vec2 grad(-nrm.x() / nrm.z(), -nrm.y() / nrm.z());
        const double z0 = A.z() + grad.dot(Vec2(xy.x() - A.x(), xy.y() - A.y()));
        const double g = grad.norm();
        const Vec2 dir = g > 1e-12 ? Vec2(grad / g) : Vec2(1, 0);
        double t = 0;
        const double v = concaveMax([&](double s) { return z0 + g * s - cutterHeightAt(tool, s); }, 0, R, &t);
        const Point2 q = xy + dir * t;
        const std::vector<Point2> tri{Point2(A.x(), A.y()), Point2(B.x(), B.y()), Point2(C.x(), C.y())};
        if (geom2::pointInPolygon(tri, q)) best = std::max(best, v);
    }
    return best;
}

}

Result<Mesh> meshOf(const kernel::Kernel& k, const kernel::Shape& s, double chord, const Cancel* cancel) {
    auto t = kernel::tessellation(k).tessellate(s, kernel::TessParams(chord, TOOLPATH_MESH_ANGLE), cancel);
    if (!t) return t.error();
    Mesh m;
    for (const auto& f : t->faces) {
        const int base = int(m.vertices.size());
        for (size_t i = 0; i + 2 < f.positions.size(); i += 3) m.vertices.emplace_back(f.positions[i], f.positions[i + 1], f.positions[i + 2]);
        for (size_t i = 0; i + 2 < f.triangles.size(); i += 3)
            m.triangles.push_back({base + int(f.triangles[i]), base + int(f.triangles[i + 1]), base + int(f.triangles[i + 2])});
    }
    return m;
}

double dropCutter(const Mesh& mesh, const ToolShape& tool, const Point2& xy, double zFloor) {
    const double R = tool.diameter / 2;
    double z = zFloor;
    for (const auto& t : mesh.triangles) {
        const Point3& A = mesh.vertices[size_t(t[0])];
        const Point3& B = mesh.vertices[size_t(t[1])];
        const Point3& C = mesh.vertices[size_t(t[2])];
        if (std::max({A.x(), B.x(), C.x()}) < xy.x() - R || std::min({A.x(), B.x(), C.x()}) > xy.x() + R ||
            std::max({A.y(), B.y(), C.y()}) < xy.y() - R || std::min({A.y(), B.y(), C.y()}) > xy.y() + R)
            continue;
        if (std::max({A.z(), B.z(), C.z()}) <= z) continue;
        z = std::max(z, triangleContact(tool, xy, A, B, C));
    }
    return z;
}

Toolpath finishParallel(const Mesh& mesh, const ToolShape& tool, const BBox2& area, double stepover, double step, bool alongY, double zFloor,
                        const Motion2& m, const Cancel* cancel) {
    Toolpath p;
    stepover = std::max(stepover, 0.01);
    step = std::max(step, 0.01);
    const int ax = alongY ? 1 : 0, cr = 1 - ax;
    const double c0 = area.min()[cr], c1 = area.max()[cr], a0 = area.min()[ax], a1 = area.max()[ax];
    const int nLines = std::max(1, int(std::ceil((c1 - c0) / stepover - 1e-9)));
    const int nPts = std::max(1, int(std::ceil((a1 - a0) / step - 1e-9)));
    auto pt = [&](double a, double c) {
        Point2 q;
        q[ax] = a, q[cr] = c;
        return q;
    };
    for (int i = 0; i <= nLines; ++i) {
        if (cancelled(cancel)) return Toolpath{};
        const double c = c0 + (c1 - c0) * i / nLines;
        const bool forward = i % 2 == 0;
        for (int j = 0; j <= nPts; ++j) {
            const int jj = forward ? j : nPts - j;
            const double a = a0 + (a1 - a0) * jj / nPts;
            const Point2 q = pt(a, c);
            const double z = dropCutter(mesh, tool, q, zFloor);
            Move mv;
            if (i == 0 && j == 0) {
                mv.kind = MoveKind::Rapid;
                mv.to = Point3(q.x(), q.y(), m.clearance);
                p.moves.push_back(mv);
                mv.to = Point3(q.x(), q.y(), z + m.retract);
                mv.role = MoveRole::Approach;
                p.moves.push_back(mv);
                mv = Move{};
                mv.kind = MoveKind::Feed;
                mv.role = MoveRole::Approach;
                mv.feed = m.plunge;
                mv.to = Point3(q.x(), q.y(), z);
                p.moves.push_back(mv);
                continue;
            }
            mv.kind = MoveKind::Feed;
            mv.role = MoveRole::Cut;
            mv.feed = m.feed;
            mv.to = Point3(q.x(), q.y(), z);
            p.moves.push_back(mv);
        }
    }
    if (!p.moves.empty()) {
        Move up;
        up.kind = MoveKind::Rapid;
        up.role = MoveRole::Retract;
        up.to = Point3(p.moves.back().to.x(), p.moves.back().to.y(), m.clearance);
        p.moves.push_back(up);
    }
    return p;
}

Result<Toolpath> rough3d(const kernel::Kernel& k, const kernel::Shape& part, const std::vector<Loop>& stockRegion, const RoughParams& rp,
                         const Motion2& m, const Cancel* cancel) {
    Toolpath out;
    std::vector<Loop> shadow;
    const auto levels = depthLevels(rp.zTop, rp.zBottom, rp.stepdown);
    double zAbove = rp.zTop;
    for (double z : levels) {
        if (cancelled(cancel)) return Error("TOOLPATH_CANCELLED");
        for (double zs : {0.5 * (z + zAbove), z + TOOLPATH_SLICE_LIFT}) {
            auto sec = sliceRegions(k, part, zs, TOOLPATH_SECTION_CHORD);
            if (!sec) return sec.error();
            std::vector<Loop> all = shadow;
            all.insert(all.end(), sec->begin(), sec->end());
            shadow = unionLoops(all);
        }
        const std::vector<Loop> keep = offsetLoops(shadow, rp.toolRadius + rp.stock);
        std::vector<Loop> allowed = subtractLoops(offsetLoops(stockRegion, rp.toolRadius * TOOLPATH_STOCK_OVERLAP), keep);
        if (!allowed.empty()) {
            PocketParams pp;
            pp.toolRadius = 0;
            pp.stepover = rp.stepover;
            pp.spiral = true;
            pp.outsideIn = true;
            pp.zTop = zAbove;
            pp.zBottom = z;
            pp.stepdown = zAbove - z + 1;
            const Toolpath layer = pocket(allowed, pp, m);
            out.moves.insert(out.moves.end(), layer.moves.begin(), layer.moves.end());
        }
        zAbove = z;
    }
    return out;
}

Result<Toolpath> finishLevels(const kernel::Kernel& k, const kernel::Shape& part, double toolRadius, double zTop, double zBottom, double stepdown,
                              const Motion2& m, const Cancel* cancel) {
    Toolpath out;
    for (double z : depthLevels(zTop, zBottom, stepdown)) {
        if (cancelled(cancel)) return Error("TOOLPATH_CANCELLED");
        auto sec = sliceRegions(k, part, z + TOOLPATH_SLICE_LIFT, TOOLPATH_SECTION_CHORD);
        if (!sec) return sec.error();
        if (sec->empty()) continue;
        ContourParams c;
        c.offset = toolRadius;
        c.outside = true;
        c.zTop = z;
        c.zBottom = z;
        c.stepdown = 1;
        c.leadRadius = std::max(0.5, toolRadius / 2);
        const Toolpath t = contour(*sec, c, m);
        out.moves.insert(out.moves.end(), t.moves.begin(), t.moves.end());
    }
    return out;
}

}
