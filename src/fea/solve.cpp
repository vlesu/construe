// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "fea/fea_internal.h"

#include <Eigen/Eigenvalues>
#include <Eigen/IterativeLinearSolvers>
#include <Eigen/OrderingMethods>
#include <Eigen/SparseCholesky>
#include <Eigen/SparseCore>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>
#include <set>
#include <thread>
#include <unordered_map>

namespace construe::fea {

namespace {

using detail::TET_EDGE;
using SpMat = Eigen::SparseMatrix<double, Eigen::ColMajor, int>;

struct Index {
    std::vector<int> offset;
    int nodes = 0;
};

std::vector<std::vector<int>> trianglesByFace(const femesh::TetMesh& m) {
    int nf = 0;
    for (const auto& b : m.boundary) nf = std::max(nf, b.face + 1);
    std::vector<std::vector<int>> out(static_cast<size_t>(nf));
    for (size_t t = 0; t < m.boundary.size(); ++t)
        if (m.boundary[t].face >= 0) out[size_t(m.boundary[t].face)].push_back(int(t));
    return out;
}

struct FaceTri {
    int part = 0, tri = 0;
};

struct Selection {
    std::vector<FaceTri> tris;
    std::vector<int> nodes;
};

Selection select(const Model& m, const Index& ix, const std::vector<std::vector<std::vector<int>>>& byFace,
                 const std::vector<Where>& where) {
    Selection s;
    std::set<int> nodes;
    std::set<std::pair<int, int>> seen;
    for (const auto& w : where) {
        if (w.part < 0 || w.part >= int(m.parts.size())) continue;
        const auto& mesh = m.parts[size_t(w.part)].mesh;
        for (int f : w.faces) {
            if (f < 0 || f >= int(byFace[size_t(w.part)].size())) continue;
            for (int t : byFace[size_t(w.part)][size_t(f)]) {
                if (!seen.insert({w.part, t}).second) continue;
                s.tris.push_back({w.part, t});
                for (int n : mesh.boundary[size_t(t)].nodes) nodes.insert(ix.offset[size_t(w.part)] + n);
            }
        }
        for (int n : w.nodes)
            if (n >= 0 && n < int(mesh.nodes.size())) nodes.insert(ix.offset[size_t(w.part)] + n);
    }
    s.nodes.assign(nodes.begin(), nodes.end());
    return s;
}

struct SurfacePoint {
    Point3 x;
    double dA = 0;
    Vec3 n;
    double N[6];
};

std::array<SurfacePoint, 6> surfacePoints(const femesh::TetMesh& mesh, int tri) {
    std::array<SurfacePoint, 6> out{};
    const auto& b = mesh.boundary[size_t(tri)];
    for (int g = 0; g < 6; ++g) {
        double N[6], dN[6][2];
        detail::triShape(detail::TRI6[g].l1, detail::TRI6[g].l2, N, dN);
        Point3 x = Point3::Zero();
        Vec3 xs = Vec3::Zero(), xt = Vec3::Zero();
        for (int a = 0; a < 6; ++a) {
            const Point3& p = mesh.nodes[size_t(b.nodes[size_t(a)])];
            x += p * N[a], xs += p * dN[a][0], xt += p * dN[a][1];
        }
        const Vec3 n = xs.cross(xt);
        auto& sp = out[size_t(g)];
        sp.x = x;
        sp.dA = n.norm() * detail::TRI6[g].w / 2;
        sp.n = n.norm() > 0 ? Vec3(n.normalized()) : Vec3::Zero();
        std::copy(N, N + 6, sp.N);
    }
    return out;
}

void addDirection(std::vector<Vec3>& dirs, Vec3 d) {
    if (dirs.size() >= 3 || !(d.norm() > 0)) return;
    d.normalize();
    for (const Vec3& e : dirs) d -= e * e.dot(d);
    if (d.norm() <= detail::FEA_DIR_TOL) return;
    dirs.push_back(d.normalized());
}

std::vector<Vec3> freeDirections(const std::vector<Vec3>& dirs) {
    std::vector<Vec3> all = dirs;
    for (const Vec3& e : {Vec3(1, 0, 0), Vec3(0, 1, 0), Vec3(0, 0, 1)}) addDirection(all, e);
    return std::vector<Vec3>(all.begin() + long(dirs.size()), all.end());
}

struct Relation {
    int slave = 0;
    std::array<int, 6> master{};
    std::array<double, 6> weight{};
};

struct Groups {
    std::vector<int> parent;
    int find(int a) {
        while (parent[size_t(a)] != a) a = parent[size_t(a)] = parent[size_t(parent[size_t(a)])];
        return a;
    }
    void join(int a, int b) {
        a = find(a), b = find(b);
        if (a != b) parent[size_t(std::max(a, b))] = std::min(a, b);
    }
};

void closestOnTriangle(const Point3& p, const Point3& a, const Point3& b, const Point3& c, double& u, double& v) {
    const Vec3 ab = b - a, ac = c - a, ap = p - a;
    const double d00 = ab.dot(ab), d01 = ab.dot(ac), d11 = ac.dot(ac), d20 = ap.dot(ab), d21 = ap.dot(ac);
    const double den = d00 * d11 - d01 * d01;
    u = v = 0;
    if (!(den > 0)) return;
    u = (d11 * d20 - d01 * d21) / den, v = (d00 * d21 - d01 * d20) / den;
    if (u >= 0 && v >= 0 && u + v <= 1) return;
    auto onSeg = [&](const Point3& x, const Point3& y, double& t) {
        const Vec3 d = y - x;
        t = d.squaredNorm() > 0 ? std::clamp((p - x).dot(d) / d.squaredNorm(), 0.0, 1.0) : 0.0;
        return (x + d * t - p).squaredNorm();
    };
    double t0, t1, t2;
    const double e0 = onSeg(a, b, t0), e1 = onSeg(b, c, t1), e2 = onSeg(c, a, t2);
    if (e0 <= e1 && e0 <= e2) u = t0, v = 0;
    else if (e1 <= e2) u = 1 - t1, v = t1;
    else u = 0, v = 1 - t2;
}

double meanEdge(const Model& m, const Selection& s) {
    double sum = 0;
    int n = 0;
    for (const auto& ft : s.tris) {
        const auto& mesh = m.parts[size_t(ft.part)].mesh;
        const auto& b = mesh.boundary[size_t(ft.tri)];
        for (int e = 0; e < 3; ++e) sum += (mesh.nodes[size_t(b.nodes[size_t(e)])] - mesh.nodes[size_t(b.nodes[size_t((e + 1) % 3)])]).norm(), ++n;
    }
    return n ? sum / n : 0;
}

void report(const Options& o, Stage s, double share) {
    if (o.progress) o.progress(s, std::clamp(share, 0.0, 1.0));
}

}

int solverVersion() { return detail::FEA_SOLVER_VERSION; }
int convergenceSteps() { return detail::FEA_CONVERGENCE_STEPS; }
double convergenceRatio() { return detail::FEA_CONVERGENCE_RATIO; }
double convergenceTolerance() { return detail::FEA_CONVERGENCE_TOL; }
double contactTolerance() { return detail::FEA_CONTACT_TOL; }
double standardGravity() { return detail::FEA_G0; }
double deformScale() { return detail::FEA_DEFORM_SCALE; }

Result<Solution> solve(const Model& model, const Options& options, const Cancel* cancel) {
    const int np = int(model.parts.size());
    if (np == 0) return Error("FEA_INVALID_PARAMS").with("name", std::string("parts"));
    for (int p = 0; p < np; ++p) {
        const auto& part = model.parts[size_t(p)];
        if (part.mesh.tets.empty()) return Error("FEA_INVALID_PARAMS").with("name", std::string("mesh")).with("part", double(p));
        const auto& mt = part.material;
        if (!(mt.youngModulus > 0) || !std::isfinite(mt.youngModulus) || !(mt.poisson >= 0) || !(mt.poisson < 0.5))
            return Error("STUDY_NO_MATERIAL").with("part", double(p));
    }
    for (const auto& l : model.loads)
        if (l.kind == LoadKind::Gravity) {
            std::vector<int> parts;
            for (const auto& w : l.where) parts.push_back(w.part);
            if (parts.empty())
                for (int p = 0; p < np; ++p) parts.push_back(p);
            for (int p : parts)
                if (p >= 0 && p < np && !(model.parts[size_t(p)].material.density > 0)) return Error("STUDY_NO_DENSITY").with("part", double(p));
        }
    Index ix;
    for (const auto& part : model.parts) ix.offset.push_back(ix.nodes), ix.nodes += int(part.mesh.nodes.size());
    const int n = ix.nodes;
    std::vector<Point3> X(static_cast<size_t>(n));
    std::vector<int> partOf(static_cast<size_t>(n));
    for (int p = 0; p < np; ++p)
        for (size_t i = 0; i < model.parts[size_t(p)].mesh.nodes.size(); ++i)
            X[size_t(ix.offset[size_t(p)]) + i] = model.parts[size_t(p)].mesh.nodes[i], partOf[size_t(ix.offset[size_t(p)]) + i] = p;
    std::vector<std::vector<std::vector<int>>> byFace;
    for (const auto& part : model.parts) byFace.push_back(trianglesByFace(part.mesh));

    std::vector<std::vector<Vec3>> dirs(static_cast<size_t>(n));
    std::vector<char> prescribed(static_cast<size_t>(n), 0);
    std::vector<Vec3> u0(static_cast<size_t>(n), Vec3::Zero());
    std::vector<Selection> fixtureSel;
    for (const auto& fx : model.fixtures) {
        fixtureSel.push_back(select(model, ix, byFace, fx.where));
        Vec3 axis = fx.axisDir.norm() > 0 ? Vec3(fx.axisDir.normalized()) : Vec3::Zero();
        if (fx.kind == FixtureKind::Pin && !(axis.norm() > 0)) return Error("FEA_INVALID_PARAMS").with("name", std::string("axis"));
        if (fx.kind == FixtureKind::Slider && !(fx.normal.norm() > 0)) return Error("FEA_INVALID_PARAMS").with("name", std::string("normal"));
        for (int g : fixtureSel.back().nodes) {
            auto& d = dirs[size_t(g)];
            switch (fx.kind) {
            case FixtureKind::Fixed:
                for (const Vec3& e : {Vec3(1, 0, 0), Vec3(0, 1, 0), Vec3(0, 0, 1)}) addDirection(d, e);
                break;
            case FixtureKind::Slider: addDirection(d, fx.normal); break;
            case FixtureKind::Pin: {
                Vec3 r = X[size_t(g)] - fx.axisPoint;
                r -= axis * axis.dot(r);
                if (r.norm() > 0) {
                    addDirection(d, r);
                    if (fx.rotation) addDirection(d, axis.cross(r));
                }
                if (fx.axial) addDirection(d, axis);
                break;
            }
            case FixtureKind::Directions:
                for (const Vec3& e : fx.dirs) addDirection(d, e);
                break;
            }
        }
    }
    for (const auto& pr : model.prescribed) {
        if (pr.part < 0 || pr.part >= np || pr.node < 0 || pr.node >= int(model.parts[size_t(pr.part)].mesh.nodes.size()))
            return Error("FEA_INVALID_PARAMS").with("name", std::string("prescribed"));
        const int g = ix.offset[size_t(pr.part)] + pr.node;
        prescribed[size_t(g)] = 1;
        u0[size_t(g)] = pr.value;
    }
    auto constrained = [&](int g) { return prescribed[size_t(g)] || !dirs[size_t(g)].empty(); };

    std::vector<int> regionBase(size_t(np) + 1, 0);
    for (int p = 0; p < np; ++p) {
        int nr = 0;
        for (int r : model.parts[size_t(p)].mesh.region) nr = std::max(nr, r + 1);
        regionBase[size_t(p) + 1] = regionBase[size_t(p)] + std::max(nr, 1);
    }
    std::vector<int> regionOf(static_cast<size_t>(n), -1);
    for (int p = 0; p < np; ++p) {
        const auto& mesh = model.parts[size_t(p)].mesh;
        for (size_t t = 0; t < mesh.tets.size(); ++t)
            for (int v : mesh.tets[t])
                regionOf[size_t(ix.offset[size_t(p)] + v)] = regionBase[size_t(p)] + (t < mesh.region.size() ? mesh.region[t] : 0);
    }
    Groups groups;
    groups.parent.resize(size_t(regionBase.back()));
    std::iota(groups.parent.begin(), groups.parent.end(), 0);

    std::vector<Warning> warnings;
    std::vector<Relation> relations;
    for (const auto& tie : model.ties) {
        Selection A = select(model, ix, byFace, tie.a), B = select(model, ix, byFace, tie.b);
        if (A.tris.empty() || B.tris.empty()) continue;
        const double ea = meanEdge(model, A), eb = meanEdge(model, B);
        const bool aSlave = ea <= eb;
        const Selection& S = aSlave ? A : B;
        const Selection& M = aSlave ? B : A;
        const double reach = tie.tolerance + detail::FEA_TIE_SEARCH * (aSlave ? eb : ea);
        Point3 lo = Point3::Constant(1e300), hi = Point3::Constant(-1e300);
        for (const auto& ft : M.tris)
            for (int k = 0; k < 3; ++k) {
                const Point3& q = model.parts[size_t(ft.part)].mesh.nodes[size_t(model.parts[size_t(ft.part)].mesh.boundary[size_t(ft.tri)].nodes[size_t(k)])];
                lo = lo.cwiseMin(q), hi = hi.cwiseMax(q);
            }
        const double cell = std::max({(hi - lo).maxCoeff() / 64, reach, 1e-9});
        std::map<std::array<int, 3>, std::vector<int>> grid;
        auto cellOf = [&](const Point3& q) {
            return std::array<int, 3>{int(std::floor((q.x() - lo.x()) / cell)), int(std::floor((q.y() - lo.y()) / cell)), int(std::floor((q.z() - lo.z()) / cell))};
        };
        for (size_t i = 0; i < M.tris.size(); ++i) {
            const auto& mesh = model.parts[size_t(M.tris[i].part)].mesh;
            const auto& b = mesh.boundary[size_t(M.tris[i].tri)];
            Point3 mn = Point3::Constant(1e300), mx = Point3::Constant(-1e300);
            for (int k = 0; k < 6; ++k) mn = mn.cwiseMin(mesh.nodes[size_t(b.nodes[size_t(k)])]), mx = mx.cwiseMax(mesh.nodes[size_t(b.nodes[size_t(k)])]);
            const auto c0 = cellOf(mn - Vec3::Constant(reach)), c1 = cellOf(mx + Vec3::Constant(reach));
            for (int z = c0[2]; z <= c1[2]; ++z)
                for (int y = c0[1]; y <= c1[1]; ++y)
                    for (int x = c0[0]; x <= c1[0]; ++x) grid[{x, y, z}].push_back(int(i));
        }
        int unmatched = 0;
        for (int g : S.nodes) {
            if (constrained(g)) continue;
            const auto it = grid.find(cellOf(X[size_t(g)]));
            double best = 1e300;
            Relation rel;
            rel.slave = g;
            if (it != grid.end())
                for (int i : it->second) {
                    const auto& ft = M.tris[size_t(i)];
                    const auto& mesh = model.parts[size_t(ft.part)].mesh;
                    const auto& b = mesh.boundary[size_t(ft.tri)];
                    double u, v;
                    const Point3 &a0 = mesh.nodes[size_t(b.nodes[0])], &a1 = mesh.nodes[size_t(b.nodes[1])], &a2 = mesh.nodes[size_t(b.nodes[2])];
                    closestOnTriangle(X[size_t(g)], a0, a1, a2, u, v);
                    double N[6], dN[6][2];
                    detail::triShape(u, v, N, dN);
                    Point3 q = Point3::Zero();
                    for (int k = 0; k < 6; ++k) q += mesh.nodes[size_t(b.nodes[size_t(k)])] * N[k];
                    const double d = (q - X[size_t(g)]).norm();
                    if (d <= reach && d < best) {
                        best = d;
                        for (int k = 0; k < 6; ++k) rel.master[size_t(k)] = ix.offset[size_t(ft.part)] + b.nodes[size_t(k)], rel.weight[size_t(k)] = N[k];
                    }
                }
            if (best > reach) {
                ++unmatched;
                continue;
            }
            relations.push_back(rel);
        }
        if (unmatched) warnings.push_back({"FEA_TIE_UNMATCHED", S.tris.front().part, double(unmatched)});
    }
    {
        std::vector<char> isMaster(static_cast<size_t>(n), 0), isSlave(size_t(n), 0);
        std::vector<Relation> kept;
        for (const auto& r : relations) {
            if (isSlave[size_t(r.slave)]) continue;
            isSlave[size_t(r.slave)] = 1;
            kept.push_back(r);
        }
        for (const auto& r : kept)
            for (int mnode : r.master) isMaster[size_t(mnode)] = 1;
        relations.clear();
        for (const auto& r : kept) {
            bool chained = isMaster[size_t(r.slave)];
            for (int mnode : r.master) chained = chained || (isSlave[size_t(mnode)] && mnode != r.slave);
            if (!chained) relations.push_back(r);
        }
    }
    std::vector<int> slaveOf(static_cast<size_t>(n), -1);
    for (size_t i = 0; i < relations.size(); ++i) {
        slaveOf[size_t(relations[i].slave)] = int(i);
        for (int mnode : relations[i].master)
            if (regionOf[size_t(mnode)] >= 0 && regionOf[size_t(relations[i].slave)] >= 0) groups.join(regionOf[size_t(mnode)], regionOf[size_t(relations[i].slave)]);
    }
    if (cancelled(cancel)) return Error("FEA_CANCELLED");

    {
        const int ng = regionBase.back();
        std::vector<Eigen::Matrix<double, 6, 6>> G(static_cast<size_t>(ng), Eigen::Matrix<double, 6, 6>::Zero());
        std::vector<Point3> lo(static_cast<size_t>(ng), Point3::Constant(1e300)), hi(size_t(ng), Point3::Constant(-1e300));
        std::vector<int> firstPart(static_cast<size_t>(ng), -1);
        for (int g = 0; g < n; ++g) {
            if (regionOf[size_t(g)] < 0) continue;
            const int r = groups.find(regionOf[size_t(g)]);
            lo[size_t(r)] = lo[size_t(r)].cwiseMin(X[size_t(g)]), hi[size_t(r)] = hi[size_t(r)].cwiseMax(X[size_t(g)]);
            if (firstPart[size_t(r)] < 0) firstPart[size_t(r)] = partOf[size_t(g)];
        }
        for (int g = 0; g < n; ++g) {
            if (regionOf[size_t(g)] < 0 || !constrained(g)) continue;
            const int r = groups.find(regionOf[size_t(g)]);
            const Point3 c = (lo[size_t(r)] + hi[size_t(r)]) / 2;
            const double L = std::max((hi[size_t(r)] - lo[size_t(r)]).norm(), 1e-9);
            const Vec3 rel = (X[size_t(g)] - c) / L;
            std::vector<Vec3> ds = dirs[size_t(g)];
            if (prescribed[size_t(g)]) ds = {Vec3(1, 0, 0), Vec3(0, 1, 0), Vec3(0, 0, 1)};
            for (const Vec3& d : ds) {
                Eigen::Matrix<double, 6, 1> row;
                for (int k = 0; k < 3; ++k) {
                    Vec3 e = Vec3::Zero();
                    e[k] = 1;
                    row(k) = d.dot(e);
                    row(3 + k) = d.dot(e.cross(rel));
                }
                G[size_t(r)] += row * row.transpose();
            }
        }
        static const char* names[6] = {"X", "Y", "Z", "RX", "RY", "RZ"};
        for (int r = 0; r < ng; ++r) {
            if (groups.find(r) != r || firstPart[size_t(r)] < 0) continue;
            Eigen::SelfAdjointEigenSolver<Eigen::Matrix<double, 6, 6>> es(G[size_t(r)]);
            const auto& ev = es.eigenvalues();
            const double top = std::max(ev.maxCoeff(), 0.0);
            std::set<int> free;
            for (int k = 0; k < 6; ++k)
                if (!(top > 0) || ev(k) < detail::FEA_RIGID_TOL * top) {
                    int arg = 0;
                    es.eigenvectors().col(k).cwiseAbs().maxCoeff(&arg);
                    free.insert(arg);
                }
            if (!free.empty()) {
                std::string motions;
                for (int k : free) motions += (motions.empty() ? "" : " ") + std::string(names[k]);
                return Error("FEA_UNCONSTRAINED").with("part", double(firstPart[size_t(r)])).with("motions", motions);
            }
        }
    }

    struct Entry {
        int col;
        Vec3 dir;
    };
    std::vector<std::vector<Entry>> rows(static_cast<size_t>(n));
    int nq = 0;
    for (int g = 0; g < n; ++g) {
        if (slaveOf[size_t(g)] >= 0 || prescribed[size_t(g)]) continue;
        for (const Vec3& f : freeDirections(dirs[size_t(g)])) rows[size_t(g)].push_back({nq++, f});
    }
    for (const auto& r : relations) {
        std::map<int, Vec3> acc;
        Vec3 base = Vec3::Zero();
        for (int k = 0; k < 6; ++k) {
            for (const auto& e : rows[size_t(r.master[size_t(k)])]) {
                auto it = acc.find(e.col);
                if (it == acc.end()) acc[e.col] = e.dir * r.weight[size_t(k)];
                else it->second += e.dir * r.weight[size_t(k)];
            }
            base += u0[size_t(r.master[size_t(k)])] * r.weight[size_t(k)];
        }
        for (const auto& [col, d] : acc) rows[size_t(r.slave)].push_back({col, d});
        u0[size_t(r.slave)] = base;
    }
    SpMat T(3 * n, nq);
    {
        std::vector<Eigen::Triplet<double>> trip;
        for (int g = 0; g < n; ++g)
            for (const auto& e : rows[size_t(g)])
                for (int c = 0; c < 3; ++c)
                    if (e.dir[c] != 0) trip.emplace_back(3 * g + c, e.col, e.dir[c]);
        T.setFromTriplets(trip.begin(), trip.end());
    }

    report(options, Stage::Assembly, 0);
    SpMat K(3 * n, 3 * n);
    {
        std::vector<std::vector<int>> nb(static_cast<size_t>(n));
        for (int p = 0; p < np; ++p)
            for (const auto& t : model.parts[size_t(p)].mesh.tets)
                for (int a : t)
                    for (int b : t) nb[size_t(ix.offset[size_t(p)] + a)].push_back(ix.offset[size_t(p)] + b);
        long nnz = 0;
        for (auto& v : nb) {
            std::sort(v.begin(), v.end());
            v.erase(std::unique(v.begin(), v.end()), v.end());
            nnz += long(v.size()) * 9;
        }
        K.resizeNonZeros(nnz);
        int* outer = K.outerIndexPtr();
        int* inner = K.innerIndexPtr();
        long at = 0;
        for (int g = 0; g < n; ++g)
            for (int c = 0; c < 3; ++c) {
                outer[3 * g + c] = int(at);
                for (int b : nb[size_t(g)])
                    for (int d = 0; d < 3; ++d) inner[at++] = 3 * b + d;
            }
        outer[3 * n] = int(at);
        std::fill(K.valuePtr(), K.valuePtr() + nnz, 0.0);
        auto addAt = [&](int row, int col, double v) {
            int* b = inner + outer[col];
            int* e = inner + outer[col + 1];
            int* it = std::lower_bound(b, e, row);
            K.valuePtr()[it - inner] += v;
        };
        long total = 0;
        for (const auto& part : model.parts) total += long(part.mesh.tets.size());
        const int threads = std::max(1, options.threads);
        constexpr int CHUNK = 2048;
        std::vector<Eigen::Matrix<double, 30, 30>> ke(CHUNK);
        std::vector<char> ok(CHUNK);
        long done = 0;
        for (int p = 0; p < np; ++p) {
            const auto& part = model.parts[size_t(p)];
            const auto& tets = part.mesh.tets;
            for (size_t c0 = 0; c0 < tets.size(); c0 += CHUNK) {
                if (cancelled(cancel)) return Error("FEA_CANCELLED");
                const size_t c1 = std::min(tets.size(), c0 + CHUNK);
                auto work = [&](int w) {
                    for (size_t t = c0 + size_t(w); t < c1; t += size_t(threads)) {
                        std::array<Point3, 10> x;
                        for (int a = 0; a < 10; ++a) x[size_t(a)] = part.mesh.nodes[size_t(tets[t][size_t(a)])];
                        ok[t - c0] = detail::tetStiffness(x, part.material.youngModulus, part.material.poisson, ke[t - c0]);
                    }
                };
                if (threads == 1) {
                    work(0);
                } else {
                    std::vector<std::thread> pool;
                    for (int w = 0; w < threads; ++w) pool.emplace_back(work, w);
                    for (auto& th : pool) th.join();
                }
                for (size_t t = c0; t < c1; ++t) {
                    if (!ok[t - c0]) return Error("FEA_INVALID_PARAMS").with("name", std::string("element")).with("part", double(p));
                    const auto& e = ke[t - c0];
                    for (int a = 0; a < 10; ++a)
                        for (int b = 0; b < 10; ++b) {
                            const int ga = ix.offset[size_t(p)] + tets[t][size_t(a)], gb = ix.offset[size_t(p)] + tets[t][size_t(b)];
                            for (int i = 0; i < 3; ++i)
                                for (int j = 0; j < 3; ++j) addAt(3 * ga + i, 3 * gb + j, e(3 * a + i, 3 * b + j));
                        }
                }
                done += long(c1 - c0);
                report(options, Stage::Assembly, double(done) / double(std::max(1L, total)));
            }
        }
    }

    Eigen::VectorXd f = Eigen::VectorXd::Zero(3 * n);
    double mass = 0;
    for (int p = 0; p < np; ++p) {
        const auto& part = model.parts[size_t(p)];
        for (const auto& t : part.mesh.tets)
            for (int g = 0; g < 4; ++g) {
                double L[4] = {detail::GB, detail::GB, detail::GB, detail::GB};
                L[g] = detail::GA;
                double N[10], dN[10][3];
                detail::tetShape(L[1], L[2], L[3], N, dN);
                Eigen::Matrix3d J = Eigen::Matrix3d::Zero();
                for (int a = 0; a < 10; ++a)
                    for (int c = 0; c < 3; ++c)
                        for (int k = 0; k < 3; ++k) J(c, k) += part.mesh.nodes[size_t(t[size_t(a)])][c] * dN[a][k];
                mass += part.material.density * 1e-9 * J.determinant() / 24;
            }
    }
    for (const auto& l : model.loads) {
        if (l.kind == LoadKind::Gravity) {
            std::vector<char> on(static_cast<size_t>(np), l.where.empty());
            for (const auto& w : l.where)
                if (w.part >= 0 && w.part < np) on[size_t(w.part)] = 1;
            for (int p = 0; p < np; ++p) {
                if (!on[size_t(p)]) continue;
                const auto& part = model.parts[size_t(p)];
                const Vec3 b = l.acceleration * (part.material.density * 1e-9);
                for (const auto& t : part.mesh.tets)
                    for (int g = 0; g < 4; ++g) {
                        double L[4] = {detail::GB, detail::GB, detail::GB, detail::GB};
                        L[g] = detail::GA;
                        double N[10], dN[10][3];
                        detail::tetShape(L[1], L[2], L[3], N, dN);
                        Eigen::Matrix3d J = Eigen::Matrix3d::Zero();
                        for (int a = 0; a < 10; ++a)
                            for (int c = 0; c < 3; ++c)
                                for (int k = 0; k < 3; ++k) J(c, k) += part.mesh.nodes[size_t(t[size_t(a)])][c] * dN[a][k];
                        const double w = J.determinant() / 24;
                        for (int a = 0; a < 10; ++a) f.segment<3>(3 * (ix.offset[size_t(p)] + t[size_t(a)])) += b * (N[a] * w);
                    }
            }
            continue;
        }
        const Selection sel = select(model, ix, byFace, l.where);
        if (sel.tris.empty()) continue;
        std::vector<std::array<SurfacePoint, 6>> pts;
        for (const auto& ft : sel.tris) pts.push_back(surfacePoints(model.parts[size_t(ft.part)].mesh, ft.tri));
        double A = 0;
        Point3 centroid = Point3::Zero();
        for (const auto& tp : pts)
            for (const auto& sp : tp) A += sp.dA, centroid += sp.x * sp.dA;
        if (!(A > 0)) continue;
        centroid /= A;
        Vec3 axis = l.axisDir.norm() > 0 ? Vec3(l.axisDir.normalized()) : Vec3::Zero();
        double torqueScale = 0;
        Vec3 omega = Vec3::Zero();
        if (l.kind == LoadKind::Torque) {
            if (!(axis.norm() > 0)) return Error("FEA_INVALID_PARAMS").with("name", std::string("axis"));
            double I = 0;
            for (const auto& tp : pts)
                for (const auto& sp : tp) {
                    Vec3 r = sp.x - l.axisPoint;
                    r -= axis * axis.dot(r);
                    I += r.squaredNorm() * sp.dA;
                }
            if (!(I > 0)) return Error("FEA_INVALID_PARAMS").with("name", std::string("axis"));
            torqueScale = l.torque / I;
        }
        if (l.kind == LoadKind::Remote) {
            Eigen::Matrix3d J = Eigen::Matrix3d::Zero();
            for (const auto& tp : pts)
                for (const auto& sp : tp) {
                    const Vec3 r = sp.x - centroid;
                    J += (Eigen::Matrix3d::Identity() * r.squaredNorm() - r * r.transpose()) * sp.dA;
                }
            const Vec3 Mc = l.moment + (l.point - centroid).cross(l.force);
            omega = J.completeOrthogonalDecomposition().solve(Mc);
        }
        for (size_t i = 0; i < sel.tris.size(); ++i) {
            const auto& ft = sel.tris[i];
            const auto& mesh = model.parts[size_t(ft.part)].mesh;
            const auto& b = mesh.boundary[size_t(ft.tri)];
            for (const auto& sp : pts[i]) {
                Vec3 t = Vec3::Zero();
                switch (l.kind) {
                case LoadKind::Force: t = l.force / A; break;
                case LoadKind::Pressure: t = -sp.n * l.pressure; break;
                case LoadKind::Torque: {
                    Vec3 r = sp.x - l.axisPoint;
                    r -= axis * axis.dot(r);
                    t = axis.cross(r) * torqueScale;
                    break;
                }
                case LoadKind::Remote: t = l.force / A + omega.cross(Vec3(sp.x - centroid)); break;
                case LoadKind::Gravity: break;
                }
                for (int a = 0; a < 6; ++a) f.segment<3>(3 * (ix.offset[size_t(ft.part)] + b.nodes[size_t(a)])) += t * (sp.N[a] * sp.dA);
            }
        }
        for (size_t k = 0; k < model.fixtures.size(); ++k) {
            bool overlap = false;
            for (const auto& w : l.where)
                for (const auto& fw : model.fixtures[k].where)
                    if (w.part == fw.part)
                        for (int a : w.faces) overlap = overlap || std::find(fw.faces.begin(), fw.faces.end(), a) != fw.faces.end();
            if (overlap) warnings.push_back({"FEA_LOAD_ON_FIXTURE", l.where.front().part, double(k)});
        }
    }
    if (cancelled(cancel)) return Error("FEA_CANCELLED");

    Eigen::VectorXd U0(3 * n);
    for (int g = 0; g < n; ++g) U0.segment<3>(3 * g) = u0[size_t(g)];
    const SpMat Kr = SpMat(T.transpose() * K * T);
    const Eigen::VectorXd fr = T.transpose() * (f - K * U0);
    Eigen::VectorXd q = Eigen::VectorXd::Zero(nq);
    Solution sol;
    report(options, Stage::Solve, 0);
    const int directMax = options.directMaxDof >= 0 ? options.directMaxDof : detail::FEA_DIRECT_MAX_DOF;
    if (nq > 0 && nq <= directMax) {
        Eigen::SimplicialLDLT<SpMat, Eigen::Lower, Eigen::AMDOrdering<int>> ldlt(Kr);
        if (ldlt.info() != Eigen::Success) return Error("FEA_NOT_CONVERGED").with("iterations", 0.0);
        q = ldlt.solve(fr);
        sol.direct = true;
    } else if (nq > 0) {
        sol.direct = false;
        Eigen::IncompleteCholesky<double, Eigen::Lower, Eigen::AMDOrdering<int>> ic;
        ic.compute(Kr);
        const bool useIc = ic.info() == Eigen::Success;
        const Eigen::VectorXd diag = Kr.diagonal();
        auto precond = [&](const Eigen::VectorXd& r) -> Eigen::VectorXd {
            if (useIc) return ic.solve(r);
            return r.cwiseQuotient(diag);
        };
        const double bn = fr.norm();
        if (bn > 0) {
            Eigen::VectorXd r = fr, z = precond(r), pdir = z;
            double rz = r.dot(z);
            int it = 0;
            const int maxIter = options.maxIterations >= 0 ? options.maxIterations : detail::FEA_PCG_MAX_ITER;
            for (; it < maxIter; ++it) {
                if ((it & 31) == 0) {
                    if (cancelled(cancel)) return Error("FEA_CANCELLED");
                    report(options, Stage::Solve, std::log(std::max(r.norm() / bn, 1e-300)) / std::log(detail::FEA_PCG_TOL));
                }
                if (r.norm() <= detail::FEA_PCG_TOL * bn) break;
                const Eigen::VectorXd Ap = Kr * pdir;
                const double alpha = rz / pdir.dot(Ap);
                q += alpha * pdir;
                r -= alpha * Ap;
                z = precond(r);
                const double rz2 = r.dot(z);
                pdir = z + (rz2 / rz) * pdir;
                rz = rz2;
            }
            sol.iterations = it;
            if (!(r.norm() <= detail::FEA_PCG_TOL * bn)) return Error("FEA_NOT_CONVERGED").with("iterations", double(it));
        }
    }
    if (cancelled(cancel)) return Error("FEA_CANCELLED");
    const Eigen::VectorXd u = T * q + U0;
    report(options, Stage::Results, 0);

    const Eigen::VectorXd r = K * u - f;
    std::vector<char> taken(static_cast<size_t>(n), 0);
    for (size_t k = 0; k < model.fixtures.size(); ++k) {
        Reaction re;
        const auto& s = fixtureSel[k];
        double A = 0;
        Point3 c = Point3::Zero();
        for (const auto& ft : s.tris)
            for (const auto& sp : surfacePoints(model.parts[size_t(ft.part)].mesh, ft.tri)) A += sp.dA, c += sp.x * sp.dA;
        if (A > 0) c /= A;
        else if (!s.nodes.empty()) {
            for (int g : s.nodes) c += X[size_t(g)];
            c /= double(s.nodes.size());
        }
        re.at = c;
        for (int g : s.nodes) {
            if (taken[size_t(g)]) continue;
            taken[size_t(g)] = 1;
            const Vec3 rg = r.segment<3>(3 * g);
            re.force += rg;
            re.moment += Vec3(X[size_t(g)] - c).cross(rg);
        }
        sol.reactions.push_back(re);
    }
    for (int g = 0; g < n; ++g) {
        sol.loadSum += Vec3(f.segment<3>(3 * g));
        if (constrained(g)) sol.reactionSum += Vec3(r.segment<3>(3 * g));
    }

    sol.parts.resize(size_t(np));
    Point3 lo = Point3::Constant(1e300), hi = Point3::Constant(-1e300);
    for (int p = 0; p < np; ++p) {
        const auto& part = model.parts[size_t(p)];
        auto& pr = sol.parts[size_t(p)];
        const size_t nn = part.mesh.nodes.size();
        pr.displacement.resize(nn);
        for (size_t i = 0; i < nn; ++i) {
            pr.displacement[i] = u.segment<3>(3 * (ix.offset[size_t(p)] + long(i)));
            lo = lo.cwiseMin(part.mesh.nodes[i]), hi = hi.cwiseMax(part.mesh.nodes[i]);
        }
        std::vector<std::array<double, 6>> sum(nn, std::array<double, 6>{});
        std::vector<int> count(nn, 0);
        for (const auto& t : part.mesh.tets) {
            std::array<Point3, 10> x;
            std::array<Vec3, 10> ue;
            for (int a = 0; a < 10; ++a) x[size_t(a)] = part.mesh.nodes[size_t(t[size_t(a)])], ue[size_t(a)] = pr.displacement[size_t(t[size_t(a)])];
            std::array<std::array<double, 6>, 4> sg;
            detail::tetStresses(x, ue, part.material.youngModulus, part.material.poisson, sg);
            std::array<std::array<double, 6>, 10> nodal;
            for (int c = 0; c < 6; ++c) {
                double S = 0;
                for (int g = 0; g < 4; ++g) S += sg[size_t(g)][size_t(c)];
                for (int a = 0; a < 4; ++a) nodal[size_t(a)][size_t(c)] = (sg[size_t(a)][size_t(c)] - detail::GB * S) / (detail::GA - detail::GB);
                for (int e = 0; e < 6; ++e)
                    nodal[size_t(4 + e)][size_t(c)] = (nodal[size_t(TET_EDGE[e][0])][size_t(c)] + nodal[size_t(TET_EDGE[e][1])][size_t(c)]) / 2;
            }
            for (int a = 0; a < 10; ++a) {
                for (int c = 0; c < 6; ++c) sum[size_t(t[size_t(a)])][size_t(c)] += nodal[size_t(a)][size_t(c)];
                ++count[size_t(t[size_t(a)])];
            }
        }
        pr.stress.resize(nn);
        for (size_t i = 0; i < nn; ++i)
            for (int c = 0; c < 6; ++c) pr.stress[i][size_t(c)] = count[i] ? sum[i][size_t(c)] / count[i] : 0;
    }

    for (int p = 0; p < np; ++p) {
        const auto& part = model.parts[size_t(p)];
        const auto& pr = sol.parts[size_t(p)];
        bool yieldWarned = false;
        for (size_t i = 0; i < part.mesh.nodes.size(); ++i) {
            const double vm = detail::vonMises(pr.stress[i]);
            const double d = pr.displacement[i].norm();
            if (sol.maxVonMises.part < 0 || vm > sol.maxVonMises.value) sol.maxVonMises = {vm, part.mesh.nodes[i], p};
            if (sol.maxDisplacement.part < 0 || d > sol.maxDisplacement.value) sol.maxDisplacement = {d, part.mesh.nodes[i], p};
            if (part.material.yieldStrength > 0) {
                const double n_ = vm > 0 ? part.material.yieldStrength / vm : detail::FEA_SAFETY_INF;
                if (sol.minSafety.part < 0 || n_ < sol.minSafety.value) sol.minSafety = {n_, part.mesh.nodes[i], p};
                if (vm > part.material.yieldStrength && !yieldWarned) {
                    warnings.push_back({"FEA_YIELD_EXCEEDED", p, vm});
                    yieldWarned = true;
                }
            }
        }
    }
    if (sol.minSafety.part >= 0 && sol.minSafety.value < options.requiredSafety)
        warnings.push_back({"FEA_LOW_SAFETY", sol.minSafety.part, sol.minSafety.value});
    const double diag = (hi - lo).norm();
    if (sol.maxDisplacement.value > detail::FEA_LARGE_DISP * diag) warnings.push_back({"FEA_LARGE_DISP", sol.maxDisplacement.part, sol.maxDisplacement.value});
    sol.mass = mass;
    sol.nodes = n;
    for (const auto& part : model.parts) sol.elements += int(part.mesh.tets.size());
    sol.dof = nq;
    sol.warnings = std::move(warnings);
    report(options, Stage::Results, 1);
    return sol;
}

}
