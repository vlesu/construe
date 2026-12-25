// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "femesh/femesh_internal.h"

#include "kernel/kernel_geometry.h"
#include "kernel/kernel_tessellation.h"
#include "kernel/kernel_topology.h"
#include "kernel/tessellation.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <tuple>

namespace construe::femesh::detail {

void SizeField::build(const Point3& lo, const Point3& hi, double global, double growth) {
    global_ = global, growth_ = std::max(1.0, growth), smallest_ = global;
    const Vec3 ext = hi - lo;
    const double longest = std::max({ext.x(), ext.y(), ext.z(), 1e-9});
    cell_ = longest / FEMESH_SIZE_GRID;
    lo_ = lo - Vec3::Constant(cell_);
    nx_ = int(std::ceil(ext.x() / cell_)) + 3;
    ny_ = int(std::ceil(ext.y() / cell_)) + 3;
    nz_ = int(std::ceil(ext.z() / cell_)) + 3;
    h_.assign(size_t(nx_) * size_t(ny_) * size_t(nz_), global);
}

void SizeField::addSource(const Point3& p, double h) {
    if (!(h > 0) || h >= global_) return;
    smallest_ = std::min(smallest_, h);
    const Vec3 r = (p - lo_) / cell_;
    const int i0 = std::clamp(int(std::floor(r.x())), 0, nx_ - 2), j0 = std::clamp(int(std::floor(r.y())), 0, ny_ - 2),
              k0 = std::clamp(int(std::floor(r.z())), 0, nz_ - 2);
    for (int k = k0; k <= k0 + 1; ++k)
        for (int j = j0; j <= j0 + 1; ++j)
            for (int i = i0; i <= i0 + 1; ++i) {
                const Point3 node = lo_ + cell_ * Vec3(i, j, k);
                double& v = h_[size_t(index(i, j, k))];
                v = std::min(v, h + (growth_ - 1) * (node - p).norm());
            }
}

void SizeField::addSegment(const Point3& a, const Point3& b, double h) {
    const int n = std::max(1, int(std::ceil((b - a).norm() / (cell_ / 2))));
    for (int i = 0; i <= n; ++i) addSource(a + (b - a) * (double(i) / n), h);
}

void SizeField::addTriangle(const Point3& a, const Point3& b, const Point3& c, double h) {
    const double longest = std::max({(b - a).norm(), (c - b).norm(), (a - c).norm()});
    const int n = std::max(1, int(std::ceil(longest / (cell_ / 2))));
    for (int i = 0; i <= n; ++i)
        for (int j = 0; i + j <= n; ++j) addSource(a + (b - a) * (double(i) / n) + (c - a) * (double(j) / n), h);
}

void SizeField::finish() {
    const double g = growth_ - 1;
    for (int round = 0; round < 2; ++round)
        for (int order = 0; order < 8; ++order) {
            const int di = (order & 1) ? -1 : 1, dj = (order & 2) ? -1 : 1, dk = (order & 4) ? -1 : 1;
            for (int kk = 0; kk < nz_; ++kk)
                for (int jj = 0; jj < ny_; ++jj)
                    for (int ii = 0; ii < nx_; ++ii) {
                        const int i = di > 0 ? ii : nx_ - 1 - ii, j = dj > 0 ? jj : ny_ - 1 - jj, k = dk > 0 ? kk : nz_ - 1 - kk;
                        double& v = h_[size_t(index(i, j, k))];
                        for (int c = -1; c <= 1; ++c)
                            for (int b = -1; b <= 1; ++b)
                                for (int a = -1; a <= 1; ++a) {
                                    const int x = i + a, y = j + b, z = k + c;
                                    if ((a | b | c) == 0 || x < 0 || y < 0 || z < 0 || x >= nx_ || y >= ny_ || z >= nz_) continue;
                                    v = std::min(v, h_[size_t(index(x, y, z))] + g * cell_ * std::sqrt(double(a * a + b * b + c * c)));
                                }
                    }
        }
}

double SizeField::at(const Point3& p) const {
    const Vec3 r = (p - lo_) / cell_;
    const int i = std::clamp(int(std::floor(r.x())), 0, nx_ - 2), j = std::clamp(int(std::floor(r.y())), 0, ny_ - 2),
              k = std::clamp(int(std::floor(r.z())), 0, nz_ - 2);
    double v = global_;
    for (int c = 0; c <= 1; ++c)
        for (int b = 0; b <= 1; ++b)
            for (int a = 0; a <= 1; ++a) v = std::min(v, h_[size_t(index(i + a, j + b, k + c))]);
    return std::max(v, smallest_);
}

Point3 FaceGeometry::project(const Point3& q) const {
    if (!eval) return q;
    double prm[2] = {0, 0};
    if (!eval->nearest(q, prm)) return q;
    Point3 p;
    std::array<Vec3, 2> d1;
    std::array<Vec3, 3> d2;
    if (!eval->eval(prm, p, d1, d2) || !p.allFinite()) return q;
    double best = (p - q).squaredNorm();
    for (int it = 0; it < 12; ++it) {
        const Vec3 r = p - q;
        Eigen::Matrix2d A;
        A << d1[0].dot(d1[0]), d1[0].dot(d1[1]), d1[1].dot(d1[0]), d1[1].dot(d1[1]);
        const Eigen::Vector2d g(d1[0].dot(r), d1[1].dot(r));
        if (std::fabs(A.determinant()) < 1e-300) break;
        const Eigen::Vector2d step = -A.inverse() * g;
        double nprm[2] = {prm[0] + step.x(), prm[1] + step.y()};
        Point3 np;
        std::array<Vec3, 2> nd1;
        std::array<Vec3, 3> nd2;
        if (!eval->eval(nprm, np, nd1, nd2) || !np.allFinite()) break;
        const double dist = (np - q).squaredNorm();
        if (!(dist < best)) break;
        best = dist, p = np, d1 = nd1, prm[0] = nprm[0], prm[1] = nprm[1];
        if (step.norm() < 1e-14) break;
    }
    return p;
}

Point3 surfacePoint(const std::vector<FaceGeometry>& faces, int fa, int fb, const Point3& a, const Point3& b) {
    const Point3 mid = (a + b) / 2;
    const double len = (b - a).norm();
    auto valid = [&](const Point3& p) { return p.allFinite() && (p - mid).norm() <= 0.5 * len; };
    if (fa < 0 || fa >= int(faces.size())) return mid;
    Point3 p = faces[size_t(fa)].project(mid);
    if (fb != fa && fb >= 0 && fb < int(faces.size())) {
        for (int it = 0; it < 12; ++it) {
            const Point3 q = faces[size_t(fb)].project(p);
            const Point3 r = faces[size_t(fa)].project(q);
            const bool done = (r - p).norm() <= 1e-10 * std::max(1.0, len);
            p = r;
            if (done) break;
        }
    }
    return valid(p) ? p : mid;
}

namespace {

uint64_t edgeKey(int a, int b) {
    if (a > b) std::swap(a, b);
    return (uint64_t(uint32_t(a)) << 32) | uint32_t(b);
}

Vec3 triNormal(const Surface& s, const std::array<int, 3>& t) {
    return (s.points[size_t(t[1])] - s.points[size_t(t[0])]).cross(s.points[size_t(t[2])] - s.points[size_t(t[0])]);
}

double minAngle(const Point3& a, const Point3& b, const Point3& c) {
    auto ang = [](const Vec3& u, const Vec3& v) {
        const double d = u.norm() * v.norm();
        return d > 0 ? std::acos(std::clamp(u.dot(v) / d, -1.0, 1.0)) : 0.0;
    };
    return std::min({ang(b - a, c - a), ang(a - b, c - b), ang(a - c, b - c)});
}

std::unordered_map<uint64_t, std::vector<int>> edgeTriangles(const Surface& s) {
    std::unordered_map<uint64_t, std::vector<int>> m;
    m.reserve(s.tris.size() * 2);
    for (size_t t = 0; t < s.tris.size(); ++t)
        for (int e = 0; e < 3; ++e) m[edgeKey(s.tris[t][size_t(e)], s.tris[t][size_t((e + 1) % 3)])].push_back(int(t));
    return m;
}

struct TriGrid {
    Point3 lo;
    double cell = 1;
    int nx = 1, ny = 1, nz = 1;
    std::vector<std::vector<int>> cells;
    void build(const Surface& s, double cellSize) {
        Point3 mn = Point3::Constant(1e300), mx = Point3::Constant(-1e300);
        for (const auto& p : s.points) mn = mn.cwiseMin(p), mx = mx.cwiseMax(p);
        cell = cellSize, lo = mn;
        nx = std::max(1, int(std::ceil((mx.x() - mn.x()) / cell)) + 1);
        ny = std::max(1, int(std::ceil((mx.y() - mn.y()) / cell)) + 1);
        nz = std::max(1, int(std::ceil((mx.z() - mn.z()) / cell)) + 1);
        cells.assign(size_t(nx) * size_t(ny) * size_t(nz), {});
        for (size_t t = 0; t < s.tris.size(); ++t) {
            Point3 a = Point3::Constant(1e300), b = Point3::Constant(-1e300);
            for (int v : s.tris[t]) a = a.cwiseMin(s.points[size_t(v)]), b = b.cwiseMax(s.points[size_t(v)]);
            const auto ia = cellOf(a), ib = cellOf(b);
            for (int k = ia[2]; k <= ib[2]; ++k)
                for (int j = ia[1]; j <= ib[1]; ++j)
                    for (int i = ia[0]; i <= ib[0]; ++i) cells[size_t((k * ny + j) * nx + i)].push_back(int(t));
        }
    }
    std::array<int, 3> cellOf(const Point3& p) const {
        return {std::clamp(int((p.x() - lo.x()) / cell), 0, nx - 1), std::clamp(int((p.y() - lo.y()) / cell), 0, ny - 1),
                std::clamp(int((p.z() - lo.z()) / cell), 0, nz - 1)};
    }
};

double rayToOpposite(const Surface& s, const TriGrid& g, const Point3& o, const Vec3& d, double tMax, int skipTri) {
    double best = 1e300;
    std::set<int> seen;
    const int steps = int(std::ceil(tMax / (g.cell / 2))) + 1;
    for (int st = 0; st <= steps; ++st) {
        const Point3 q = o + d * std::min(tMax, st * g.cell / 2);
        const auto c = g.cellOf(q);
        for (int t : g.cells[size_t((c[2] * g.ny + c[1]) * g.nx + c[0])]) {
            if (!seen.insert(t).second) continue;
            if (t == skipTri) continue;
            const auto& tr = s.tris[size_t(t)];
            const Point3 &a = s.points[size_t(tr[0])], &b = s.points[size_t(tr[1])], &cc = s.points[size_t(tr[2])];
            const Vec3 n = (b - a).cross(cc - a);
            if (n.dot(d) <= 0) continue;
            const Vec3 e1 = b - a, e2 = cc - a, pv = d.cross(e2);
            const double det = e1.dot(pv);
            if (std::fabs(det) < 1e-300) continue;
            const Vec3 tv = o - a;
            const double u = tv.dot(pv) / det;
            if (u < 0 || u > 1) continue;
            const Vec3 qv = tv.cross(e1);
            const double v = d.dot(qv) / det;
            if (v < 0 || u + v > 1) continue;
            const double t1 = e2.dot(qv) / det;
            if (t1 > 0 && t1 < best) best = t1;
        }
        if (best <= st * g.cell / 2) break;
    }
    return best <= tMax ? best : 1e300;
}

std::pair<int, int> duplicatePoints(const Surface& s) {
    std::map<std::tuple<double, double, double>, int> seen;
    for (size_t i = 0; i < s.points.size(); ++i) {
        const auto key = std::make_tuple(s.points[i].x(), s.points[i].y(), s.points[i].z());
        auto [it, fresh] = seen.emplace(key, int(i));
        if (!fresh) return {it->second, int(i)};
    }
    return {-1, -1};
}

}

void flipToDelaunay(Surface& s) {
    for (int pass = 0; pass < 100; ++pass) {
        auto et = edgeTriangles(s);
        std::vector<uint64_t> keys;
        keys.reserve(et.size());
        for (const auto& kv : et) keys.push_back(kv.first);
        std::sort(keys.begin(), keys.end());
        std::vector<char> used(s.tris.size(), 0);
        int flips = 0;
        for (uint64_t key : keys) {
            const auto& ts = et[key];
            if (ts.size() != 2 || used[size_t(ts[0])] || used[size_t(ts[1])]) continue;
            const int t1 = ts[0], t2 = ts[1];
            if (s.face[size_t(t1)] != s.face[size_t(t2)]) continue;
            const int a = int(key >> 32), b = int(key & 0xffffffffu);
            auto other = [&](int t) {
                for (int v : s.tris[size_t(t)])
                    if (v != a && v != b) return v;
                return -1;
            };
            const int c = other(t1), d = other(t2);
            if (c < 0 || d < 0 || et.count(edgeKey(c, d))) continue;
            const Point3 &A = s.points[size_t(a)], &B = s.points[size_t(b)], &C = s.points[size_t(c)], &D = s.points[size_t(d)];
            auto angle = [](const Vec3& u, const Vec3& v) {
                const double l = u.norm() * v.norm();
                return l > 0 ? std::acos(std::clamp(u.dot(v) / l, -1.0, 1.0)) : 0.0;
            };
            if (angle(A - C, B - C) + angle(A - D, B - D) <= 3.14159265358979323846 + 1e-9) continue;
            if (std::min(minAngle(C, D, A), minAngle(C, D, B)) <= std::min(minAngle(A, B, C), minAngle(A, B, D))) continue;
            auto tr = s.tris[size_t(t1)];
            int e = 0;
            for (; e < 3; ++e)
                if (tr[size_t((e + 2) % 3)] == c) break;
            const int x = tr[size_t(e)], y = tr[size_t((e + 1) % 3)];
            const std::array<int, 3> n1{x, d, c}, n2{d, y, c};
            const Vec3 old = triNormal(s, s.tris[size_t(t1)]).normalized() + triNormal(s, s.tris[size_t(t2)]).normalized();
            const Vec3 m1 = triNormal(s, n1), m2 = triNormal(s, n2);
            if (m1.norm() <= 0 || m2.norm() <= 0 || old.norm() <= 0) continue;
            const double cosLimit = std::cos(30.0 * 3.14159265358979323846 / 180);
            if (m1.normalized().dot(old.normalized()) < cosLimit || m2.normalized().dot(old.normalized()) < cosLimit) continue;
            s.tris[size_t(t1)] = n1, s.tris[size_t(t2)] = n2;
            used[size_t(t1)] = used[size_t(t2)] = 1;
            et[edgeKey(c, d)] = {t1, t2};
            ++flips;
        }
        if (flips == 0) break;
    }
}

Result<Surface> surfaceMesh(const kernel::Kernel& k, const kernel::Shape& shape, const MeshParams& params, SizeField& field,
                            std::vector<FaceGeometry>& faces, const Cancel* cancel) {
    const int nf = kernel::topology(k).counts(shape).faces;
    if (nf <= 0) return Error("FEA_UNSUPPORTED_BODY").with("detail", std::string("no faces"));
    double smallest = params.size;
    for (const auto& l : params.local) smallest = std::min(smallest, l.size);
    auto tess = kernel::tessellation(k).tessellate(shape, kernel::TessParams(FEMESH_CHORD_REL * smallest, FEMESH_ANGLE), cancel);
    if (!tess) {
        if (tess.error().code == "KERNEL_CANCELLED") return Error("FEA_CANCELLED");
        return Error("FEA_MESH_FAILED").with("detail", std::string("tessellation")).with("cause", tess.error().code);
    }
    if (!tess->failedFaces.empty()) return Error("FEA_MESH_FAILED").with("face", double(tess->failedFaces.front())).with("detail", std::string("tessellation"));
    Point3 lo = Point3::Constant(1e300), hi = Point3::Constant(-1e300);
    for (const auto& fm : tess->faces)
        for (size_t i = 0; i + 2 < fm.positions.size(); i += 3) {
            const Point3 p(fm.positions[i], fm.positions[i + 1], fm.positions[i + 2]);
            lo = lo.cwiseMin(p), hi = hi.cwiseMax(p);
        }
    if (!(lo.x() <= hi.x())) return Error("FEA_UNSUPPORTED_BODY").with("detail", std::string("empty tessellation"));
    const double diag = (hi - lo).norm();
    const double weld = std::max(FEMESH_WELD_REL * diag, 1e-12);
    Surface s;
    std::map<std::tuple<int64_t, int64_t, int64_t>, std::vector<int>> grid;
    const double wc = 4 * weld;
    auto vertexOf = [&](const Point3& p) {
        const int64_t cx = int64_t(std::floor(p.x() / wc)), cy = int64_t(std::floor(p.y() / wc)), cz = int64_t(std::floor(p.z() / wc));
        for (int64_t a = -1; a <= 1; ++a)
            for (int64_t b = -1; b <= 1; ++b)
                for (int64_t c = -1; c <= 1; ++c) {
                    const auto it = grid.find({cx + a, cy + b, cz + c});
                    if (it == grid.end()) continue;
                    for (int v : it->second)
                        if ((s.points[size_t(v)] - p).norm() <= weld) return v;
                }
        s.points.push_back(p);
        grid[{cx, cy, cz}].push_back(int(s.points.size()) - 1);
        return int(s.points.size()) - 1;
    };
    for (const auto& fm : tess->faces) {
        if (fm.face < 0 || fm.face >= nf) continue;
        std::vector<int> local(fm.positions.size() / 3);
        for (size_t i = 0; i < local.size(); ++i)
            local[i] = vertexOf(Point3(fm.positions[3 * i], fm.positions[3 * i + 1], fm.positions[3 * i + 2]));
        for (size_t t = 0; t + 2 < fm.triangles.size(); t += 3) {
            const int a = local[fm.triangles[t]], b = local[fm.triangles[t + 1]], c = local[fm.triangles[t + 2]];
            if (a == b || b == c || a == c) continue;
            s.tris.push_back({a, b, c});
            s.face.push_back(fm.face);
        }
    }
    if (cancelled(cancel)) return Error("FEA_CANCELLED");
    {
        std::vector<int> count(size_t(nf), 0);
        for (int f : s.face) ++count[size_t(f)];
        for (int f = 0; f < nf; ++f)
            if (count[size_t(f)] == 0) return Error("FEA_MESH_FAILED").with("face", double(f)).with("detail", std::string("face without triangles"));
        std::unordered_map<uint64_t, int> dir;
        for (const auto& t : s.tris)
            for (int e = 0; e < 3; ++e) {
                const int a = t[size_t(e)], b = t[size_t((e + 1) % 3)];
                dir[edgeKey(a, b)] += a < b ? 1 : 100;
            }
        for (const auto& [key, v] : dir)
            if (v != 101) return Error("FEA_UNSUPPORTED_BODY").with("detail", std::string(v == 2 || v == 200 ? "inconsistent orientation" : "open or non-manifold shell"));
    }
    {
        double vol = 0;
        for (const auto& t : s.tris) vol += s.points[size_t(t[0])].dot(s.points[size_t(t[1])].cross(s.points[size_t(t[2])]));
        if (vol < 0)
            for (auto& t : s.tris) std::swap(t[1], t[2]);
    }
    if (const auto dup = duplicatePoints(s); dup.first >= 0)
        return Error("FEA_MESH_FAILED").with("detail", std::string("duplicate points after welding ") + std::to_string(dup.first) + " " + std::to_string(dup.second));
    faces.assign(size_t(nf), {});
    for (int f = 0; f < nf; ++f) {
        auto ev = kernel::geometry(k).faceEvaluator(shape, f);
        if (ev) faces[size_t(f)].eval = *ev;
    }
    field.build(lo, hi, params.size, params.growth);
    for (const auto& l : params.local) {
        if (l.kind == LocalSize::Kind::Face && l.index >= 0 && l.index < nf)
            for (size_t t = 0; t < s.tris.size(); ++t)
                if (s.face[t] == l.index)
                    field.addTriangle(s.points[size_t(s.tris[t][0])], s.points[size_t(s.tris[t][1])], s.points[size_t(s.tris[t][2])], l.size);
        if (l.kind == LocalSize::Kind::Edge)
            for (const auto& em : tess->edges)
                if (em.edge == l.index)
                    for (const auto& pl : em.polylines)
                        for (size_t i = 0; i + 5 < pl.size(); i += 3)
                            field.addSegment(Point3(pl[i], pl[i + 1], pl[i + 2]), Point3(pl[i + 3], pl[i + 4], pl[i + 5]), l.size);
        if (l.kind == LocalSize::Kind::Vertex)
            for (const auto& vp : tess->vertices)
                if (vp.vertex == l.index) field.addSource(Point3(vp.position[0], vp.position[1], vp.position[2]), l.size);
    }
    {
        for (const auto& [key, ts] : edgeTriangles(s)) {
            if (ts.size() != 2 || s.face[size_t(ts[0])] != s.face[size_t(ts[1])]) continue;
            const Vec3 n0 = triNormal(s, s.tris[size_t(ts[0])]), n1 = triNormal(s, s.tris[size_t(ts[1])]);
            if (n0.norm() <= 0 || n1.norm() <= 0) continue;
            const double th = std::acos(std::clamp(n0.normalized().dot(n1.normalized()), -1.0, 1.0));
            const Point3 &a = s.points[size_t(key >> 32)], &b = s.points[size_t(key & 0xffffffffu)];
            if (th > 1e-6) field.addSegment(a, b, FEMESH_CURVE_ANGLE * (b - a).norm() / th);
        }
        for (const auto& em : tess->edges)
            for (const auto& pl : em.polylines)
                for (size_t i = 0; i + 8 < pl.size(); i += 3) {
                    const Point3 a(pl[i], pl[i + 1], pl[i + 2]), b(pl[i + 3], pl[i + 4], pl[i + 5]), c(pl[i + 6], pl[i + 7], pl[i + 8]);
                    const Vec3 u = b - a, v = c - b;
                    if (u.norm() <= 0 || v.norm() <= 0) continue;
                    const double th = std::acos(std::clamp(u.normalized().dot(v.normalized()), -1.0, 1.0));
                    if (th > 1e-6) field.addSegment(a, c, FEMESH_CURVE_ANGLE * 0.5 * (u.norm() + v.norm()) / th);
                }
    }
    {
        struct Seg {
            Point3 a, b;
            int edge;
        };
        std::vector<Seg> segs;
        std::vector<double> length;
        std::vector<std::pair<Point3, Point3>> ends;
        for (const auto& em : tess->edges) {
            if (em.edge < 0) continue;
            if (size_t(em.edge) >= length.size()) length.resize(size_t(em.edge) + 1, 0), ends.resize(size_t(em.edge) + 1);
            for (const auto& pl : em.polylines) {
                if (pl.size() < 6) continue;
                if (length[size_t(em.edge)] == 0) ends[size_t(em.edge)].first = Point3(pl[0], pl[1], pl[2]);
                ends[size_t(em.edge)].second = Point3(pl[pl.size() - 3], pl[pl.size() - 2], pl[pl.size() - 1]);
                for (size_t i = 0; i + 5 < pl.size(); i += 3) {
                    const Point3 a(pl[i], pl[i + 1], pl[i + 2]), b(pl[i + 3], pl[i + 4], pl[i + 5]);
                    segs.push_back({a, b, em.edge});
                    length[size_t(em.edge)] += (b - a).norm();
                }
            }
        }
        const double near = 1e-6 * diag;
        auto shareVertex = [&](int e1, int e2) {
            const auto &x = ends[size_t(e1)], &y = ends[size_t(e2)];
            for (const Point3& p : {x.first, x.second})
                for (const Point3& q : {y.first, y.second})
                    if ((p - q).norm() <= near) return true;
            return false;
        };
        for (const Seg& sg : segs)
            if (length[size_t(sg.edge)] < params.size) field.addSegment(sg.a, sg.b, length[size_t(sg.edge)]);
        for (const Seg& sg : segs) {
            const int n = std::max(1, int(std::ceil((sg.b - sg.a).norm() / (params.size / 4))));
            for (int i = 0; i <= n; ++i) {
                const Point3 p = sg.a + (sg.b - sg.a) * (double(i) / n);
                double d = params.size;
                for (const Seg& o : segs) {
                    if (o.edge == sg.edge || shareVertex(o.edge, sg.edge)) continue;
                    const Vec3 ab = o.b - o.a;
                    const double l2 = ab.squaredNorm();
                    const double u = l2 > 0 ? std::clamp((p - o.a).dot(ab) / l2, 0.0, 1.0) : 0.0;
                    d = std::min(d, (o.a + ab * u - p).norm());
                }
                if (d < params.size && d > near) field.addSource(p, d);
            }
        }
    }
    {
        TriGrid g;
        g.build(s, std::max(params.size / 2, diag / 200));
        const double tMax = params.size * FEMESH_WALL_LAYERS;
        const double step = std::min(params.size / 2, field.cell() / 2);
        for (size_t t = 0; t < s.tris.size(); ++t) {
            if ((t & 255) == 0 && cancelled(cancel)) return Error("FEA_CANCELLED");
            const auto& tr = s.tris[t];
            const Point3 &a = s.points[size_t(tr[0])], &b = s.points[size_t(tr[1])], &c = s.points[size_t(tr[2])];
            const Vec3 nrm = triNormal(s, tr);
            if (nrm.norm() <= 0) continue;
            const Vec3 d = -nrm.normalized();
            const double longest = std::max({(b - a).norm(), (c - b).norm(), (a - c).norm()});
            const int n = std::max(1, int(std::ceil(longest / step)));
            for (int i = 0; i <= n; ++i)
                for (int j = 0; i + j <= n; ++j) {
                    const Point3 p = a + (b - a) * (double(i) / n) + (c - a) * (double(j) / n);
                    const double h = rayToOpposite(s, g, p + d * (1e-9 * diag), d, tMax, int(t));
                    if (h < tMax && h > 1e-6 * diag) field.addSource(p, h / FEMESH_WALL_LAYERS);
                }
        }
    }
    field.finish();
    for (int pass = 0; pass < 64; ++pass) {
        if (cancelled(cancel)) return Error("FEA_CANCELLED");
        const auto et = edgeTriangles(s);
        struct Cand {
            double ratio;
            int a, b;
        };
        std::vector<Cand> cand;
        for (const auto& [key, ts] : et) {
            const int a = int(key >> 32), b = int(key & 0xffffffffu);
            const Point3 &pa = s.points[size_t(a)], &pb = s.points[size_t(b)];
            const double r = (pb - pa).norm() / field.at((pa + pb) / 2);
            if (r > 1.0) cand.push_back({r, a, b});
        }
        for (size_t t = 0; t < s.tris.size(); ++t) {
            const auto& tr = s.tris[t];
            const Point3 &A = s.points[size_t(tr[0])], &B = s.points[size_t(tr[1])], &C = s.points[size_t(tr[2])];
            if (minAngle(A, B, C) >= FEMESH_SKINNY_DEG * 3.14159265358979323846 / 180) continue;
            int e = 0;
            double best = -1;
            for (int k = 0; k < 3; ++k) {
                const double l = (s.points[size_t(tr[size_t((k + 1) % 3)])] - s.points[size_t(tr[size_t(k)])]).norm();
                if (l > best) best = l, e = k;
            }
            const int a = tr[size_t(e)], b = tr[size_t((e + 1) % 3)];
            const double h = field.at((s.points[size_t(a)] + s.points[size_t(b)]) / 2);
            if (best > FEMESH_SKINNY_MIN_REL * h) cand.push_back({best / h, std::min(a, b), std::max(a, b)});
        }
        if (cand.empty()) break;
        std::sort(cand.begin(), cand.end(), [](const Cand& x, const Cand& y) {
            return x.ratio != y.ratio ? x.ratio > y.ratio : std::tie(x.a, x.b) < std::tie(y.a, y.b);
        });
        std::vector<char> used(s.tris.size(), 0);
        for (const auto& c : cand) {
            const auto& ts = et.at(edgeKey(c.a, c.b));
            if (ts.size() != 2 || used[size_t(ts[0])] || used[size_t(ts[1])]) continue;
            const int t1 = ts[0], t2 = ts[1];
            const Point3 M = surfacePoint(faces, s.face[size_t(t1)], s.face[size_t(t2)], s.points[size_t(c.a)], s.points[size_t(c.b)]);
            int snap = -1, snapTri = -1;
            bool turned = false;
            for (int t : {t1, t2}) {
                const auto& tr = s.tris[size_t(t)];
                int e = 0;
                for (; e < 3; ++e)
                    if (edgeKey(tr[size_t(e)], tr[size_t((e + 1) % 3)]) == edgeKey(c.a, c.b)) break;
                const Point3 &P0 = s.points[size_t(tr[size_t(e)])], &Q0 = s.points[size_t(tr[size_t((e + 1) % 3)])];
                const int r = tr[size_t((e + 2) % 3)];
                const Point3& R0 = s.points[size_t(r)];
                const Vec3 n0 = triNormal(s, tr);
                const double sa = (M - P0).cross(R0 - P0).dot(n0), sb = (Q0 - M).cross(R0 - M).dot(n0);
                const bool thin = std::min(minAngle(P0, M, R0), minAngle(M, Q0, R0)) < FEMESH_FLIP_MIN_ANGLE;
                if (sa > 0 && sb > 0 && !thin) continue;
                turned = true;
                if (snap < 0 && s.face[size_t(t1)] != s.face[size_t(t2)]) snap = r, snapTri = t;
                else snap = -2;
            }
            if (turned) {
                if (snap < 0) continue;
                std::vector<int> around;
                for (size_t t = 0; t < s.tris.size(); ++t)
                    if (int(t) != snapTri && std::find(s.tris[t].begin(), s.tris[t].end(), snap) != s.tris[t].end()) around.push_back(int(t));
                bool ok = true;
                for (int t : around) ok = ok && !used[size_t(t)] && s.face[size_t(t)] == s.face[size_t(snapTri)];
                const Point3 old = s.points[size_t(snap)];
                std::vector<Vec3> before;
                for (int t : around) before.push_back(triNormal(s, s.tris[size_t(t)]));
                s.points[size_t(snap)] = M;
                for (size_t i = 0; ok && i < around.size(); ++i) {
                    const Vec3 n1 = triNormal(s, s.tris[size_t(around[i])]);
                    const auto& x = s.tris[size_t(around[i])];
                    ok = n1.norm() > 0 && before[i].norm() > 0 && n1.normalized().dot(before[i].normalized()) > 0.5 &&
                         minAngle(s.points[size_t(x[0])], s.points[size_t(x[1])], s.points[size_t(x[2])]) >= FEMESH_FLIP_MIN_ANGLE;
                }
                if (!ok) {
                    s.points[size_t(snap)] = old;
                    continue;
                }
                for (int t : around) used[size_t(t)] = 1;
                used[size_t(t1)] = used[size_t(t2)] = 1;
                const int other = snapTri == t1 ? t2 : t1;
                auto tr = s.tris[size_t(other)];
                int e = 0;
                for (; e < 3; ++e)
                    if (edgeKey(tr[size_t(e)], tr[size_t((e + 1) % 3)]) == edgeKey(c.a, c.b)) break;
                const int p = tr[size_t(e)], q = tr[size_t((e + 1) % 3)], r = tr[size_t((e + 2) % 3)];
                s.tris[size_t(other)] = {p, snap, r};
                s.tris[size_t(snapTri)] = {snap, q, r};
                s.face[size_t(snapTri)] = s.face[size_t(other)];
                continue;
            }
            used[size_t(ts[0])] = used[size_t(ts[1])] = 1;
            const int m = int(s.points.size());
            s.points.push_back(M);
            for (int t : {t1, t2}) {
                auto tr = s.tris[size_t(t)];
                int e = 0;
                for (; e < 3; ++e)
                    if (edgeKey(tr[size_t(e)], tr[size_t((e + 1) % 3)]) == edgeKey(c.a, c.b)) break;
                const int p = tr[size_t(e)], q = tr[size_t((e + 1) % 3)], r = tr[size_t((e + 2) % 3)];
                s.tris[size_t(t)] = {p, m, r};
                s.tris.push_back({m, q, r});
                s.face.push_back(s.face[size_t(t)]);
                used.push_back(1);
            }
        }
        if (s.tris.size() > size_t(params.maxElements) * 4) return Error("FEA_MAX_ELEMENTS").with("elements", double(s.tris.size()));
        flipToDelaunay(s);
    }
    if (const auto dup = duplicatePoints(s); dup.first >= 0)
        return Error("FEA_MESH_FAILED").with("detail", std::string("duplicate points after splitting ") + std::to_string(dup.first) + " " + std::to_string(dup.second));
    flipToDelaunay(s);
    for (int pass = 0; pass < 16; ++pass) {
        if (cancelled(cancel)) return Error("FEA_CANCELLED");
        std::vector<std::set<int>> around(s.points.size());
        std::vector<std::vector<int>> star(s.points.size());
        for (size_t t = 0; t < s.tris.size(); ++t)
            for (int v : s.tris[t]) around[size_t(v)].insert(s.face[t]), star[size_t(v)].push_back(int(t));
        struct Short {
            double ratio;
            int u, v;
        };
        std::vector<Short> cand;
        for (const auto& [key, ts] : edgeTriangles(s)) {
            const int a = int(key >> 32), b = int(key & 0xffffffffu);
            const double r = (s.points[size_t(a)] - s.points[size_t(b)]).norm() / field.at((s.points[size_t(a)] + s.points[size_t(b)]) / 2);
            if (r >= FEMESH_COLLAPSE_REL || ts.size() != 2) continue;
            const bool ia = around[size_t(a)].size() == 1, ib = around[size_t(b)].size() == 1;
            if (ia) cand.push_back({r, a, b});
            else if (ib) cand.push_back({r, b, a});
        }
        if (cand.empty()) break;
        std::sort(cand.begin(), cand.end(), [](const Short& x, const Short& y) {
            return x.ratio != y.ratio ? x.ratio < y.ratio : std::tie(x.u, x.v) < std::tie(y.u, y.v);
        });
        std::vector<char> touched(s.points.size(), 0), dead(s.tris.size(), 0);
        int done = 0;
        for (const auto& c : cand) {
            bool busy = touched[size_t(c.u)] || touched[size_t(c.v)];
            for (int t : star[size_t(c.u)])
                for (int x : s.tris[size_t(t)]) busy = busy || touched[size_t(x)];
            if (busy) continue;
            std::set<int> nu, nv;
            for (int t : star[size_t(c.u)])
                for (int x : s.tris[size_t(t)]) nu.insert(x);
            for (int t : star[size_t(c.v)])
                for (int x : s.tris[size_t(t)]) nv.insert(x);
            int common = 0;
            for (int x : nu)
                if (x != c.u && x != c.v && nv.count(x)) ++common;
            if (common != 2) continue;
            bool ok = true;
            double before = 1e9;
            for (int t : star[size_t(c.u)]) {
                const auto& tr = s.tris[size_t(t)];
                before = std::min(before, minAngle(s.points[size_t(tr[0])], s.points[size_t(tr[1])], s.points[size_t(tr[2])]));
            }
            const double floorAngle = std::min(before, FEMESH_SKINNY_DEG / 2 * 3.14159265358979323846 / 180);
            for (int t : star[size_t(c.u)]) {
                const auto& tr = s.tris[size_t(t)];
                if (std::find(tr.begin(), tr.end(), c.v) != tr.end()) continue;
                auto nt = tr;
                for (int& x : nt)
                    if (x == c.u) x = c.v;
                const Vec3 n0 = triNormal(s, tr), n1 = triNormal(s, nt);
                if (n0.norm() <= 0 || n1.norm() <= 0 || n0.normalized().dot(n1.normalized()) < std::cos(30.0 * 3.14159265358979323846 / 180) ||
                    minAngle(s.points[size_t(nt[0])], s.points[size_t(nt[1])], s.points[size_t(nt[2])]) < floorAngle) {
                    ok = false;
                    break;
                }
            }
            if (!ok) continue;
            for (int t : star[size_t(c.u)]) {
                auto& tr = s.tris[size_t(t)];
                if (std::find(tr.begin(), tr.end(), c.v) != tr.end()) {
                    dead[size_t(t)] = 1;
                    continue;
                }
                for (int& x : tr)
                    if (x == c.u) x = c.v;
            }
            for (int x : nu) touched[size_t(x)] = 1;
            ++done;
        }
        if (done == 0) break;
        std::vector<std::array<int, 3>> tris;
        std::vector<int> face;
        for (size_t t = 0; t < s.tris.size(); ++t)
            if (!dead[t]) tris.push_back(s.tris[t]), face.push_back(s.face[t]);
        std::vector<int> remap(s.points.size(), -1);
        std::vector<Point3> points;
        for (auto& tr : tris)
            for (int& x : tr) {
                if (remap[size_t(x)] < 0) remap[size_t(x)] = int(points.size()), points.push_back(s.points[size_t(x)]);
                x = remap[size_t(x)];
            }
        s.points = std::move(points);
        s.tris = std::move(tris);
        s.face = std::move(face);
        flipToDelaunay(s);
    }
    s.faces.assign(s.points.size(), 0);
    {
        std::vector<std::set<int>> around(s.points.size());
        for (size_t t = 0; t < s.tris.size(); ++t)
            for (int v : s.tris[t]) around[size_t(v)].insert(s.face[t]);
        for (size_t v = 0; v < s.points.size(); ++v) s.faces[v] = int(around[v].size());
    }
    {
        std::vector<std::vector<int>> star(s.points.size());
        for (size_t t = 0; t < s.tris.size(); ++t)
            for (int v : s.tris[t]) star[size_t(v)].push_back(int(t));
        for (int pass = 0; pass < 3; ++pass)
            for (size_t v = 0; v < s.points.size(); ++v) {
                if (s.faces[v] != 1 || star[v].empty()) continue;
                Point3 avg = Point3::Zero();
                int n = 0;
                for (int t : star[v])
                    for (int u : s.tris[size_t(t)])
                        if (u != int(v)) avg += s.points[size_t(u)], ++n;
                avg /= std::max(1, n);
                const Point3 old = s.points[v];
                double before = 1e9;
                std::vector<Vec3> oldN;
                for (int t : star[v]) {
                    const auto& tr = s.tris[size_t(t)];
                    before = std::min(before, minAngle(s.points[size_t(tr[0])], s.points[size_t(tr[1])], s.points[size_t(tr[2])]));
                    oldN.push_back(triNormal(s, tr).normalized());
                }
                s.points[v] = faces[size_t(s.face[size_t(star[v][0])])].project(avg);
                double after = 1e9;
                bool ok = s.points[v].allFinite();
                for (size_t i = 0; ok && i < star[v].size(); ++i) {
                    const auto& tr = s.tris[size_t(star[v][i])];
                    after = std::min(after, minAngle(s.points[size_t(tr[0])], s.points[size_t(tr[1])], s.points[size_t(tr[2])]));
                    const Vec3 nn = triNormal(s, tr);
                    ok = nn.norm() > 0 && nn.normalized().dot(oldN[i]) > 0.8;
                }
                if (!ok || after <= before) s.points[v] = old;
            }
    }
    flipToDelaunay(s);
    if (const auto dup = duplicatePoints(s); dup.first >= 0)
        return Error("FEA_MESH_FAILED").with("detail", std::string("duplicate points after smoothing ") + std::to_string(dup.first) + " " + std::to_string(dup.second));
    return s;
}

}
