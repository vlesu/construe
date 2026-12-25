// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "meshfit/meshfit_internal.h"

#include "base_geom/constants.h"
#include "base_geom/spline.h"
#include "kernel/algorithms.h"
#include "kernel/kernel_fwd.h"

#include <Eigen/Cholesky>
#include <Eigen/Dense>
#include <Eigen/Sparse>
#include <Eigen/SparseCholesky>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>

namespace construe::meshfit {

namespace {

constexpr int DEG = 3;
constexpr int SPLINE_POLES[] = {4, 6, 8, 12, 16, 24, 32, 48, 64};
constexpr int CLOSEST_ITER = 30;
constexpr int SPLINE_RING_MIN_POLES = 6;

struct Basis {
    int k = 0;
    double d[3][spline::SPLINE_MAX_DEGREE + 1] = {};
};
Basis basisAt(const std::vector<double>& U, int n, int p, double t) {
    spline::Flat f;
    f.p = p;
    f.U = U;
    f.P.assign(size_t(n), Point2::Zero());
    f.a = U[size_t(p)], f.b = U[size_t(n)];
    Basis b;
    b.k = spline::findSpan(f, t);
    spline::basisDers(f, b.k, t, 1, b.d);
    return b;
}

std::vector<double> uniformKnots(int n, double a, double b) {
    std::vector<double> U;
    for (int i = 0; i <= DEG; ++i) U.push_back(a);
    for (int i = 1; i < n - DEG; ++i) U.push_back(a + (b - a) * i / (n - DEG));
    for (int i = 0; i <= DEG; ++i) U.push_back(b);
    return U;
}

void frame(const Vec3& n, Vec3& e1, Vec3& e2) {
    e1 = n.unitOrthogonal();
    e2 = n.cross(e1);
}
void ringFrame(const Vec3& d, Vec3& e1, Vec3& e2) {
    e1 = kernel::seamDirection(d);
    e2 = d.cross(e1);
}

}

Point3 splinePoint(const kernel::BSplineSurfaceSpec& s, double u, double v, Vec3* su, Vec3* sv) {
    const Basis bu = basisAt(s.Uu, s.nu, s.pu, u), bv = basisAt(s.Uv, s.nv, s.pv, v);
    Point3 x = Point3::Zero();
    Vec3 du = Vec3::Zero(), dv = Vec3::Zero();
    for (int a = 0; a <= s.pu; ++a)
        for (int b = 0; b <= s.pv; ++b) {
            const Point3& P = s.P[size_t(bu.k - s.pu + a) * size_t(s.nv) + size_t(bv.k - s.pv + b)];
            x += bu.d[0][a] * bv.d[0][b] * P;
            du += bu.d[1][a] * bv.d[0][b] * P;
            dv += bu.d[0][a] * bv.d[1][b] * P;
        }
    if (su) *su = du;
    if (sv) *sv = dv;
    return x;
}

void splineClosest(const SurfaceSpec& s, const Point3& p, double* u, double* v) {
    const auto& b = s.spline;
    const Vec3 d = s.dir.normalized();
    const bool ring = splineRing(b), ball = ring && splineBall(b);
    Vec3 e1, e2;
    if (ring) ringFrame(d, e1, e2);
    else frame(d, e1, e2);
    const double u0 = b.Uu.front(), u1 = b.Uu.back(), v0 = b.Uv.front(), v1 = b.Uv.back();
    const Vec3 w = p - s.point;
    double x = 0, y = 0;
    if (ring) {
        x = std::atan2(w.dot(e2), w.dot(e1));
        if (x < 0) x += TWO_PI;
        if (ball) y = std::clamp(std::atan2((w - w.dot(d) * d).norm(), w.dot(d)), v0, v1);
        else y = std::clamp(w.dot(d), v0, v1);
    } else {
        x = std::clamp(w.dot(e1), u0, u1), y = std::clamp(w.dot(e2), v0, v1);
        const double d0 = (splinePoint(b, x, y) - p).squaredNorm();
        size_t best = 0;
        for (size_t q = 1; q < b.P.size(); ++q)
            if ((b.P[q] - p).squaredNorm() < (b.P[best] - p).squaredNorm()) best = q;
        auto greville = [](const std::vector<double>& U, int deg, int i) {
            double g = 0;
            for (int k = 1; k <= deg; ++k) g += U[size_t(i + k)];
            return g / deg;
        };
        const double gx = greville(b.Uu, b.pu, int(best / size_t(b.nv))), gy = greville(b.Uv, b.pv, int(best % size_t(b.nv)));
        if ((splinePoint(b, gx, gy) - p).squaredNorm() < d0) x = gx, y = gy;
    }
    auto wrapU = [&](double a) {
        if (!ring) return std::clamp(a, u0, u1);
        const double per = u1 - u0;
        a = u0 + std::fmod(a - u0, per);
        return a < u0 ? a + per : a;
    };
    for (int it = 0; it < CLOSEST_ITER; ++it) {
        Vec3 su, sv;
        const Vec3 r = splinePoint(b, x, y, &su, &sv) - p;
        Eigen::Matrix2d J;
        J << su.dot(su), su.dot(sv), su.dot(sv), sv.dot(sv);
        const Eigen::Vector2d g(su.dot(r), sv.dot(r));
        const Eigen::Vector2d dd = J.ldlt().solve(-g);
        if (!dd.allFinite()) break;
        if (ball) {
            auto at = [&](double s, double& ux, double& vy) {
                ux = x + s * dd.x(), vy = y + s * dd.y();
                if (vy < v0) vy = 2 * v0 - vy, ux += PI;
                if (vy > v1) vy = 2 * v1 - vy, ux += PI;
                ux = wrapU(ux), vy = std::clamp(vy, v0, v1);
            };
            double s = 1, nx = x, ny = y;
            bool better = false;
            for (int h = 0; h < 20 && !better; ++h, s /= 2) {
                at(s, nx, ny);
                better = (splinePoint(b, nx, ny) - p).squaredNorm() < r.squaredNorm();
            }
            if (!better) break;
            const bool small = std::abs(nx - x) + std::abs(ny - y) <= 1e-12 * (1 + std::abs(x) + std::abs(y));
            x = nx, y = ny;
            if (small) break;
            continue;
        }
        const double nx = wrapU(x + dd.x()), ny = std::clamp(y + dd.y(), v0, v1);
        const bool small = std::abs(dd.x()) + std::abs(ny - y) <= 1e-12 * (1 + std::abs(x) + std::abs(y));
        x = nx, y = ny;
        if (small) break;
    }
    *u = x, *v = y;
}

namespace {

bool solvePoles(kernel::BSplineSurfaceSpec& b, const std::vector<Eigen::Vector2d>& uv, const std::vector<Point3>& X, bool ring,
                bool angular, bool creased = false, const std::vector<int>& kinks = {}, bool ball = false) {
    const int nu = b.nu, nv = b.nv;
    const int cols = ring ? nu - 2 : creased ? nu - 1 : nu;
    std::vector<std::vector<std::pair<int, double>>> cmap(static_cast<size_t>(nu));
    for (int i = 0; i < nu; ++i) {
        if (creased) cmap[size_t(i)] = {{i == nu - 1 ? 0 : i, 1.0}};
        else if (!ring) cmap[size_t(i)] = {{i, 1.0}};
        else if (i == 0 || i == nu - 1) cmap[size_t(i)] = {{0, 0.5}, {nu - 3, 0.5}};
        else cmap[size_t(i)] = {{i - 1, 1.0}};
    }
    const int rows = ball ? nv - 4 : nv;
    const int N = cols * rows + (ball ? 6 : 0);
    std::vector<double> gu(static_cast<size_t>(nu), 0.0);
    for (int i = 0; i < nu; ++i) {
        for (int k = 1; k <= DEG; ++k) gu[size_t(i)] += b.Uu[size_t(i + k)];
        gu[size_t(i)] /= DEG;
    }
    std::vector<std::pair<int, double>> pm;
    auto poleMap = [&](int i, int j) -> const std::vector<std::pair<int, double>>& {
        pm.clear();
        const int base = cols * rows;
        if (ball && (j <= 1 || j >= nv - 2)) {
            const bool south = j <= 1;
            pm.emplace_back(base + (south ? 0 : 1), 1.0);
            if (j == 1 || j == nv - 2) {
                pm.emplace_back(base + (south ? 2 : 4), std::cos(gu[size_t(i)]));
                pm.emplace_back(base + (south ? 3 : 5), std::sin(gu[size_t(i)]));
            }
        } else {
            for (const auto& [col, cf] : cmap[size_t(i)]) pm.emplace_back(col * rows + (ball ? j - 2 : j), cf);
        }
        return pm;
    };
    std::vector<Eigen::Triplet<double>> trip;
    Eigen::MatrixXd B = Eigen::MatrixXd::Zero(N, 3);
    std::vector<std::pair<int, double>> row;
    auto addRow = [&](double weight, const Point3* rhs) {
        std::sort(row.begin(), row.end());
        size_t k = 0;
        for (size_t i = 0; i < row.size(); ++i) {
            if (k > 0 && row[k - 1].first == row[i].first) row[k - 1].second += row[i].second;
            else row[k++] = row[i];
        }
        row.resize(k);
        for (const auto& [i, wi] : row) {
            for (const auto& [j, wj] : row) trip.emplace_back(i, j, weight * wi * wj);
            if (rhs) B.row(i) += weight * wi * rhs->transpose();
        }
    };
    for (size_t q = 0; q < X.size(); ++q) {
        const Basis bu = basisAt(b.Uu, nu, DEG, uv[q].x()), bv = basisAt(b.Uv, nv, DEG, uv[q].y());
        row.clear();
        for (int a = 0; a <= DEG; ++a)
            for (int bb = 0; bb <= DEG; ++bb)
                for (const auto& [k, cf] : poleMap(bu.k - DEG + a, bv.k - DEG + bb)) row.emplace_back(k, cf * bu.d[0][a] * bv.d[0][bb]);
        addRow(1.0, &X[q]);
    }
    const double lam = (angular ? MESHFIT_SPLINE_RING_SMOOTH : MESHFIT_SPLINE_SMOOTH) * double(X.size());
    const double cf3[3] = {1, -2, 1};
    for (int j = 0; j < nv; ++j) {
        if (ball && (j <= 1 || j >= nv - 2)) continue;
        for (int i = 1; i + 1 < nu; ++i) {
            if (std::find(kinks.begin(), kinks.end(), i) != kinks.end()) continue;
            row.clear();
            for (int a = 0; a < 3; ++a)
                for (const auto& [k, cf] : poleMap(i - 1 + a, j)) row.emplace_back(k, cf3[a] * cf);
            addRow(lam, nullptr);
        }
    }
    const double lamV = creased || (ring && !ball) ? MESHFIT_SPLINE_SMOOTH * double(X.size()) : lam;
    for (int i = 0; i < nu; ++i) {
        if ((ring && (i == 0 || i == nu - 1)) || (creased && i == nu - 1)) continue;
        for (int j = 1; j + 1 < nv; ++j) {
            row.clear();
            for (int a = 0; a < 3; ++a)
                for (const auto& [k, cf] : poleMap(i, j - 1 + a)) row.emplace_back(k, cf3[a] * cf);
            addRow(lamV, nullptr);
        }
    }
    Eigen::SparseMatrix<double> A(N, N);
    A.setFromTriplets(trip.begin(), trip.end());
    Eigen::SimplicialLDLT<Eigen::SparseMatrix<double>> solver(A);
    if (solver.info() != Eigen::Success) return false;
    const Eigen::MatrixXd P = solver.solve(B);
    if (solver.info() != Eigen::Success || !P.allFinite()) return false;
    b.P.clear();
    for (int i = 0; i < nu; ++i)
        for (int j = 0; j < nv; ++j) {
            Eigen::RowVector3d x = Eigen::RowVector3d::Zero();
            for (const auto& [k, cf] : poleMap(i, j)) x += cf * P.row(k);
            b.P.emplace_back(x.x(), x.y(), x.z());
        }
    return true;
}

std::optional<SurfaceSpec> fitPoles(const FitContext& c, const std::vector<int>& tris, const std::vector<int>& verts,
                                    const std::vector<Eigen::Vector2d>& uv, const Point3& o, const Vec3& n, double ua, double ub,
                                    double va, double vb, bool ring, bool angular, bool ball = false) {
    const Topo& t = *c.topo;
    const Mesh& m = *t.mesh;
    std::vector<Point3> X;
    for (int v : verts) X.push_back(m.vertices[size_t(v)]);
    for (int np : SPLINE_POLES) {
        if (ring && np < SPLINE_RING_MIN_POLES) continue;
        kernel::BSplineSurfaceSpec b;
        b.pu = b.pv = DEG;
        b.nu = b.nv = np;
        b.Uu = uniformKnots(np, ua, ub);
        b.Uv = uniformKnots(np, va, vb);
        if (!solvePoles(b, uv, X, ring, angular, false, {}, ball)) continue;
        SurfaceSpec s;
        s.kind = Kind::Other;
        s.point = o;
        s.dir = n;
        s.spline = b;
        bool ok = true;
        for (const Point3& x : X) ok = ok && std::abs(signedDistance(s, x)) <= c.eps;
        for (int i : tris) ok = ok && std::abs(signedDistance(s, t.centroid[size_t(i)])) <= c.sagitta;
        if (ok) return s;
    }
    return std::nullopt;
}

bool ringAxis(const FitContext& c, const std::vector<int>& tris, const std::vector<int>& verts, Vec3& d, Point3& o) {
    const Topo& t = *c.topo;
    const Mesh& m = *t.mesh;
    Eigen::Matrix3d S = Eigen::Matrix3d::Zero();
    for (int i : tris) S += t.area[size_t(i)] * t.normal[size_t(i)] * t.normal[size_t(i)].transpose();
    const Eigen::SelfAdjointEigenSolver<Eigen::Matrix3d> es(S);
    if (es.info() != Eigen::Success) return false;
    d = es.eigenvectors().col(0).normalized();
    if (d.x() + d.y() + d.z() < 0 || (d.x() + d.y() + d.z() == 0 && d.z() < 0)) d = -d;
    o = Point3::Zero();
    for (int v : verts) o += m.vertices[size_t(v)];
    o /= double(verts.size());
    int side = 0;
    for (int i : tris) {
        Vec3 r = t.centroid[size_t(i)] - o;
        r -= r.dot(d) * d;
        if (!(r.norm() > 0)) return false;
        const double s = t.normal[size_t(i)].dot(r.normalized());
        const int sg = s >= MESHFIT_SPLINE_MIN_COS ? 1 : s <= -MESHFIT_SPLINE_MIN_COS ? -1 : 0;
        if (sg == 0 || (side != 0 && sg != side)) return false;
        side = sg;
    }
    return true;
}

double angleAbout(const Vec3& e1, const Vec3& e2, const Vec3& w) {
    const double a = std::atan2(w.dot(e2), w.dot(e1));
    return a < 0 ? a + TWO_PI : a;
}

std::optional<SurfaceSpec> fitSplineRing(const FitContext& c, const std::vector<int>& tris, const std::vector<int>& verts) {
    const Topo& t = *c.topo;
    const Mesh& m = *t.mesh;
    Vec3 d;
    Point3 o;
    if (!ringAxis(c, tris, verts, d, o)) return std::nullopt;
    Vec3 e1, e2;
    ringFrame(d, e1, e2);
    std::vector<Eigen::Vector2d> uv;
    std::vector<double> ang;
    double va = std::numeric_limits<double>::infinity(), vb = -va;
    for (int v : verts) {
        const Vec3 w = m.vertices[size_t(v)] - o;
        double a = std::atan2(w.dot(e2), w.dot(e1));
        if (a < 0) a += TWO_PI;
        uv.emplace_back(a, w.dot(d));
        ang.push_back(a);
        va = std::min(va, uv.back().y()), vb = std::max(vb, uv.back().y());
    }
    std::sort(ang.begin(), ang.end());
    double gap = ang.front() + TWO_PI - ang.back();
    for (size_t i = 1; i < ang.size(); ++i) gap = std::max(gap, ang[i] - ang[i - 1]);
    if (!(vb > va)) return std::nullopt;
    const double mg = MESHFIT_SPLINE_MARGIN * (vb - va);
    if (gap <= MESHFIT_SPLINE_RING_GAP) return fitPoles(c, tris, verts, uv, o, d, 0, TWO_PI, va - mg, vb + mg, true, true);
    double start = ang.front();
    if (ang.front() + TWO_PI - ang.back() < gap)
        for (size_t i = 1; i < ang.size(); ++i)
            if (ang[i] - ang[i - 1] == gap) start = ang[i];
    for (auto& q : uv) q.x() = q.x() >= start ? q.x() - start : q.x() + TWO_PI - start;
    const double ext = TWO_PI - gap, mu = MESHFIT_SPLINE_MARGIN * ext;
    return fitPoles(c, tris, verts, uv, o, d, -mu, ext + mu, va - mg, vb + mg, false, true);
}

}

bool splineRing(const kernel::BSplineSurfaceSpec& s) {
    if (s.nu < 2 || s.P.size() != size_t(s.nu) * size_t(s.nv)) return false;
    for (int j = 0; j < s.nv; ++j)
        if (s.P[size_t(j)] != s.P[size_t(s.nu - 1) * size_t(s.nv) + size_t(j)]) return false;
    return true;
}

bool splineBall(const kernel::BSplineSurfaceSpec& s) {
    if (s.nv < 2 || !splineRing(s)) return false;
    for (int i = 1; i < s.nu; ++i)
        for (int j : {0, s.nv - 1})
            if (s.P[size_t(i) * size_t(s.nv) + size_t(j)] != s.P[size_t(j)]) return false;
    return true;
}

std::optional<SurfaceSpec> fitSplineBall(const FitContext& c, const std::vector<int>& tris) {
    const Topo& t = *c.topo;
    const Mesh& m = *t.mesh;
    if (tris.size() < MESHFIT_SPLINE_MIN_TRIANGLES) return std::nullopt;
    const std::vector<int> verts = regionVertices(t, tris);
    Point3 ref = Point3::Zero();
    for (int v : verts) ref += m.vertices[size_t(v)];
    ref /= double(verts.size());
    Point3 o = Point3::Zero();
    double vol = 0;
    for (int i : tris) {
        const auto& tr = m.triangles[size_t(i)];
        const Vec3 a = m.vertices[tr[0]] - ref, b = m.vertices[tr[1]] - ref, cc = m.vertices[tr[2]] - ref;
        const double dv = a.dot(b.cross(cc)) / 6;
        vol += dv;
        o += dv * (a + b + cc) / 4;
    }
    if (!(std::abs(vol) > 0)) return std::nullopt;
    o = ref + o / vol;
    Eigen::Matrix3d S = Eigen::Matrix3d::Zero();
    for (int i : tris) {
        const Vec3 r = t.centroid[size_t(i)] - o;
        S += t.area[size_t(i)] * r * r.transpose();
    }
    const Eigen::SelfAdjointEigenSolver<Eigen::Matrix3d> es(S);
    if (es.info() != Eigen::Success) return std::nullopt;
    Vec3 d = es.eigenvectors().col(2).normalized();
    if (d.x() + d.y() + d.z() < 0 || (d.x() + d.y() + d.z() == 0 && d.z() < 0)) d = -d;
    int side = 0;
    for (int i : tris) {
        const Vec3 r = t.centroid[size_t(i)] - o;
        if (!(r.norm() > 0)) return std::nullopt;
        const double s = t.normal[size_t(i)].dot(r.normalized());
        const int sg = s >= MESHFIT_SPLINE_MIN_COS ? 1 : s <= -MESHFIT_SPLINE_MIN_COS ? -1 : 0;
        if (sg == 0 || (side != 0 && sg != side)) return std::nullopt;
        side = sg;
    }
    Vec3 e1, e2;
    ringFrame(d, e1, e2);
    std::vector<Eigen::Vector2d> uv;
    for (int v : verts) {
        const Vec3 w = m.vertices[size_t(v)] - o;
        uv.emplace_back(angleAbout(e1, e2, w), std::atan2((w - w.dot(d) * d).norm(), w.dot(d)));
    }
    return fitPoles(c, tris, verts, uv, o, d, 0, TWO_PI, 0, PI, true, true, true);
}

std::optional<SurfaceSpec> fitSplinePatch(const FitContext& c, const std::vector<int>& tris) {
    const Topo& t = *c.topo;
    const Mesh& m = *t.mesh;
    if (tris.size() < MESHFIT_SPLINE_MIN_TRIANGLES) return std::nullopt;
    const std::vector<int> verts = regionVertices(t, tris);
    Vec3 n = Vec3::Zero();
    for (int i : tris) n += t.area[size_t(i)] * t.normal[size_t(i)];
    bool height = n.norm() > 0;
    if (height) n.normalize();
    for (int i : tris) height = height && t.normal[size_t(i)].dot(n) >= MESHFIT_SPLINE_MIN_COS;
    if (!height) return fitSplineRing(c, tris, verts);
    Point3 o = Point3::Zero();
    for (int v : verts) o += m.vertices[size_t(v)];
    o /= double(verts.size());
    Vec3 e1, e2;
    frame(n, e1, e2);
    std::vector<Eigen::Vector2d> uv;
    double ua = std::numeric_limits<double>::infinity(), ub = -ua, va = ua, vb = -ua;
    for (int v : verts) {
        const Vec3 w = m.vertices[size_t(v)] - o;
        uv.emplace_back(w.dot(e1), w.dot(e2));
        ua = std::min(ua, uv.back().x()), ub = std::max(ub, uv.back().x());
        va = std::min(va, uv.back().y()), vb = std::max(vb, uv.back().y());
    }
    const double ext = std::max(ub - ua, vb - va), mg = MESHFIT_SPLINE_MARGIN * ext;
    if (!(ext > 0)) return std::nullopt;
    if (auto f = fitPoles(c, tris, verts, uv, o, n, ua - mg, ub + mg, va - mg, vb + mg, false, false)) return f;
    return fitSplineRing(c, tris, verts);
}

std::optional<std::vector<SplinePiece>> fitCreasedRing(const FitContext& c, const std::vector<int>& tris) {
    const Topo& t = *c.topo;
    const Mesh& m = *t.mesh;
    if (tris.size() < MESHFIT_SPLINE_MIN_TRIANGLES) return std::nullopt;
    const std::vector<int> verts = regionVertices(t, tris);
    Vec3 d;
    Point3 o;
    if (!ringAxis(c, tris, verts, d, o)) return std::nullopt;
    const std::set<int> in(tris.begin(), tris.end());
    std::map<uint32_t, uint32_t> next;
    for (int i : tris)
        for (int k = 0; k < 3; ++k) {
            const int nb = t.nbr[size_t(i)][size_t(k)];
            if (nb >= 0 && in.count(nb)) continue;
            next[m.triangles[size_t(i)][size_t(k)]] = m.triangles[size_t(i)][size_t((k + 1) % 3)];
        }
    std::map<uint32_t, uint32_t> prev;
    for (const auto& [x, y] : next) prev[y] = x;
    std::map<uint32_t, int> loopOf;
    std::vector<Point3> loopCenter;
    for (const auto& [v0, w0] : next) {
        if (loopOf.count(v0)) continue;
        const int id = int(loopCenter.size());
        Point3 cs = Point3::Zero();
        double len = 0;
        for (uint32_t v = v0; !loopOf.count(v);) {
            loopOf[v] = id;
            const auto it = next.find(v);
            if (it == next.end()) return std::nullopt;
            const double l = (m.vertices[it->second] - m.vertices[v]).norm();
            cs += l * 0.5 * (m.vertices[v] + m.vertices[it->second]);
            len += l;
            v = it->second;
        }
        if (!(len > 0)) return std::nullopt;
        loopCenter.push_back(cs / len);
    }
    if (loopCenter.size() != 2) return std::nullopt;
    {
        Vec3 a = loopCenter[1] - loopCenter[0];
        if (!(a.norm() > 0)) return std::nullopt;
        a.normalize();
        if (std::abs(a.dot(d)) < std::cos(MESHFIT_MAX_FACET_ANGLE)) return std::nullopt;
        d = a.dot(d) > 0 ? a : Vec3(-a);
        o = 0.5 * (loopCenter[0] + loopCenter[1]);
    }
    Vec3 e1, e2;
    ringFrame(d, e1, e2);
    auto angleOf = [&](const Point3& x) { return angleAbout(e1, e2, x - o); };
    auto height = [&](const Point3& x) { return (x - o).dot(d); };
    {
        std::vector<double> sorted;
        for (int v : verts) sorted.push_back(angleOf(m.vertices[size_t(v)]));
        std::sort(sorted.begin(), sorted.end());
        double gap = sorted.front() + TWO_PI - sorted.back();
        for (size_t i = 1; i < sorted.size(); ++i) gap = std::max(gap, sorted[i] - sorted[i - 1]);
        if (gap > MESHFIT_SPLINE_RING_GAP) return std::nullopt;
    }
    auto turn = [&](uint32_t v) {
        const Vec3 a = m.vertices[v] - m.vertices[prev[v]], b = m.vertices[next[v]] - m.vertices[v];
        if (!(a.norm() > 0 && b.norm() > 0)) return 0.0;
        return std::acos(std::clamp(a.normalized().dot(b.normalized()), -1.0, 1.0));
    };
    std::map<uint32_t, std::vector<std::array<int, 3>>> inner;
    for (int i : tris)
        for (int k = 0; k < 3; ++k) {
            const int nb = t.nbr[size_t(i)][size_t(k)];
            if (nb < 0 || !in.count(nb) || nb < i) continue;
            const uint32_t a = m.triangles[size_t(i)][size_t(k)], b = m.triangles[size_t(i)][size_t((k + 1) % 3)];
            inner[a].push_back({int(b), i, nb});
            inner[b].push_back({int(a), i, nb});
        }
    struct Crease {
        std::vector<std::pair<double, double>> path;
        double angle0 = 0;
    };
    std::vector<Crease> creases;
    const int lower = height(loopCenter[0]) < height(loopCenter[1]) ? 0 : 1;
    for (const auto& [v0, w0] : next) {
        if (loopOf[v0] != lower || turn(v0) < MESHFIT_SPLINE_CREASE_TURN) continue;
        Crease cr;
        uint32_t v = v0;
        cr.path.emplace_back(height(m.vertices[v]), angleOf(m.vertices[v]));
        bool reached = false;
        for (size_t step = 0; step < verts.size(); ++step) {
            int best = -1;
            double bestDot = 2;
            for (const auto& [w, ta, tb] : inner[v]) {
                if (!(height(m.vertices[size_t(w)]) > height(m.vertices[v]))) continue;
                const double dt = t.normal[size_t(ta)].dot(t.normal[size_t(tb)]);
                if (dt < bestDot || (dt == bestDot && w < best)) bestDot = dt, best = w;
            }
            if (best < 0) {
                uint32_t up = v;
                for (int i : tris)
                    for (uint32_t x : m.triangles[size_t(i)])
                        if (x == v)
                            for (uint32_t y : m.triangles[size_t(i)])
                                if (loopOf.count(y) && loopOf[y] != lower && (up == v || y < up)) up = y;
                if (up != v) cr.path.emplace_back(height(m.vertices[up]), angleOf(m.vertices[up]));
                reached = up != v || (loopOf.count(v) && loopOf[v] != lower);
                break;
            }
            v = uint32_t(best);
            cr.path.emplace_back(height(m.vertices[v]), angleOf(m.vertices[v]));
            if (loopOf.count(v) && loopOf[v] != lower) {
                reached = true;
                break;
            }
        }
        if (!reached) return std::nullopt;
        for (size_t q = 1; q < cr.path.size(); ++q) {
            double& a = cr.path[q].second;
            while (a - cr.path[q - 1].second > PI) a -= TWO_PI;
            while (a - cr.path[q - 1].second < -PI) a += TWO_PI;
        }
        cr.angle0 = cr.path.front().second;
        creases.push_back(std::move(cr));
    }
    if (creases.size() < 2) return std::nullopt;
    std::sort(creases.begin(), creases.end(), [](const Crease& a, const Crease& b) { return a.angle0 < b.angle0; });
    const size_t ms = creases.size();
    auto creaseAt = [&](size_t s, double h) {
        const auto& p = creases[s].path;
        if (h <= p.front().first) return p.front().second;
        for (size_t q = 1; q < p.size(); ++q)
            if (h <= p[q].first) {
                const double w = (h - p[q - 1].first) / (p[q].first - p[q - 1].first);
                return p[q - 1].second + w * (p[q].second - p[q - 1].second);
            }
        return p.back().second;
    };
    std::vector<double> K;
    for (const auto& cr : creases) K.push_back(cr.angle0 - creases.front().angle0);
    auto toU = [&](const Point3& x, size_t* sector) {
        const double h = height(x);
        const double a0 = creaseAt(0, h);
        double a = angleOf(x) - a0;
        a = std::fmod(a, TWO_PI);
        if (a < 0) a += TWO_PI;
        for (size_t s = 0; s < ms; ++s) {
            const double lo = s == 0 ? 0.0 : creaseAt(s, h) - a0, hi = s + 1 < ms ? creaseAt(s + 1, h) - a0 : TWO_PI;
            double l = std::fmod(lo, TWO_PI), r = s + 1 < ms ? std::fmod(hi, TWO_PI) : TWO_PI;
            if (l < 0) l += TWO_PI;
            if (r < 0) r += TWO_PI;
            if (s + 1 == ms || a < r + MESHFIT_SPLINE_CREASE_SNAP) {
                if (sector) *sector = s;
                const double kb = s + 1 < ms ? K[s + 1] : TWO_PI;
                if (std::abs(a - l) <= MESHFIT_SPLINE_CREASE_SNAP) return K[s];
                if (std::abs(a - r) <= MESHFIT_SPLINE_CREASE_SNAP) return kb;
                if (!(r > l)) return K[s];
                return K[s] + (kb - K[s]) * std::clamp((a - l) / (r - l), 0.0, 1.0);
            }
        }
        if (sector) *sector = ms - 1;
        return TWO_PI;
    };
    std::vector<Eigen::Vector2d> uv;
    std::vector<Point3> X;
    double va = std::numeric_limits<double>::infinity(), vb = -va;
    for (int v : verts) {
        const Point3& x = m.vertices[size_t(v)];
        double u = toU(x, nullptr);
        if (u >= TWO_PI - MESHFIT_SPLINE_CREASE_SNAP) u = 0;
        uv.emplace_back(u, height(x));
        X.push_back(x);
        va = std::min(va, uv.back().y()), vb = std::max(vb, uv.back().y());
    }
    if (!(vb > va)) return std::nullopt;
    const double mg = MESHFIT_SPLINE_MARGIN * (vb - va);
    std::vector<std::vector<int>> sectorTris(ms);
    for (int i : tris) {
        size_t sct = 0;
        toU(t.centroid[size_t(i)], &sct);
        sectorTris[sct].push_back(i);
    }
    for (const auto& st : sectorTris)
        if (st.empty()) return std::nullopt;
    for (int np : SPLINE_POLES) {
        if (np < SPLINE_RING_MIN_POLES) continue;
        std::vector<double> U(DEG + 1, 0.0);
        std::vector<size_t> first(ms + 1, 0);
        first[0] = 1;
        for (size_t s = 0; s < ms; ++s) {
            const double ka = K[s], kb = s + 1 < ms ? K[s + 1] : TWO_PI;
            const int spans = std::max(1, int(std::lround(double(np - DEG) * (kb - ka) / TWO_PI)));
            for (int j = 1; j < spans; ++j) U.push_back(ka + (kb - ka) * j / spans);
            if (s + 1 < ms) {
                first[s + 1] = U.size();
                for (int j = 0; j < DEG; ++j) U.push_back(kb);
            }
        }
        for (int j = 0; j <= DEG; ++j) U.push_back(TWO_PI);
        const int nu = int(U.size()) - DEG - 1;
        first[ms] = size_t(nu);
        std::vector<int> kinks;
        for (size_t s = 1; s < ms; ++s) kinks.push_back(int(first[s]) - 1);
        kernel::BSplineSurfaceSpec b;
        b.pu = b.pv = DEG;
        b.nu = nu;
        b.nv = np;
        b.Uu = U;
        b.Uv = uniformKnots(np, va - mg, vb + mg);
        if (!solvePoles(b, uv, X, false, true, true, kinks)) continue;
        std::vector<SplinePiece> out;
        bool ok = true;
        for (size_t s = 0; s < ms && ok; ++s) {
            const int ca = int(first[s]) - 1, cb = int(first[s + 1]) - 1;
            const double ka = K[s], kb = s + 1 < ms ? K[s + 1] : TWO_PI;
            kernel::BSplineSurfaceSpec p;
            p.pu = p.pv = DEG;
            p.nu = cb - ca + 1;
            p.nv = b.nv;
            p.Uv = b.Uv;
            p.Uu.assign(DEG + 1, ka);
            for (size_t k = first[s] + DEG; k < first[s + 1]; ++k)
                if (U[k] > ka && U[k] < kb) p.Uu.push_back(U[k]);
            for (int j = 0; j <= DEG; ++j) p.Uu.push_back(kb);
            if (int(p.Uu.size()) != p.nu + DEG + 1) {
                ok = false;
                break;
            }
            for (int i = ca; i <= cb; ++i)
                for (int j = 0; j < b.nv; ++j) p.P.push_back(b.P[size_t(i) * size_t(b.nv) + size_t(j)]);
            SplinePiece pc;
            pc.surface.kind = Kind::Other;
            pc.surface.point = o;
            pc.surface.dir = d;
            pc.surface.spline = std::move(p);
            pc.tris = sectorTris[s];
            for (int v : regionVertices(t, pc.tris)) ok = ok && std::abs(signedDistance(pc.surface, m.vertices[size_t(v)])) <= c.eps;
            for (int i : pc.tris) ok = ok && std::abs(signedDistance(pc.surface, t.centroid[size_t(i)])) <= c.sagitta;
            out.push_back(std::move(pc));
        }
        if (ok) return out;
    }
    return std::nullopt;
}

}
