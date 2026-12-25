// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "femesh/femesh.h"
#include "femesh/femesh_internal.h"

#include "kernel/kernel_tessellation.h"
#include "kernel/kernel_topology.h"
#include "kernel/tessellation.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>
#include <unordered_map>

namespace construe::femesh {

namespace {

constexpr double GA = 0.5854101966249685, GB = 0.1381966011250105;

uint64_t key2(int a, int b) {
    if (a > b) std::swap(a, b);
    return (uint64_t(uint32_t(a)) << 32) | uint32_t(b);
}

double jacobian(const std::vector<Point3>& P, const std::array<int, 10>& t, double x, double y, double z) {
    const double L[4] = {1 - x - y - z, x, y, z};
    static const double dL[4][3] = {{-1, -1, -1}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    static const int edge[6][2] = {{0, 1}, {1, 2}, {2, 0}, {0, 3}, {1, 3}, {2, 3}};
    Eigen::Matrix3d J = Eigen::Matrix3d::Zero();
    for (int a = 0; a < 4; ++a) {
        const double f = 4 * L[a] - 1;
        for (int c = 0; c < 3; ++c) J.col(c) += P[size_t(t[size_t(a)])] * (f * dL[a][c]);
    }
    for (int e = 0; e < 6; ++e) {
        const int i = edge[e][0], j = edge[e][1];
        for (int c = 0; c < 3; ++c) J.col(c) += P[size_t(t[size_t(4 + e)])] * (4 * (dL[i][c] * L[j] + L[i] * dL[j][c]));
    }
    return J.determinant();
}

bool jacobianOk(const std::vector<Point3>& P, const std::array<int, 10>& t) {
    const double pts[8][3] = {{GB, GB, GB}, {GA, GB, GB}, {GB, GA, GB}, {GB, GB, GA}, {0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    for (const auto& q : pts)
        if (!(jacobian(P, t, q[0], q[1], q[2]) > 0)) return false;
    return true;
}

}

double qualityThreshold() { return detail::FEMESH_QUALITY_MIN; }
double volumeTolerance() { return detail::FEMESH_VOLUME_TOL; }
int algoVersion() { return detail::FEMESH_ALGO_VERSION; }

Result<TetMesh> buildMesh(const kernel::Kernel& k, const kernel::Shape& shape, const MeshParams& params, const Cancel* cancel) {
    if (!(params.size > 0) || !std::isfinite(params.size)) return Error("FEA_INVALID_PARAMS").with("name", std::string("size"));
    if (!(params.growth >= 1) || !std::isfinite(params.growth)) return Error("FEA_INVALID_PARAMS").with("name", std::string("growth"));
    if (params.maxElements <= 0) return Error("FEA_INVALID_PARAMS").with("name", std::string("maxElements"));
    for (const auto& l : params.local)
        if (!(l.size > 0) || !std::isfinite(l.size)) return Error("FEA_INVALID_PARAMS").with("name", std::string("local"));
    if (shape.null()) return Error("FEA_UNSUPPORTED_BODY").with("detail", std::string("no shape"));
    if (kernel::topology(k).counts(shape).solids <= 0) return Error("FEA_UNSUPPORTED_BODY").with("detail", std::string("no solid"));
    detail::SizeField field;
    std::vector<detail::FaceGeometry> faces;
    auto surf = detail::surfaceMesh(k, shape, params, field, faces, cancel);
    if (!surf) return surf.error();
    auto lin = detail::tetrahedralize(*surf, faces, field, params.maxElements, cancel);
    if (!lin) return lin.error();
    TetMesh out;
    out.nodes = lin->points;
    out.region = lin->region;
    std::unordered_map<uint64_t, std::pair<int, int>> surfaceEdge;
    for (size_t t = 0; t < surf->tris.size(); ++t)
        for (int e = 0; e < 3; ++e) {
            const uint64_t key = key2(surf->tris[t][size_t(e)], surf->tris[t][size_t((e + 1) % 3)]);
            auto it = surfaceEdge.find(key);
            if (it == surfaceEdge.end()) surfaceEdge[key] = {surf->face[t], surf->face[t]};
            else it->second.second = surf->face[t];
        }
    std::unordered_map<uint64_t, int> mid;
    std::vector<uint64_t> curvedKey;
    curvedKey.assign(out.nodes.size(), 0);
    static const int edge[6][2] = {{0, 1}, {1, 2}, {2, 0}, {0, 3}, {1, 3}, {2, 3}};
    auto midOf = [&](int a, int b) {
        const uint64_t key = key2(a, b);
        auto it = mid.find(key);
        if (it != mid.end()) return it->second;
        const Point3 &A = out.nodes[size_t(a)], &B = out.nodes[size_t(b)];
        Point3 p = (A + B) / 2;
        bool curved = false;
        if (auto se = surfaceEdge.find(key); se != surfaceEdge.end()) {
            p = detail::surfacePoint(faces, se->second.first, se->second.second, A, B);
            curved = (p - (A + B) / 2).norm() > 0;
        }
        const int id = int(out.nodes.size());
        out.nodes.push_back(p);
        curvedKey.push_back(curved ? key : 0);
        mid[key] = id;
        return id;
    };
    out.tets.reserve(lin->tets.size());
    for (const auto& t : lin->tets) {
        std::array<int, 10> q{};
        for (int i = 0; i < 4; ++i) q[size_t(i)] = t[size_t(i)];
        for (int e = 0; e < 6; ++e) q[size_t(4 + e)] = midOf(t[size_t(edge[e][0])], t[size_t(edge[e][1])]);
        out.tets.push_back(q);
    }
    if (cancelled(cancel)) return Error("FEA_CANCELLED");
    for (int round = 0; round < 8; ++round) {
        bool changed = false;
        for (const auto& q : out.tets) {
            if (jacobianOk(out.nodes, q)) continue;
            for (int e = 0; e < 6; ++e) {
                const int m = q[size_t(4 + e)];
                if (!curvedKey[size_t(m)]) continue;
                out.nodes[size_t(m)] = (out.nodes[size_t(q[size_t(edge[e][0])])] + out.nodes[size_t(q[size_t(edge[e][1])])]) / 2;
                curvedKey[size_t(m)] = 0;
                changed = true;
            }
        }
        if (!changed) break;
    }
    for (size_t t = 0; t < surf->tris.size(); ++t) {
        const auto& tr = surf->tris[t];
        BoundaryTriangle b;
        b.nodes = {tr[0], tr[1], tr[2], 0, 0, 0};
        for (int e = 0; e < 3; ++e) {
            const auto it = mid.find(key2(tr[size_t(e)], tr[size_t((e + 1) % 3)]));
            if (it == mid.end()) return Error("FEA_MESH_FAILED").with("face", double(surf->face[t])).with("detail", std::string("boundary triangle not on a tetrahedron"));
            b.nodes[size_t(3 + e)] = it->second;
        }
        b.face = surf->face[t];
        out.boundary.push_back(b);
    }
    return out;
}

Quality quality(const TetMesh& m, double threshold) {
    if (threshold < 0) threshold = detail::FEMESH_QUALITY_MIN;
    Quality q;
    q.nodes = int(m.nodes.size());
    q.elements = int(m.tets.size());
    for (const auto& t : m.tets) {
        const Point3 &a = m.nodes[size_t(t[0])], &b = m.nodes[size_t(t[1])], &c = m.nodes[size_t(t[2])], &d = m.nodes[size_t(t[3])];
        const double r = detail::radiusRatio(a, b, c, d);
        q.worst = std::min(q.worst, r);
        q.minDihedralDeg = std::min(q.minDihedralDeg, detail::minDihedral(a, b, c, d) * 180 / 3.14159265358979323846);
        if (r < threshold) ++q.below;
        if (!jacobianOk(m.nodes, t)) q.jacobianPositive = false;
    }
    q.belowShare = q.elements ? double(q.below) / q.elements : 0;
    return q;
}

double volume(const TetMesh& m) {
    double v = 0;
    const double pts[4][3] = {{GB, GB, GB}, {GA, GB, GB}, {GB, GA, GB}, {GB, GB, GA}};
    for (const auto& t : m.tets)
        for (const auto& q : pts) v += jacobian(m.nodes, t, q[0], q[1], q[2]) / 24;
    return v;
}

namespace {

double pointTriangle(const Point3& p, const Point3& a, const Point3& b, const Point3& c) {
    const Vec3 ab = b - a, ac = c - a, ap = p - a;
    const double d1 = ab.dot(ap), d2 = ac.dot(ap);
    if (d1 <= 0 && d2 <= 0) return (p - a).norm();
    const Vec3 bp = p - b;
    const double d3 = ab.dot(bp), d4 = ac.dot(bp);
    if (d3 >= 0 && d4 <= d3) return (p - b).norm();
    const double vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) return (p - (a + ab * (d1 / (d1 - d3)))).norm();
    const Vec3 cp = p - c;
    const double d5 = ab.dot(cp), d6 = ac.dot(cp);
    if (d6 >= 0 && d5 <= d6) return (p - c).norm();
    const double vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) return (p - (a + ac * (d2 / (d2 - d6)))).norm();
    const double va = d3 * d6 - d5 * d4;
    if (va <= 0 && (d4 - d3) >= 0 && (d5 - d6) >= 0) return (p - (b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6))))).norm();
    const double den = 1 / (va + vb + vc);
    return (p - (a + ab * (vb * den) + ac * (vc * den))).norm();
}

struct Tri {
    Point3 a, b, c;
    Vec3 n;
    double area = 0;
    int face = 0;
};

Result<std::vector<Tri>> trianglesOf(const kernel::Kernel& k, const kernel::Shape& s, double chord) {
    auto t = kernel::tessellation(k).tessellate(s, kernel::TessParams(chord, detail::FEMESH_ANGLE));
    if (!t) return Error("FEA_UNSUPPORTED_BODY").with("detail", t.error().code);
    std::vector<Tri> out;
    for (const auto& fm : t->faces)
        for (size_t i = 0; i + 2 < fm.triangles.size(); i += 3) {
            auto P = [&](uint32_t v) { return Point3(fm.positions[3 * v], fm.positions[3 * v + 1], fm.positions[3 * v + 2]); };
            Tri x;
            x.a = P(fm.triangles[i]), x.b = P(fm.triangles[i + 1]), x.c = P(fm.triangles[i + 2]);
            const Vec3 n = (x.b - x.a).cross(x.c - x.a);
            x.area = n.norm() / 2;
            if (!(x.area > 0)) continue;
            x.n = n.normalized();
            x.face = fm.face;
            out.push_back(x);
        }
    return out;
}

}

Result<std::vector<ContactPair>> contactPairs(const kernel::Kernel& k, const kernel::Shape& a, const kernel::Shape& b, double tolerance) {
    if (!(tolerance >= 0) || !std::isfinite(tolerance)) return Error("FEA_INVALID_PARAMS").with("name", std::string("tolerance"));
    if (a.null() || b.null()) return Error("FEA_UNSUPPORTED_BODY").with("detail", std::string("no shape"));
    const double chord = std::max(tolerance / 4, 1e-4);
    auto ta = trianglesOf(k, a, chord);
    if (!ta) return ta.error();
    auto tb = trianglesOf(k, b, chord);
    if (!tb) return tb.error();
    Point3 lo = Point3::Constant(1e300), hi = Point3::Constant(-1e300);
    for (const auto& t : *tb) lo = lo.cwiseMin(t.a.cwiseMin(t.b).cwiseMin(t.c)), hi = hi.cwiseMax(t.a.cwiseMax(t.b).cwiseMax(t.c));
    if (tb->empty()) return std::vector<ContactPair>{};
    const double cell = std::max((hi - lo).maxCoeff() / 48, tolerance * 2 + 1e-9);
    const Point3 org = lo - Vec3::Constant(tolerance + cell);
    std::map<std::tuple<int, int, int>, std::vector<int>> grid;
    for (size_t i = 0; i < tb->size(); ++i) {
        const auto& t = (*tb)[i];
        const Point3 mn = t.a.cwiseMin(t.b).cwiseMin(t.c) - Vec3::Constant(tolerance), mx = t.a.cwiseMax(t.b).cwiseMax(t.c) + Vec3::Constant(tolerance);
        for (int z = int((mn.z() - org.z()) / cell); z <= int((mx.z() - org.z()) / cell); ++z)
            for (int y = int((mn.y() - org.y()) / cell); y <= int((mx.y() - org.y()) / cell); ++y)
                for (int x = int((mn.x() - org.x()) / cell); x <= int((mx.x() - org.x()) / cell); ++x) grid[{x, y, z}].push_back(int(i));
    }
    Point3 alo = lo, ahi = hi;
    for (const auto& t : *ta) alo = alo.cwiseMin(t.a.cwiseMin(t.b).cwiseMin(t.c)), ahi = ahi.cwiseMax(t.a.cwiseMax(t.b).cwiseMax(t.c));
    const double sample = (ahi - alo).norm() / 300;
    std::map<std::pair<int, int>, double> area;
    for (const auto& t : *ta) {
        const double longest = std::max({(t.b - t.a).norm(), (t.c - t.b).norm(), (t.a - t.c).norm()});
        const int n = std::clamp(int(std::ceil(longest / sample)), 1, 400);
        const double sub = t.area / (double(n) * n);
        for (int i = 0; i < n; ++i)
            for (int j = 0; i + j < n; ++j)
                for (int up = 0; up < 2; ++up) {
                    if (up && i + j + 1 >= n) continue;
                    const double u = up ? (i + 2.0 / 3) / n : (i + 1.0 / 3) / n, v = up ? (j + 2.0 / 3) / n : (j + 1.0 / 3) / n;
                    const Point3 c = t.a + (t.b - t.a) * u + (t.c - t.a) * v;
                    const auto it = grid.find({int((c.x() - org.x()) / cell), int((c.y() - org.y()) / cell), int((c.z() - org.z()) / cell)});
                    if (it == grid.end()) continue;
                    int bestFace = -1;
                    double best = 1e300;
                    for (int q : it->second) {
                        const auto& w = (*tb)[size_t(q)];
                        if (t.n.dot(w.n) > -0.95) continue;
                        const double d = pointTriangle(c, w.a, w.b, w.c);
                        if (d <= tolerance + 1e-12 && d < best) best = d, bestFace = w.face;
                    }
                    if (bestFace >= 0) area[{t.face, bestFace}] += sub;
                }
    }
    std::vector<ContactPair> out;
    for (const auto& [fp, ar] : area)
        if (ar > 1e-9) out.push_back({fp.first, fp.second, ar});
    return out;
}

}
