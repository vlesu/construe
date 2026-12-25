// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "cam/analysis.h"
#include "cam/cam_internal.h"

#include "base_geom/constants.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_ray.h"
#include "kernel/kernel_tessellation.h"
#include "kernel/kernel_topology.h"
#include "kernel/tessellation.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace construe::cam {

std::pair<double, double> extent(const std::vector<Point3>& pts, const Vec3& d) {
    double lo = 1e300, hi = -1e300;
    for (const auto& p : pts) lo = std::min(lo, p.dot(d)), hi = std::max(hi, p.dot(d));
    return {lo, hi};
}

std::pair<int, double> firstHit(const kernel::Kernel& k, const kernel::Shape& body, const Point3& p, const Vec3& d) {
    const kernel::KernelRay* r = kernel::rays(k);
    if (!r) return {-1, 0};
    const auto h = r->rayFirstHit(body, p, d, 0);
    if (!h) return {-1, 0};
    return {h->face, h->t};
}

std::vector<int> adjacentFaces(const kernel::Kernel& k, const kernel::Shape& body, int f) {
    std::set<int> out;
    for (int e : kernel::topology(k).faceEdges(body, f)) {
        const auto [a, b] = kernel::topology(k).edgeFaces(body, e);
        if (a >= 0 && a != f) out.insert(a);
        if (b >= 0 && b != f) out.insert(b);
    }
    return {out.begin(), out.end()};
}

Result<BodyInfo> analyzeBody(const kernel::Kernel& k, const kernel::Shape& body, int samples, const Cancel* cancel) {
    BodyInfo info;
    info.box = kernel::measure(k).bbox(body);
    auto t = kernel::tessellation(k).tessellate(body, kernel::TessParams(CAM_CHORD * 10, 0.5), cancel);
    if (!t) return t.error();
    const int nf = kernel::topology(k).counts(body).faces;
    info.faces.resize(size_t(std::max(0, nf)));
    for (int f = 0; f < nf; ++f) {
        FaceInfo& fi = info.faces[size_t(f)];
        fi.surface = kernel::geometry(k).faceSurface(body, f);
        fi.centroid = kernel::measure(k).faceCentroid(body, f);
        fi.area = kernel::measure(k).faceArea(body, f);
    }
    for (const auto& fm : t->faces) {
        if (fm.face < 0 || fm.face >= nf) continue;
        FaceInfo& fi = info.faces[size_t(fm.face)];
        for (size_t i = 0; i + 2 < fm.positions.size(); i += 3) fi.points.emplace_back(fm.positions[i], fm.positions[i + 1], fm.positions[i + 2]);
        const size_t nt = fm.triangles.size() / 3;
        const size_t want = std::min(nt, size_t(std::max(1, samples)));
        for (size_t s = 0; s < want; ++s) {
            const size_t ti = want == 1 ? 0 : s * (nt - 1) / (want - 1);
            Point3 c = Point3::Zero();
            for (int v = 0; v < 3; ++v) {
                const size_t vi = fm.triangles[3 * ti + size_t(v)];
                c += Point3(fm.positions[3 * vi], fm.positions[3 * vi + 1], fm.positions[3 * vi + 2]);
            }
            c /= 3;
            const Point3 q = kernel::geometry(k).closestPointOnFace(body, fm.face, c);
            fi.samples.push_back(q);
            fi.normals.push_back(kernel::geometry(k).faceNormalAt(body, fm.face, q).normalized());
        }
    }
    for (auto& fi : info.faces) {
        if (fi.surface.kind != kernel::SurfaceInfo::Kind::Cylinder || fi.points.empty()) continue;
        fi.concaveCylinder = !fi.surface.convex;
        const Vec3 a = fi.surface.dir.normalized();
        const Vec3 u = (std::abs(a.x()) < 0.9 ? Vec3::UnitX() : Vec3::UnitY()).cross(a).normalized(), v = a.cross(u);
        std::vector<double> ang;
        for (const auto& p : fi.points) {
            const Vec3 r = p - fi.surface.point;
            ang.push_back(std::atan2(r.dot(v), r.dot(u)));
        }
        std::sort(ang.begin(), ang.end());
        double gap = ang.front() + TWO_PI - ang.back();
        for (size_t i = 1; i < ang.size(); ++i) gap = std::max(gap, ang[i] - ang[i - 1]);
        fi.span = TWO_PI - gap;
    }
    return info;
}

std::vector<HoleInfo> findHoles(const kernel::Kernel& k, const kernel::Shape& body, const BodyInfo& info) {
    std::vector<HoleInfo> out;
    for (size_t f = 0; f < info.faces.size(); ++f) {
        const FaceInfo& fi = info.faces[f];
        if (!fi.concaveCylinder || fi.span < CAM_FULL_TURN) continue;
        HoleInfo h;
        h.face = int(f);
        h.diameter = 2 * fi.surface.radius;
        Vec3 a = fi.surface.dir.normalized();
        const auto [lo, hi] = extent(fi.points, a);
        h.depth = hi - lo;
        const Point3 base = fi.surface.point + a * (lo - fi.surface.point.dot(a));
        const Point3 top = base + a * h.depth;
        const bool openHi = firstHit(k, body, top - a * CAM_FACE_OFFSET, a).first < 0;
        const bool openLo = firstHit(k, body, base + a * CAM_FACE_OFFSET, -a).first < 0;
        if (!openHi && openLo) a = -a;
        h.axis = a;
        h.through = openHi && openLo;
        h.entry = a.dot(top - base) > 0 ? top : base;
        const Point3 bottom = a.dot(top - base) > 0 ? base : top;
        for (int g : adjacentFaces(k, body, int(f))) {
            const FaceInfo& gi = info.faces[size_t(g)];
            if (gi.points.empty()) continue;
            const auto [glo, ghi] = extent(gi.points, a);
            const bool atEntry = std::abs(ghi - h.entry.dot(a)) < 1e-3 || std::abs(glo - h.entry.dot(a)) < 1e-3;
            const bool atBottom = std::abs(ghi - bottom.dot(a)) < 1e-3 || std::abs(glo - bottom.dot(a)) < 1e-3;
            const bool plane = gi.surface.kind == kernel::SurfaceInfo::Kind::Plane;
            const bool alongAxis = plane && std::abs(gi.surface.dir.normalized().dot(a)) > CAM_PARALLEL_COS;
            if (!h.through && atBottom && alongAxis && (gi.centroid - bottom).cross(a).norm() < h.diameter) h.flatBottom = true;
            if (atEntry && plane && !alongAxis && std::abs(gi.surface.dir.normalized().dot(a)) > 1e-6) h.inclinedEntry = true;
        }
        out.push_back(h);
    }
    return out;
}

}
