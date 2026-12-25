// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "rec/rec_internal.h"

#include "kernel/kernel_boolean.h"
#include "kernel/kernel_build.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_mass.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_projection.h"
#include "kernel/kernel_topology.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>

namespace construe::rec::detail {

namespace {

using SK = kernel::SurfaceInfo::Kind;

std::vector<std::vector<int>> componentsWithout(const Topo& t, const std::set<int>& cut) {
    std::vector<int> comp(size_t(t.faces()), -1);
    std::vector<std::vector<int>> out;
    for (int f0 = 0; f0 < t.faces(); ++f0) {
        if (cut.count(f0) || comp[size_t(f0)] >= 0) continue;
        out.emplace_back();
        std::vector<int> stack{f0};
        comp[size_t(f0)] = int(out.size()) - 1;
        while (!stack.empty()) {
            const int f = stack.back();
            stack.pop_back();
            out.back().push_back(f);
            for (int le : t.faceLE[size_t(f)]) {
                const int g = t.other(le, f);
                if (g < 0 || cut.count(g) || comp[size_t(g)] >= 0) continue;
                comp[size_t(g)] = comp[size_t(f0)];
                stack.push_back(g);
            }
        }
        std::sort(out.back().begin(), out.back().end());
    }
    return out;
}

std::vector<std::set<int>> rimCandidates(const Topo& t) {
    std::vector<std::set<int>> out;
    for (int f = 0; f < t.faces(); ++f) {
        if (t.surf[size_t(f)].kind != SK::Plane) continue;
        out.push_back({f});
        std::set<int> withSides{f};
        for (int le : t.faceLE[size_t(f)]) {
            const int g = t.other(le, f);
            if (g >= 0 && t.surf[size_t(g)].kind == SK::Plane &&
                std::abs(t.surf[size_t(g)].dir.normalized().dot(t.surf[size_t(f)].dir.normalized())) <= REC_ANGLE_TOL)
                withSides.insert(g);
        }
        if (withSides.size() > 1) out.push_back(withSides);
    }
    return out;
}

}

std::optional<ShellBase> shellBase(const kernel::Kernel& k, const kernel::Shape& core) {
    Topo t(k, core);
    const double v0 = kernel::mass(k).massProperties(core).volume;
    std::set<std::vector<int>> tried;
    for (const auto& rim : rimCandidates(t)) {
        if (stopped()) return std::nullopt;
        auto comps = componentsWithout(t, rim);
        if (comps.size() < 2) continue;
        std::vector<double> area(comps.size(), 0);
        for (size_t c = 0; c < comps.size(); ++c)
            for (int f : comps[c]) area[c] += kernel::measure(k).faceArea(core, f);
        const size_t outer = size_t(std::max_element(area.begin(), area.end()) - area.begin());
        for (size_t c = 0; c < comps.size(); ++c) {
            if (c == outer || !tried.insert(comps[c]).second) continue;
            auto filled = removeChecked(k, core, comps[c]);
            if (!filled || !(kernel::mass(k).massProperties(filled->shape).volume > v0)) continue;
            const kernel::Shape& S = filled->shape;
            const int nS = kernel::topology(k).counts(S).faces;
            std::set<int> open;
            std::vector<Point3> openPoints;
            for (int r : rim) {
                const auto& rs = t.surf[size_t(r)];
                const Point3 at = t.edgePoint(t.faceLE[size_t(r)].front());
                for (int g = 0; g < nS; ++g) {
                    const auto gs = kernel::geometry(k).faceSurface(S, g);
                    if (gs.kind != SK::Plane || gs.dir.normalized().dot(rs.dir.normalized()) < 1 - REC_ANGLE_TOL) continue;
                    if (kernel::geometry(k).distanceToFace(S, g, at) > REC_LIN_TOL * 100 || open.count(g)) continue;
                    const auto pts = facePoints(k, S, {g});
                    if (pts.empty()) continue;
                    open.insert(g);
                    openPoints.push_back(pts.front());
                }
            }
            if (open.empty()) continue;
            const auto inner = facePoints(k, core, {comps[c].front()});
            if (inner.empty()) continue;
            double th = std::numeric_limits<double>::infinity();
            for (int g = 0; g < nS; ++g)
                if (!open.count(g)) th = std::min(th, kernel::geometry(k).distanceToFace(S, g, inner.front()));
            if (!(th > REC_LIN_TOL * 10) || !std::isfinite(th)) continue;
            th = roundValue(th, REC_LIN_TOL * 100);
            auto shelled = kernel::build(k).shell(S, std::vector<int>(open.begin(), open.end()), th, false);
            if (!shelled || !bodiesMatch(k, core, shelled->shape)) continue;
            ShellBase out;
            out.solid = S;
            out.op.kind = Op::Kind::Shell;
            out.op.depth = th;
            out.op.points = openPoints;
            return out;
        }
    }
    return std::nullopt;
}

std::optional<RibRemoval> removeRib(const kernel::Kernel& k, const kernel::Shape& core) {
    Topo t(k, core);
    const auto box = kernel::measure(k).bbox(core);
    const double size = box.diagonal().norm();
    for (int f1 = 0; f1 < t.faces(); ++f1) {
        const auto& s1 = t.surf[size_t(f1)];
        if (s1.kind != SK::Plane) continue;
        const Vec3 n = s1.dir.normalized();
        for (int f2 = f1 + 1; f2 < t.faces(); ++f2) {
            if (stopped()) return std::nullopt;
            const auto& s2 = t.surf[size_t(f2)];
            if (s2.kind != SK::Plane || s2.dir.normalized().dot(n) > -1 + REC_ANGLE_TOL) continue;
            const double th = (s2.point - s1.point).dot(-n);
            if (!(th > REC_LIN_TOL * 10) || th > REC_RIB_MAX_REL * size) continue;
            std::set<int> n1, n2;
            for (int le : t.faceLE[size_t(f1)]) n1.insert(t.other(le, f1));
            for (int le : t.faceLE[size_t(f2)]) n2.insert(t.other(le, f2));
            auto between = [&](int g) {
                for (int le : t.faceLE[size_t(g)])
                    for (const Vec3& dir : {n, Vec3(-n)}) {
                        auto q = kernel::geometry(k).extremePoint(core, kernel::CurveSet{le, -1, Vec3::Zero()}, dir);
                        if (!q) return false;
                        const double z = (*q - s1.point).dot(-n);
                        if (z < -REC_LIN_TOL * 100 || z > th + REC_LIN_TOL * 100) return false;
                    }
                return true;
            };
            std::vector<int> faces{f1, f2};
            for (int g : n1)
                if (n2.count(g) && t.surf[size_t(g)].kind == SK::Plane && between(g)) faces.push_back(g);
            if (faces.size() < 3) continue;
            bool bar = false;
            for (size_t a = 2; a < faces.size(); ++a)
                for (size_t b = a + 1; b < faces.size(); ++b)
                    bar = bar || t.surf[size_t(faces[a])].dir.normalized().dot(t.surf[size_t(faces[b])].dir.normalized()) < -1 + REC_ANGLE_TOL;
            if (bar) continue;
            const Plane mid = planeFrom(s1.point - (th / 2) * n, n);
            std::vector<kernel::Curve2> open;
            bool ok = true;
            for (int le : t.faceLE[size_t(f1)]) {
                const int g = t.other(le, f1);
                if (std::find(faces.begin() + 2, faces.end(), g) == faces.end()) continue;
                auto c = kernel::projection(k).projectEdge(t.s, le, mid);
                if (!c || (c->kind != kernel::Curve2::Kind::Line && c->kind != kernel::Curve2::Kind::Arc)) ok = false;
                else open.push_back(*c);
            }
            if (!ok || open.empty()) continue;
            auto rest = removeChecked(k, core, faces);
            if (!rest || !(kernel::mass(k).massProperties(rest->shape).volume < kernel::mass(k).massProperties(core).volume)) continue;
            const Plane side = planeFrom(s1.point, -n);
            std::vector<kernel::Curve2> outline;
            for (int le : t.faceLE[size_t(f1)]) {
                auto c = kernel::projection(k).projectEdge(t.s, le, side);
                if (!c) ok = false;
                else outline.push_back(*c);
            }
            if (!ok) continue;
            Op slab;
            slab.kind = Op::Kind::Extrude;
            slab.plane = side;
            slab.curves = mergePieces(outline);
            slab.depth = th;
            auto withRib = applyOp(k, rest->shape, slab);
            if (!withRib || !bodiesMatch(k, core, *withRib)) continue;
            RibRemoval out;
            out.rest = rest->shape;
            out.op.kind = Op::Kind::Rib;
            out.op.plane = mid;
            out.op.curves = mergePieces(open);
            out.op.depth = roundValue(th, REC_LIN_TOL * 100);
            return out;
        }
    }
    return std::nullopt;
}

}
