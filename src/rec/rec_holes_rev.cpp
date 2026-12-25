// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "rec/rec_internal.h"
#include "kernel/kernel_boolean.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_mass.h"
#include "kernel/kernel_topology.h"

#include <cstdio>
#include <cstdlib>
#include <limits>

namespace construe::rec::detail {

namespace {

using SK = kernel::SurfaceInfo::Kind;
using CK = kernel::CurveInfo::Kind;

bool cavityFace(const Topo& t, int f, const Point3& o, const Vec3& a) {
    const auto& si = t.surf[size_t(f)];
    switch (si.kind) {
    case SK::Cylinder: return !si.convex && coaxial(o, a, si.point, si.dir);
    case SK::Cone: return !si.convex && coneOnAxis(o, a, si.point, si.dir);
    case SK::Sphere: return !si.convex && distToLine(si.point, o, a) <= axisTol();
    case SK::Torus: return coaxial(o, a, si.point, si.dir);
    case SK::Plane: {
        if (!parallel(si.dir, a)) return false;
        for (int le : t.faceLE[size_t(f)]) {
            const auto& c = t.curve[size_t(le)];
            if (c.kind != CK::Circle || distToLine(c.center, o, a) > axisTol()) return false;
        }
        return true;
    }
    default: return false;
    }
}

struct Cavity {
    std::vector<int> faces;
    Point3 o = Point3::Zero();
    Vec3 a = Vec3::UnitY();
    double r = 0;
};

bool circleOnAxis(const Topo& t, int le, const Point3& o, const Vec3& a) {
    const auto& c = t.curve[size_t(le)];
    return c.kind == CK::Circle && parallel(c.axis, a) && distToLine(c.center, o, a) <= axisTol();
}

bool grooveFace(const Topo& t, int f, const Point3& o, const Vec3& a) {
    const auto& si = t.surf[size_t(f)];
    switch (si.kind) {
    case SK::Cylinder:
    case SK::Torus: return coaxial(o, a, si.point, si.dir);
    case SK::Cone: return coneOnAxis(o, a, si.point, si.dir);
    case SK::Sphere: return distToLine(si.point, o, a) <= axisTol();
    case SK::Plane: {
        if (!parallel(si.dir, a)) return false;
        for (int le : t.faceLE[size_t(f)])
            if (!circleOnAxis(t, le, o, a)) return false;
        return true;
    }
    default: return false;
    }
}

bool revolutionBody(const Topo& t, const Point3& o, const Vec3& a) {
    double rmax = 0;
    for (int le = 0; le < int(t.curve.size()); ++le)
        if (circleOnAxis(t, le, o, a)) rmax = std::max(rmax, t.curve[size_t(le)].radius);
    if (rmax <= 0) return false;
    const double lim = rmax + REC_LIN_TOL * 100;
    for (int le = 0; le < int(t.curve.size()); ++le) {
        const auto& c = t.curve[size_t(le)];
        if (distToLine(t.edgePoint(le), o, a) > lim) return false;
        if (c.kind == CK::Line && (distToLine(c.p1, o, a) > lim || distToLine(c.p2, o, a) > lim)) return false;
        if (c.kind == CK::Circle && distToLine(c.center, o, a) + c.radius > lim) return false;
    }
    return true;
}

std::vector<Cavity> grooves(const Topo& t, std::set<int>& taken) {
    std::vector<Cavity> out;
    for (int f0 = 0; f0 < t.faces(); ++f0) {
        const auto& s0 = t.surf[size_t(f0)];
        if (taken.count(f0) || !(s0.kind == SK::Cone || s0.kind == SK::Torus || (s0.kind == SK::Cylinder && s0.convex))) continue;
        Cavity c;
        c.o = s0.point;
        c.a = canonicalAxis(s0.dir);
        c.faces = {f0};
        std::set<int> in{f0};
        bool inner = false;
        for (size_t i = 0; i < c.faces.size(); ++i)
            for (int le : t.faceLE[size_t(c.faces[i])]) {
                const int g = t.other(le, c.faces[i]);
                if (g == c.faces[i] || !circleOnAxis(t, le, c.o, c.a) || !concaveEdge(t, le)) continue;
                if (in.count(g)) {
                    inner = true;
                } else if (grooveFace(t, g, c.o, c.a)) {
                    in.insert(g), c.faces.push_back(g), inner = true;
                }
            }
        if (!inner) continue;
        bool ok = true;
        std::vector<std::pair<double, double>> mouth;
        for (int g : c.faces)
            for (int le : t.faceLE[size_t(g)]) {
                const int h = t.other(le, g);
                if (in.count(h)) continue;
                if (!circleOnAxis(t, le, c.o, c.a) || concaveEdge(t, le)) {
                    ok = false;
                    continue;
                }
                const auto& cv = t.curve[size_t(le)];
                mouth.push_back({(cv.center - c.o).dot(c.a), cv.radius});
            }
        if (!ok || mouth.empty()) continue;
        double lo = mouth[0].first, hi = mouth[0].first;
        for (const auto& [lv, rr] : mouth) {
            ok = ok && std::abs(rr - mouth[0].second) <= REC_LIN_TOL * 100;
            lo = std::min(lo, lv), hi = std::max(hi, lv);
        }
        if (!ok || hi - lo <= REC_LIN_TOL * 100 || revolutionBody(t, c.o, c.a)) continue;
        c.r = -mouth[0].second;
        for (int g : c.faces) taken.insert(g);
        out.push_back(c);
    }
    return out;
}

std::vector<Cavity> cavities(const Topo& t) {
    std::vector<int> order;
    for (int f = 0; f < t.faces(); ++f)
        if (t.surf[size_t(f)].kind == SK::Cylinder && !t.surf[size_t(f)].convex) order.push_back(f);
    std::stable_sort(order.begin(), order.end(), [&](int x, int y) { return t.surf[size_t(x)].radius < t.surf[size_t(y)].radius; });
    std::set<int> taken;
    std::vector<Cavity> out;
    for (int f0 : order) {
        if (taken.count(f0)) continue;
        const auto& s0 = t.surf[size_t(f0)];
        Cavity c;
        c.o = s0.point;
        c.a = canonicalAxis(s0.dir);
        c.r = s0.radius;
        bool bore = false;
        for (int g = 0; g < t.faces(); ++g) {
            const auto& sg = t.surf[size_t(g)];
            bore = bore || (sg.kind == SK::Cylinder && sg.convex && coaxial(c.o, c.a, sg.point, sg.dir));
        }
        c.faces = {f0};
        std::set<int> in{f0};
        for (size_t i = 0; i < c.faces.size(); ++i)
            for (int le : t.faceLE[size_t(c.faces[i])]) {
                const int g = t.other(le, c.faces[i]);
                if (!in.count(g) && cavityFace(t, g, c.o, c.a)) in.insert(g), c.faces.push_back(g);
            }
        for (int g : c.faces) taken.insert(g);
        bool closed = true;
        for (int g : c.faces)
            for (int le : t.faceLE[size_t(g)])
                closed = closed && (t.curve[size_t(le)].kind != CK::Line || in.count(t.other(le, g)) > 0);
        if (!bore && closed) out.push_back(c);
    }
    for (const auto& g : grooves(t, taken)) out.push_back(g);
    return out;
}

std::optional<Op> cavityCut(const kernel::Kernel& k, const kernel::Shape& body, const kernel::Shape& filled, const Cavity& c) {
    auto removed = kernel::booleans(k).boolean(kernel::BoolKind::Subtract, filled, body);
    if (!removed || removed->shape.null() || kernel::topology(k).counts(removed->shape).solids != 1) return std::nullopt;
    Plane p;
    p.origin = c.o - c.o.dot(c.a) * c.a;
    p.y = c.a;
    Vec3 x = Vec3::Zero();
    for (const Vec3& w : {Vec3(Vec3::UnitX()), Vec3(Vec3::UnitZ()), Vec3(Vec3::UnitY())})
        if (x.norm() < 0.5 && (w - w.dot(c.a) * c.a).norm() > 0.5) x = (w - w.dot(c.a) * c.a).normalized();
    p.x = x;
    p.normal = p.x.cross(p.y).normalized();
    auto half = halfProfile(k, removed->shape, p);
    if (!half || half->empty()) return std::nullopt;
    auto tool = revolveSolid(k, p, *half, p.origin, c.a);
    if (!tool) return std::nullopt;
    auto cut = kernel::booleans(k).boolean(kernel::BoolKind::Subtract, filled, *tool);
    if (!cut || cut->shape.null() || !bodiesMatch(k, cut->shape, body)) return std::nullopt;
    Op op;
    op.kind = Op::Kind::Revolve;
    op.cut = true;
    op.plane = p;
    op.curves = *half;
    op.axisOrigin = p.origin;
    op.axisDir = c.a;
    return op;
}

bool circularAxisAvailable(const Topo& t, const Point3& o, const Vec3& d) {
    for (const auto& a : detail::datumAxisDirections())
        if (parallel(d, a.dir) && o.cross(a.dir.normalized()).norm() <= REC_LIN_TOL * 10) return true;
    for (int f = 0; f < t.faces(); ++f) {
        const auto& si = t.surf[size_t(f)];
        if (si.kind == SK::Cylinder && coaxial(o, d.normalized(), si.point, si.dir)) return true;
    }
    return false;
}

void groupRevolvedCuts(const Topo& t, std::vector<Op>& ops, size_t first) {
    std::vector<Op> block(ops.begin() + std::ptrdiff_t(first), ops.end());
    const size_t n = block.size();
    std::vector<bool> taken(n, false);
    std::vector<std::vector<Op>> after(n);
    std::vector<bool> drop(n, false);
    for (size_t i = 0; i < n; ++i) {
        if (taken[i] || block[i].kind != Op::Kind::Revolve || !block[i].cut) continue;
        std::vector<size_t> m{i};
        for (size_t j = i + 1; j < n; ++j) {
            const Op& b = block[j];
            if (taken[j] || b.kind != Op::Kind::Revolve || !b.cut || !parallel(b.axisDir, block[i].axisDir, 1e-9)) continue;
            if (b.curves.size() != block[i].curves.size()) continue;
            std::vector<bool> used(b.curves.size(), false);
            bool same = true;
            for (const auto& c : block[i].curves) {
                bool f = false;
                for (size_t q = 0; q < b.curves.size() && !f; ++q)
                    if (!used[q] && sameCurve(c, b.curves[q], REC_LIN_TOL * 100)) used[q] = true, f = true;
                same = same && f;
            }
            if (same) m.push_back(j);
        }
        if (m.size() < 2) continue;
        std::vector<Point3> pts;
        for (size_t x : m) pts.push_back(block[x].axisOrigin);
        const Vec3 a = block[i].axisDir.normalized();
        if (m.size() == 2) {
            const size_t sd = lexLess3(pts[1], pts[0]) ? m[1] : m[0], other = sd == m[0] ? m[1] : m[0];
            std::string plane;
            for (const auto& [name, nn] : detail::datumPlaneNormals()) {
                const Vec3 v = block[other].axisOrigin - block[sd].axisOrigin;
                if (plane.empty() && std::abs(((block[sd].axisOrigin + block[other].axisOrigin) / 2).dot(nn)) <= REC_LIN_TOL * 100 &&
                    std::abs(a.dot(nn)) <= 1e-9 && parallel(v, nn, REC_ANGLE_TOL * 100))
                    plane = name;
            }
            if (!plane.empty()) {
                Op mi;
                mi.kind = Op::Kind::Mirror;
                mi.mirrorPlane = plane;
                after[sd].push_back(mi);
                for (size_t x : m) taken[x] = true, drop[x] = x != sd;
                continue;
            }
        }
        auto fit = fitPattern(pts, a);
        if (!fit || (fit->circular && !circularAxisAvailable(t, fit->origin, fit->axis))) continue;
        const size_t sd = m[fit->seed];
        Op p;
        p.kind = Op::Kind::Pattern;
        if (fit->circular) {
            p.circular = true;
            p.axisOrigin = fit->origin;
            p.axisDir = fit->axis;
            p.count = fit->count;
        } else {
            p.linear = fit->linear;
        }
        after[sd].push_back(p);
        for (size_t x : m) taken[x] = true, drop[x] = x != sd;
    }
    ops.resize(first);
    for (size_t i = 0; i < n; ++i) {
        if (drop[i]) continue;
        ops.push_back(block[i]);
        const int seed = int(ops.size()) - 1;
        for (Op o : after[i]) {
            o.target = seed;
            ops.push_back(o);
        }
    }
}

}

kernel::Shape removeRevolvedHoles(const kernel::Kernel& k, kernel::Shape s, std::vector<Op>& ops) {
    std::vector<std::pair<Point3, double>> failed;
    const size_t first = ops.size();
    for (int guard = 0; guard < 64 && !stopped(); ++guard) {
        const Topo t(k, s);
        bool any = false;
        for (const auto& c : cavities(t)) {
            const Point3 key = c.o - c.o.dot(c.a) * c.a;
            if (std::any_of(failed.begin(), failed.end(), [&](const auto& x) {
                    return (x.first - key).norm() <= REC_LIN_TOL * 100 && std::abs(x.second - c.r) <= REC_LIN_TOL * 100;
                }))
                continue;
            std::optional<Op> op;
            kernel::Shape filled;
            if (auto r = removeChecked(k, s, c.faces); r && kernel::mass(k).volume(r->shape) > kernel::mass(k).volume(s)) {
                filled = r->shape;
                op = cavityCut(k, s, filled, c);
            }
            if (std::getenv("CONSTRUE_REC_TRACE"))
                std::fprintf(stderr, "revolved hole r %.4g, %zu faces: %s\n", c.r, c.faces.size(), op ? "cut" : "not removed"), std::fflush(stderr);
            if (!op) {
                failed.push_back({key, c.r});
                continue;
            }
            ops.insert(ops.begin() + std::ptrdiff_t(first), *op);
            s = filled;
            any = true;
            break;
        }
        if (!any) break;
    }
    if (ops.size() > first + 1) groupRevolvedCuts(Topo(k, s), ops, first);
    return s;
}

}
