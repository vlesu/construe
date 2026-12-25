// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "rec/rec_internal.h"

#include "base_geom/constants.h"
#include "base_geom/spline.h"
#include "kernel/kernel_build.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_mass.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_projection.h"
#include "kernel/profile.h"

#include <Eigen/Dense>

#include <algorithm>
#include <cmath>
#include <set>
#include <functional>
#include <numeric>

namespace construe::rec::detail {

namespace {
using SK = kernel::SurfaceInfo::Kind;
bool near(double a, double b) { return std::abs(a - b) <= REC_LIN_TOL * 10; }
}

kernel::Curve2 splineAsPrimitive(kernel::Curve2 c) {
    using C2 = kernel::Curve2::Kind;
    if (c.kind != C2::Spline || c.spline.poles.size() < 2) return c;
    const spline::Flat f = spline::expand(c.spline);
    constexpr int N = 64;
    std::vector<Point2> s;
    for (int i = 0; i <= N; ++i) s.push_back(spline::eval(f, f.a + (f.b - f.a) * i / N));
    const Point2 a = s.front(), b = s.back();
    double size = 0;
    for (const auto& p : s) size = std::max(size, (p - a).norm());
    const bool dense = c.spline.poles.size() >= size_t(REC_SECTION_DENSE_POLES);
    const double tol = std::max(REC_SECTION_PRIMITIVE_TOL, dense ? REC_SECTION_PRIMITIVE_REL * size : 0.0);
    const bool closed = (a - b).norm() <= tol;
    if (!closed) {
        const Vec2 d = b - a;
        const double L = d.norm();
        bool line = L > tol;
        double prev = -1;
        for (const auto& p : s) {
            if (!line) break;
            const Vec2 w = p - a;
            const double along = w.dot(d) / L;
            line = std::abs(d.x() * w.y() - d.y() * w.x()) / L <= tol && along >= prev - tol;
            prev = along;
        }
        if (line) {
            kernel::Curve2 out;
            out.kind = C2::Line;
            out.p1 = a, out.p2 = b;
            return out;
        }
    }
    Eigen::Matrix3d M = Eigen::Matrix3d::Zero();
    Eigen::Vector3d rhs = Eigen::Vector3d::Zero();
    for (const auto& p : s) {
        const Vec2 q = p - a;
        const Eigen::Vector3d row(q.x(), q.y(), 1);
        M += row * row.transpose();
        rhs -= row * q.squaredNorm();
    }
    const Eigen::Vector3d sol = M.ldlt().solve(rhs);
    if (!sol.allFinite()) return c;
    const Point2 o = a + Vec2(-sol.x() / 2, -sol.y() / 2);
    const double r2 = sol.x() * sol.x() / 4 + sol.y() * sol.y() / 4 - sol.z();
    if (!(r2 > 0)) return c;
    const double r = std::sqrt(r2);
    double turn = 0;
    int sign = 0;
    for (size_t i = 0; i < s.size(); ++i) {
        if (std::abs((s[i] - o).norm() - r) > tol) return c;
        if (i == 0) continue;
        const Vec2 u = s[i - 1] - o, v = s[i] - o;
        const double da = std::atan2(u.x() * v.y() - u.y() * v.x(), u.dot(v));
        const int sg = da > 0 ? 1 : da < 0 ? -1 : 0;
        if (sg != 0 && sign != 0 && sg != sign) return c;
        if (sg != 0) sign = sg;
        turn += da;
    }
    if (sign == 0) return c;
    kernel::Curve2 out;
    out.center = o;
    out.radius = r;
    if (closed) {
        if (std::abs(std::abs(turn) - 2 * PI) > 1e-3) return c;
        out.kind = C2::Circle;
        return out;
    }
    out.kind = C2::Arc;
    out.start = sign > 0 ? a : b;
    out.end = sign > 0 ? b : a;
    return out;
}

std::optional<LoftRemoval> removeLoft(const kernel::Kernel& k, const kernel::Shape& body, std::vector<Note>& notes) {
    Topo t(k, body);
    const double v0 = kernel::mass(k).volume(body);
    std::vector<bool> side(size_t(t.faces()), false);
    for (int f = 0; f < t.faces(); ++f) side[size_t(f)] = t.surf[size_t(f)].kind == SK::Other && t.surf[size_t(f)].otherKind != "revolution";
    std::vector<int> parent(size_t(t.faces()));
    std::iota(parent.begin(), parent.end(), 0);
    std::function<int(int)> find = [&](int x) { return parent[size_t(x)] == x ? x : parent[size_t(x)] = find(parent[size_t(x)]); };
    for (const auto& L : t.ct.logicalEdges) {
        const auto [a, b] = L.faces;
        if (a != b && side[size_t(a)] && side[size_t(b)]) parent[size_t(find(a))] = find(b);
    }
    std::map<int, std::vector<int>> comps;
    for (int f = 0; f < t.faces(); ++f)
        if (side[size_t(f)]) comps[find(f)].push_back(f);
    for (const auto& [root, faces] : comps) {
        const std::set<int> in(faces.begin(), faces.end());
        std::vector<int> caps;
        std::set<int> seen;
        for (int f : faces)
            for (int le : t.faceLE[size_t(f)]) {
                const int c = t.other(le, f);
                if (in.count(c) || !seen.insert(c).second || t.surf[size_t(c)].kind != SK::Plane) continue;
                bool bounded = true;
                for (int le2 : t.faceLE[size_t(c)]) bounded = bounded && in.count(t.other(le2, c)) > 0;
                if (bounded) caps.push_back(c);
            }
        if (caps.size() != 1) continue;
        const int cap = caps[0];
        const Vec3 up = t.surf[size_t(cap)].dir.normalized();
        const double zt = t.surf[size_t(cap)].point.dot(up);
        if (std::all_of(faces.begin(), faces.end(), [&](int f) { return t.ruledAlong(f, up); })) continue;
        std::vector<int> bottom;
        double zb = 0;
        bool ok = true, first = true;
        for (int f : faces)
            for (int le : t.faceLE[size_t(f)]) {
                const int o = t.other(le, f);
                if (in.count(o) || o == cap) continue;
                std::vector<Point3> pts{t.edgePoint(le)};
                for (int v : t.ct.logicalEdges[size_t(le)].ends) pts.push_back(kernel::measure(k).vertexPoint(body, v));
                for (const auto& p : pts) {
                    const double z = p.dot(up);
                    if (first) zb = z, first = false;
                    ok = ok && near(z, zb);
                }
                if (std::find(bottom.begin(), bottom.end(), le) == bottom.end()) bottom.push_back(le);
            }
        if (!ok || bottom.empty() || !(std::abs(zt - zb) > REC_LIN_TOL * 10)) continue;
        const bool cut = zt < zb;
        std::vector<int> remove(faces.begin(), faces.end());
        remove.push_back(cap);
        auto res = removeChecked(k, body, remove);
        const double v1 = res ? kernel::mass(k).volume(res->shape) : v0;
        if (!res || !(cut ? v1 > v0 : v1 < v0)) {
            notes.push_back({"loft", std::to_string(faces.size()) + " side faces: not removed", facePoints(k, body, remove)});
            continue;
        }
        Op op;
        op.kind = Op::Kind::Loft;
        op.cut = cut;
        op.plane = planeFrom(zb * up, up);
        op.plane2 = planeFrom(zt * up, up);
        for (int le : bottom) {
            auto c = kernel::projection(k).projectEdge(body, le, op.plane);
            if (!c) ok = false;
            else op.curves.push_back(*c);
        }
        for (int le : t.faceLE[size_t(cap)]) {
            auto c = kernel::projection(k).projectEdge(body, le, op.plane2);
            if (!c) ok = false;
            else op.curves2.push_back(*c);
        }
        if (!ok) {
            notes.push_back({"loft", "section projection failed", facePoints(k, body, remove)});
            continue;
        }
        for (auto& c : op.curves) c = splineAsPrimitive(std::move(c));
        for (auto& c : op.curves2) c = splineAsPrimitive(std::move(c));
        op.curves = mergePieces(op.curves);
        op.curves2 = mergePieces(op.curves2);
        return LoftRemoval{res->shape, op};
    }
    return std::nullopt;
}

std::optional<Op> loftBase(const kernel::Kernel& k, const kernel::Shape& core) {
    Topo t(k, core);
    const int n = t.faces();
    if (n < 3) return std::nullopt;
    std::vector<int> planes;
    for (int f = 0; f < n; ++f)
        if (t.surf[size_t(f)].kind == SK::Plane) planes.push_back(f);
    auto neighbours = [&](int f) {
        std::set<int> out;
        for (int le : t.faceLE[size_t(f)]) out.insert(t.other(le, f));
        return out;
    };
    for (size_t i = 0; i < planes.size(); ++i)
        for (size_t j = i + 1; j < planes.size(); ++j) {
            const int e1 = planes[i], e2 = planes[j];
            const auto n1 = neighbours(e1), n2 = neighbours(e2);
            if (n1.count(e2) || n1.count(e1) || n2.count(e2)) continue;
            std::vector<int> sides;
            for (int f = 0; f < n; ++f)
                if (f != e1 && f != e2) sides.push_back(f);
            bool ok = !sides.empty();
            for (int f : sides) {
                const auto nf = neighbours(f);
                ok = ok && nf.count(e1) && nf.count(e2);
            }
            if (!ok) continue;
            const Vec3 o1 = t.surf[size_t(e1)].dir.normalized(), o2 = t.surf[size_t(e2)].dir.normalized();
            const Point3 p1 = t.surf[size_t(e1)].point, p2 = t.surf[size_t(e2)].point;
            if (parallel(o1, o2) && std::all_of(sides.begin(), sides.end(), [&](int f) {
                    const auto& sf = t.surf[size_t(f)];
                    if (sf.kind == SK::Plane) return perpendicular(sf.dir, o1);
                    if (sf.kind == SK::Cylinder) return parallel(sf.dir, o1);
                    return t.ruledAlong(f, o1);
                }))
                continue;
            if (!((kernel::measure(k).faceCentroid(core, e2) - kernel::measure(k).faceCentroid(core, e1)).dot(-o1) > REC_LIN_TOL * 10)) continue;
            Op op;
            op.kind = Op::Kind::Loft;
            const Vec3 d1 = -o1;
            op.plane = planeFrom(d1 * p1.dot(d1), d1);
            op.plane2 = planeFrom(o2 * p2.dot(o2), o2);
            for (int le : t.faceLE[size_t(e1)]) {
                auto c = kernel::projection(k).projectEdge(core, le, op.plane);
                if (!c) ok = false;
                else op.curves.push_back(*c);
            }
            for (int le : t.faceLE[size_t(e2)]) {
                auto c = kernel::projection(k).projectEdge(core, le, op.plane2);
                if (!c) ok = false;
                else op.curves2.push_back(*c);
            }
            if (!ok) continue;
            for (auto& c : op.curves) c = splineAsPrimitive(std::move(c));
            for (auto& c : op.curves2) c = splineAsPrimitive(std::move(c));
            op.curves = mergePieces(op.curves);
            op.curves2 = mergePieces(op.curves2);
            auto pr1 = profileFromCurves(op.plane, op.curves), pr2 = profileFromCurves(op.plane2, op.curves2);
            if (!pr1 || !pr2) continue;
            auto lf = kernel::build(k).loft(std::vector<kernel::Profile>{*pr1, *pr2});
            if (!lf || !bodiesMatch(k, core, lf->shape)) continue;
            return op;
        }
    return std::nullopt;
}

}
