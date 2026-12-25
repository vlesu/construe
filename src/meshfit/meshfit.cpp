// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "meshfit/meshfit_internal.h"
#include "kernel/kernel_boolean.h"
#include "kernel/kernel_build.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_healing.h"
#include "kernel/kernel_mass.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_topology.h"

#include <algorithm>
#include <cmath>

namespace construe::meshfit {

namespace {

bool isBall(const Seg& r) { return !r.mesh && r.surface.kind == Kind::Other && splineBall(r.surface.spline); }

Result<FitContext> makeContext(const Topo& topo, const Params& params) {
    for (const auto& n : topo.nbr)
        for (int k : n)
            if (k < 0) return Error("MESHFIT_NOT_CLOSED").with("open", 1.0).with("nonManifold", 0.0);
    FitContext c;
    c.topo = &topo;
    c.eps = params.distTol > 0 ? params.distTol : std::max(MESHFIT_ABS_TOL, MESHFIT_QUANT_REL * topo.maxCoord);
    if (params.distTol <= 0)
        if (const double noise = estimateNoise(topo); noise > MESHFIT_NOISE_GATE * c.eps) {
            c.eps = std::max(c.eps, MESHFIT_NOISE_FACTOR * noise);
            c.noisy = true;
        }
    c.sagitta = std::max(c.eps, MESHFIT_MAX_SAGITTA_REL * topo.diag);
    c.cosFacet = std::cos(MESHFIT_MAX_FACET_ANGLE);
    return c;
}

Result<std::vector<Seg>> snappedRegions(const FitContext& c, bool grid, const Cancel* cancel) {
    auto regs = segment(c, cancel);
    if (!regs) return regs.error();
    if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
    std::vector<Seg> canon;
    auto snapped = [](const Seg& r) { return !r.mesh && r.surface.kind != Kind::Other; };
    for (const auto& r : *regs)
        if (snapped(r)) canon.push_back(r);
    snapRegions(c, canon, grid);
    size_t k = 0;
    for (auto& r : *regs)
        if (snapped(r)) r = std::move(canon[k++]);
    return regs;
}

std::vector<Region> publicRegions(const Mesh& mesh, const Topo& topo, const std::vector<Seg>& regs) {
    std::vector<Region> out;
    for (const auto& r : regs) {
        Region g;
        g.surface = r.surface;
        g.triangles = r.tris;
        g.mesh = r.mesh;
        for (int v : regionVertices(topo, r.tris)) g.maxDev = std::max(g.maxDev, std::abs(signedDistance(r.surface, mesh.vertices[size_t(v)])));
        out.push_back(std::move(g));
    }
    return out;
}

}

Result<std::vector<Region>> segmentMesh(const Mesh& mesh, const Params& params, const Cancel* cancel) {
    if (mesh.triangles.size() < 4) return Error("MESHFIT_NOT_CLOSED").with("open", 0.0).with("nonManifold", 0.0);
    const Topo topo = buildTopo(mesh);
    auto c = makeContext(topo, params);
    if (!c) return c.error();
    auto regs = snappedRegions(*c, params.snapGrid, cancel);
    if (!regs) return regs.error();
    return publicRegions(mesh, topo, *regs);
}

Result<SolidFit> fitSolid(const Mesh& mesh, const Params& params, const Cancel* cancel) {
    if (mesh.triangles.size() < 4) return Error("MESHFIT_NOT_CLOSED").with("open", 0.0).with("nonManifold", 0.0);
    const Topo topo = buildTopo(mesh);
    auto c = makeContext(topo, params);
    if (!c) return c.error();
    auto regs = snappedRegions(*c, params.snapGrid, cancel);
    if (!regs) return regs.error();
    SolidFit out;
    if (regs->size() == 1 && isBall(regs->front())) {
        const Seg& r = regs->front();
        out.solid.surfaces.push_back(r.surface);
        kernel::FaceSpec f;
        f.surface = 0;
        f.inside = projectToSurface(r.surface, topo.centroid[size_t(r.tris.front())]);
        f.outward = double(r.sign) * surfaceNormal(r.surface, f.inside);
        out.solid.faces.push_back(std::move(f));
        out.solid.tolerance = MESHFIT_SEW_TOL;
    } else {
        auto spec = buildSolidSpec(*c, *regs);
        if (!spec) return spec.error();
        out.solid = std::move(*spec);
    }
    out.distTol = c->eps;
    out.regions = publicRegions(mesh, topo, *regs);
    for (const auto& r : out.regions) out.meshFaces += r.mesh ? 1 : 0;
    return out;
}

namespace {

Result<FittedSolid> buildOnce(const kernel::Kernel& k, const Mesh& mesh, const Params& params, const Cancel* cancel) {
    auto fit = fitSolid(mesh, params, cancel);
    if (!fit) return fit.error();
    const bool ball = fit->regions.size() == 1 && !fit->regions.front().mesh && fit->regions.front().surface.kind == Kind::Other &&
                      splineBall(fit->regions.front().surface.spline);
    auto shape = ball ? kernel::build(k).solidFromSurface(fit->regions.front().surface.spline, cancel) : kernel::build(k).solidFromFaces(fit->solid, cancel);
    if (!shape) return Error("MESHFIT_BUILD_FAILED").with("detail", shape.error().stringParam("detail") ? *shape.error().stringParam("detail") : shape.error().code);
    if (!kernel::healing(k).checkValidity(*shape).valid || kernel::topology(k).counts(*shape).solids != 1) return Error("MESHFIT_BUILD_FAILED").with("detail", std::string("invalid"));
    const double vm = meshVolume(mesh), vb = kernel::mass(k).volume(*shape);
    if (!(std::abs(vb - vm) <= MESHFIT_VOLUME_REL * std::abs(vm)))
        return Error("MESHFIT_BUILD_FAILED").with("detail", std::string("volume"));
    const size_t step = std::max<size_t>(1, mesh.vertices.size() / MESHFIT_CHECK_POINTS);
    double worst = 0;
    for (size_t i = 0; i < mesh.vertices.size(); i += step) worst = std::max(worst, kernel::measure(k).distanceToShape(*shape, mesh.vertices[i]));
    if (!(worst <= MESHFIT_CHECK_DIST * fit->distTol)) return Error("MESHFIT_BUILD_FAILED").with("detail", std::string("deviation"));
    FittedSolid out;
    out.shape = *shape;
    out.fit = std::move(*fit);
    out.deviation = worst;
    return out;
}

}

Result<FittedSolid> buildSolid(const kernel::Kernel& k, const Mesh& mesh, const Params& params, const Cancel* cancel) {
    auto first = buildOnce(k, mesh, params, cancel);
    if (first || !params.snapGrid || first.error().code == "KERNEL_CANCELLED" || cancelled(cancel)) return first;
    if (first.error().code != "MESHFIT_BUILD_FAILED" && first.error().code != "MESHFIT_TOPOLOGY") return first;
    Params p = params;
    p.snapGrid = false;
    auto second = buildOnce(k, mesh, p, cancel);
    return second ? second : first;
}

namespace {

bool insideShell(const Mesh& m, const Point3& p) {
    const Vec3 d = Vec3(1, 0.3713, 0.1977).normalized();
    int crossings = 0;
    for (const auto& t : m.triangles) {
        const Vec3 a = m.vertices[t[0]], b = m.vertices[t[1]], c = m.vertices[t[2]];
        const Vec3 e1 = b - a, e2 = c - a, h = d.cross(e2);
        const double det = e1.dot(h);
        if (std::abs(det) < 1e-15) continue;
        const Vec3 s = p - a;
        const double u = s.dot(h) / det;
        if (u < 0 || u > 1) continue;
        const Vec3 q = s.cross(e1);
        const double v = d.dot(q) / det;
        if (v < 0 || u + v > 1) continue;
        if (e2.dot(q) / det > 0) ++crossings;
    }
    return crossings % 2 == 1;
}

Point3 innerPoint(const Mesh& m) {
    double best = -1;
    Point3 p = m.vertices.front();
    for (const auto& t : m.triangles) {
        const Vec3 a = m.vertices[t[0]], b = m.vertices[t[1]], c = m.vertices[t[2]];
        const Vec3 n = (b - a).cross(c - a);
        const double area = n.norm() / 2;
        if (area <= best) continue;
        best = area;
        p = (a + b + c) / 3 - 1e-3 * std::sqrt(area) * n.normalized();
    }
    return p;
}

}

std::vector<ShellNest> nestShells(const std::vector<Mesh>& shells) {
    const int n = int(shells.size());
    std::vector<std::vector<int>> containers(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        if (shells[size_t(i)].triangles.empty()) continue;
        const Point3 p = innerPoint(shells[size_t(i)]);
        for (int j = 0; j < n; ++j)
            if (i != j && !shells[size_t(j)].triangles.empty() && insideShell(shells[size_t(j)], p))
                containers[size_t(i)].push_back(j);
    }
    std::vector<ShellNest> out;
    std::vector<int> bodyOf(size_t(n), -1);
    for (int i = 0; i < n; ++i)
        if (containers[size_t(i)].size() % 2 == 0) bodyOf[size_t(i)] = int(out.size()), out.push_back({i, {}});
    for (int i = 0; i < n; ++i) {
        if (containers[size_t(i)].size() % 2 == 0) continue;
        int parent = containers[size_t(i)].front();
        for (int j : containers[size_t(i)])
            if (containers[size_t(j)].size() > containers[size_t(parent)].size()) parent = j;
        if (bodyOf[size_t(parent)] >= 0) out[size_t(bodyOf[size_t(parent)])].cavities.push_back(i);
    }
    return out;
}

Result<kernel::Shape> cutCavities(const kernel::Kernel& k, const kernel::Shape& outer, const std::vector<kernel::Shape>& cavities,
                                  const Cancel* cancel) {
    kernel::Shape body = outer;
    for (const auto& c : cavities) {
        auto r = kernel::booleans(k).boolean(kernel::BoolKind::Subtract, body, c, cancel);
        if (!r) return r.error();
        body = r->shape;
    }
    return body;
}

}
