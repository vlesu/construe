// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "meshfit/meshfit_internal.h"
#include "kernel/kernel_mesh_shell.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <map>
#include <numeric>
#include <set>

#include <Eigen/Eigenvalues>

namespace construe::meshfit {

double meshVolume(const Mesh& m) {
    double v = 0;
    for (const auto& t : m.triangles)
        v += m.vertices[t[0]].dot(m.vertices[t[1]].cross(m.vertices[t[2]]));
    return v / 6;
}

Result<std::vector<Mesh>> splitShells(const Mesh& in) {
    std::map<std::array<double, 3>, uint32_t> idx;
    std::vector<Point3> verts;
    std::vector<uint32_t> remap(in.vertices.size());
    for (size_t i = 0; i < in.vertices.size(); ++i) {
        const Point3& p = in.vertices[i];
        std::array<double, 3> k{p.x() == 0 ? 0.0 : p.x(), p.y() == 0 ? 0.0 : p.y(), p.z() == 0 ? 0.0 : p.z()};
        auto [it, ins] = idx.emplace(k, uint32_t(verts.size()));
        if (ins) verts.push_back({k[0], k[1], k[2]});
        remap[i] = it->second;
    }
    std::vector<std::array<uint32_t, 3>> tris;
    std::set<std::array<uint32_t, 3>> seen;
    for (const auto& t0 : in.triangles) {
        std::array<uint32_t, 3> t{remap[t0[0]], remap[t0[1]], remap[t0[2]]};
        if (t[0] == t[1] || t[1] == t[2] || t[0] == t[2]) continue;
        std::array<uint32_t, 3> key = t;
        std::sort(key.begin(), key.end());
        if (!seen.insert(key).second) continue;
        tris.push_back(t);
    }
    std::map<std::pair<uint32_t, uint32_t>, std::vector<std::pair<int, int>>> edges;
    for (size_t t = 0; t < tris.size(); ++t)
        for (int k = 0; k < 3; ++k) {
            const uint32_t a = tris[t][size_t(k)], b = tris[t][size_t((k + 1) % 3)];
            edges[{std::min(a, b), std::max(a, b)}].push_back({int(t), k});
        }
    size_t open = 0, nonManifold = 0;
    for (const auto& [e, l] : edges) {
        if (l.size() == 1) ++open;
        if (l.size() > 2) ++nonManifold;
    }
    if (open || nonManifold)
        return Error("MESHFIT_NOT_CLOSED").with("open", double(open)).with("nonManifold", double(nonManifold));
    std::vector<int> comp(tris.size(), -1);
    std::vector<Mesh> out;
    for (size_t s = 0; s < tris.size(); ++s) {
        if (comp[s] >= 0) continue;
        const int ci = int(out.size());
        std::vector<int> members{int(s)};
        comp[s] = ci;
        for (size_t q = 0; q < members.size(); ++q) {
            const int t = members[q];
            for (int k = 0; k < 3; ++k) {
                const uint32_t a = tris[size_t(t)][size_t(k)], b = tris[size_t(t)][size_t((k + 1) % 3)];
                for (const auto& [u, ku] : edges[{std::min(a, b), std::max(a, b)}]) {
                    if (u == t || comp[size_t(u)] >= 0) continue;
                    if (tris[size_t(u)][size_t(ku)] == a) std::swap(tris[size_t(u)][1], tris[size_t(u)][2]);
                    comp[size_t(u)] = ci;
                    members.push_back(u);
                }
            }
        }
        std::sort(members.begin(), members.end());
        Mesh m;
        std::map<uint32_t, uint32_t> local;
        for (int t : members) {
            std::array<uint32_t, 3> lt{};
            for (int k = 0; k < 3; ++k) {
                const uint32_t g = tris[size_t(t)][size_t(k)];
                auto [it, ins] = local.emplace(g, uint32_t(m.vertices.size()));
                if (ins) m.vertices.push_back(verts[g]);
                lt[size_t(k)] = it->second;
            }
            m.triangles.push_back(lt);
        }
        if (meshVolume(m) < 0)
            for (auto& t : m.triangles) std::swap(t[1], t[2]);
        out.push_back(std::move(m));
    }
    for (const auto& m : out) {
        std::set<std::pair<uint32_t, uint32_t>> dir;
        for (const auto& t : m.triangles)
            for (int k = 0; k < 3; ++k)
                if (!dir.insert({t[size_t(k)], t[size_t((k + 1) % 3)]}).second)
                    return Error("MESHFIT_NOT_CLOSED").with("open", 0.0).with("nonManifold", 0.0);
    }
    return out;
}

MeshParts splitParts(const Mesh& in) {
    std::map<std::array<double, 3>, uint32_t> idx;
    std::vector<Point3> verts;
    std::vector<uint32_t> remap(in.vertices.size());
    for (size_t i = 0; i < in.vertices.size(); ++i) {
        const Point3& p = in.vertices[i];
        std::array<double, 3> k{p.x() == 0 ? 0.0 : p.x(), p.y() == 0 ? 0.0 : p.y(), p.z() == 0 ? 0.0 : p.z()};
        auto [it, ins] = idx.emplace(k, uint32_t(verts.size()));
        if (ins) verts.push_back({k[0], k[1], k[2]});
        remap[i] = it->second;
    }
    std::vector<std::array<uint32_t, 3>> tris;
    std::set<std::array<uint32_t, 3>> seen;
    for (const auto& t0 : in.triangles) {
        if (t0[0] >= remap.size() || t0[1] >= remap.size() || t0[2] >= remap.size()) continue;
        std::array<uint32_t, 3> t{remap[t0[0]], remap[t0[1]], remap[t0[2]]};
        if (t[0] == t[1] || t[1] == t[2] || t[0] == t[2]) continue;
        std::array<uint32_t, 3> key = t;
        std::rotate(key.begin(), std::min_element(key.begin(), key.end()), key.end());
        if (!seen.insert(key).second) continue;
        tris.push_back(t);
    }
    std::map<std::pair<uint32_t, uint32_t>, std::vector<std::pair<int, int>>> edges;
    for (size_t t = 0; t < tris.size(); ++t)
        for (int k = 0; k < 3; ++k) {
            const uint32_t a = tris[t][size_t(k)], b = tris[t][size_t((k + 1) % 3)];
            edges[{std::min(a, b), std::max(a, b)}].push_back({int(t), k});
        }
    std::vector<std::array<int, 3>> across(tris.size(), {-1, -1, -1});
    for (const auto& [e, l] : edges) {
        if (l.size() == 2) {
            across[size_t(l[0].first)][size_t(l[0].second)] = l[1].first;
            across[size_t(l[1].first)][size_t(l[1].second)] = l[0].first;
            continue;
        }
        if (l.size() < 4 || l.size() % 2) continue;
        const Point3& pa = verts[e.first];
        const Vec3 axis = (verts[e.second] - pa).normalized();
        const Vec3 x = axis.unitOrthogonal(), y = axis.cross(x);
        struct Around {
            double angle;
            bool ahead;
            int t, k;
        };
        std::vector<Around> ar;
        for (const auto& [t, k] : l) {
            const uint32_t c = tris[size_t(t)][size_t((k + 2) % 3)];
            const Vec3 w = verts[c] - pa;
            ar.push_back({std::atan2(w.dot(y), w.dot(x)), tris[size_t(t)][size_t(k)] != e.first, t, k});
        }
        std::sort(ar.begin(), ar.end(), [](const Around& p, const Around& q) {
            return p.angle != q.angle ? p.angle < q.angle : (!p.ahead && q.ahead);
        });
        const size_t n = ar.size();
        for (size_t off = 0; off < 2; ++off) {
            bool ok = true;
            for (size_t i = 0; i < n && ok; i += 2) ok = ar[(i + off) % n].ahead && !ar[(i + off + 1) % n].ahead;
            if (!ok) continue;
            for (size_t i = 0; i < n; i += 2) {
                const Around& p = ar[(i + off) % n];
                const Around& q = ar[(i + off + 1) % n];
                across[size_t(p.t)][size_t(p.k)] = q.t;
                across[size_t(q.t)][size_t(q.k)] = p.t;
            }
            break;
        }
    }
    MeshParts out;
    std::vector<int> comp(tris.size(), -1);
    int parts = 0;
    for (size_t s0 = 0; s0 < tris.size(); ++s0) {
        if (comp[s0] >= 0) continue;
        const int ci = parts++;
        std::vector<int> members{int(s0)};
        comp[s0] = ci;
        bool flipped = false;
        for (size_t q = 0; q < members.size(); ++q) {
            const int t = members[q];
            for (int k = 0; k < 3; ++k) {
                const uint32_t a = tris[size_t(t)][size_t(k)], b = tris[size_t(t)][size_t((k + 1) % 3)];
                const int u = across[size_t(t)][size_t(k)];
                if (u < 0) continue;
                const auto& nu = tris[size_t(u)];
                bool same = false;
                for (int j = 0; j < 3; ++j) same = same || (nu[size_t(j)] == a && nu[size_t((j + 1) % 3)] == b);
                if (comp[size_t(u)] >= 0) {
                    if (comp[size_t(u)] == ci && same) flipped = true;
                    continue;
                }
                if (same) std::swap(tris[size_t(u)][1], tris[size_t(u)][2]);
                comp[size_t(u)] = ci;
                members.push_back(u);
            }
        }
        std::sort(members.begin(), members.end());
        bool closed = !flipped;
        for (int t : members)
            for (int k = 0; k < 3 && closed; ++k) closed = across[size_t(t)][size_t(k)] >= 0;
        Mesh m;
        std::map<uint32_t, uint32_t> local;
        for (int t : members) {
            std::array<uint32_t, 3> lt{};
            for (int k = 0; k < 3; ++k) {
                const uint32_t g = tris[size_t(t)][size_t(k)];
                auto [it, ins] = local.emplace(g, uint32_t(m.vertices.size()));
                if (ins) m.vertices.push_back(verts[g]);
                lt[size_t(k)] = it->second;
            }
            m.triangles.push_back(lt);
        }
        if (closed) {
            if (meshVolume(m) < 0)
                for (auto& t : m.triangles) std::swap(t[1], t[2]);
            out.shells.push_back(std::move(m));
        } else {
            out.sheets.push_back(std::move(m));
        }
    }
    return out;
}

Result<kernel::Shape> buildSheet(const kernel::Kernel& k, const Mesh& sheet, const Cancel* cancel) {
    const kernel::KernelMeshShell* ms = kernel::meshShell(k);
    if (!ms) return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("shellFromMesh"));
    kernel::MeshSpec spec;
    spec.vertices = sheet.vertices;
    for (const auto& t : sheet.triangles) spec.triangles.push_back({int(t[0]), int(t[1]), int(t[2])});
    return ms->shellFromMesh(spec, cancel);
}

Topo buildTopo(const Mesh& m) {
    Topo t;
    t.mesh = &m;
    const size_t n = m.triangles.size();
    t.nbr.assign(n, {-1, -1, -1});
    t.normal.resize(n);
    t.area.resize(n);
    t.centroid.resize(n);
    std::map<std::pair<uint32_t, uint32_t>, std::pair<int, int>> dir;
    for (size_t i = 0; i < n; ++i)
        for (int k = 0; k < 3; ++k) dir[{m.triangles[i][size_t(k)], m.triangles[i][size_t((k + 1) % 3)]}] = {int(i), k};
    BBox3 bb;
    for (const auto& p : m.vertices) {
        bb.extend(p);
        t.maxCoord = std::max(t.maxCoord, p.cwiseAbs().maxCoeff());
    }
    t.diag = bb.isEmpty() ? 0 : bb.diagonal().norm();
    for (size_t i = 0; i < n; ++i) {
        const auto& tr = m.triangles[i];
        const Point3 &a = m.vertices[tr[0]], &b = m.vertices[tr[1]], &c = m.vertices[tr[2]];
        const Vec3 cr = (b - a).cross(c - a);
        t.area[i] = cr.norm() / 2;
        t.normal[i] = cr.norm() > 0 ? Vec3(cr.normalized()) : Vec3::Zero();
        t.centroid[i] = (a + b + c) / 3;
        for (int k = 0; k < 3; ++k) {
            auto it = dir.find({tr[size_t((k + 1) % 3)], tr[size_t(k)]});
            if (it != dir.end()) t.nbr[i][size_t(k)] = it->second.first;
        }
    }
    return t;
}

int facetSign(const FitContext& c, const SurfaceSpec& s, int t) {
    return c.topo->normal[size_t(t)].dot(surfaceNormal(s, c.topo->centroid[size_t(t)])) >= 0 ? 1 : -1;
}

bool plausible(const FitContext& c, const SurfaceSpec& s, int ref) {
    const double lim = MESHFIT_MAX_RADIUS_REL * std::max(c.topo->diag, 1e-9);
    switch (s.kind) {
        case Kind::Cylinder:
        case Kind::Sphere: return s.radius <= lim;
        case Kind::Torus: return s.radius <= lim && s.minorRadius <= lim;
        case Kind::Cone: return (s.point - c.topo->centroid[size_t(ref)]).norm() <= lim;
        default: return true;
    }
}

bool consistent(const FitContext& c, const SurfaceSpec& s, int sign, int t) {
    const Topo& tp = *c.topo;
    const auto& tr = tp.mesh->triangles[size_t(t)];
    for (uint32_t v : tr)
        if (!(std::abs(signedDistance(s, tp.mesh->vertices[v])) <= c.eps)) return false;
    const Point3& ce = tp.centroid[size_t(t)];
    if (!(std::abs(signedDistance(s, ce)) <= c.sagitta)) return false;
    if (tp.area[size_t(t)] <= 0) return true;
    if (c.noisy) {
        double longest = 0;
        for (int k = 0; k < 3; ++k)
            longest = std::max(longest, (tp.mesh->vertices[tr[size_t(k)]] - tp.mesh->vertices[tr[size_t((k + 1) % 3)]]).norm());
        if (longest > 0 && 2 * tp.area[size_t(t)] / longest <= 2 * c.eps) return true;
    }
    return sign * tp.normal[size_t(t)].dot(surfaceNormal(s, ce)) >= c.cosFacet;
}

bool smoothStep(const FitContext& c, const SurfaceSpec& s, int a, int b) {
    if (s.kind == Kind::Plane) return true;
    const Topo& t = *c.topo;
    if (t.area[size_t(a)] <= 0 || t.area[size_t(b)] <= 0) return true;
    return t.normal[size_t(a)].dot(t.normal[size_t(b)]) >= std::cos(MESHFIT_MAX_STEP_ANGLE);
}

bool regionConsistent(const FitContext& c, const SurfaceSpec& s, int sign, const std::vector<int>& tris) {
    const Topo& t = *c.topo;
    std::vector<char> in(t.nbr.size(), 0);
    for (int i : tris) in[size_t(i)] = 1;
    for (int i : tris) {
        if (!consistent(c, s, sign, i)) return false;
        for (int nb : t.nbr[size_t(i)])
            if (nb >= 0 && in[size_t(nb)] && !smoothStep(c, s, i, nb)) return false;
    }
    return true;
}

int simplicity(Kind k) {
    switch (k) {
        case Kind::Plane: return 0;
        case Kind::Cylinder: return 1;
        case Kind::Cone: return 2;
        case Kind::Sphere: return 3;
        default: return 4;
    }
}

double facetDeviation(const FitContext& c, const SurfaceSpec& s, const std::vector<int>& tris) {
    double sum = 0;
    for (int i : tris) sum += std::abs(signedDistance(s, c.topo->centroid[size_t(i)]));
    return tris.empty() ? 0 : sum / double(tris.size());
}

std::vector<int> regionVertices(const Topo& t, const std::vector<int>& tris) {
    std::vector<int> v;
    for (int i : tris)
        for (uint32_t k : t.mesh->triangles[size_t(i)]) v.push_back(int(k));
    std::sort(v.begin(), v.end());
    v.erase(std::unique(v.begin(), v.end()), v.end());
    return v;
}

namespace {

bool stripAllows(const FitContext& c, const std::vector<int>& tris, const SurfaceSpec& s) {
    if (tris.size() < 2 || s.kind == Kind::Plane) return true;
    const Topo& t = *c.topo;
    Mat3 m = Mat3::Zero();
    for (int i : tris) m += t.area[size_t(i)] * t.normal[size_t(i)] * t.normal[size_t(i)].transpose();
    Eigen::SelfAdjointEigenSolver<Mat3> es(m);
    const Vec3 d = es.eigenvectors().col(0).normalized();
    for (int i : tris)
        if (t.area[size_t(i)] > 0 && std::abs(t.normal[size_t(i)].dot(d)) > std::sin(MESHFIT_SNAP_ANGLE)) return true;
    std::vector<double> levels;
    for (int v : regionVertices(t, tris)) {
        const double z = t.mesh->vertices[size_t(v)].dot(d);
        bool seen = false;
        for (double l : levels) seen = seen || std::abs(l - z) <= c.eps;
        if (!seen) levels.push_back(z);
        if (levels.size() > 2) return true;
    }
    if (levels.size() != 2) return true;
    return s.kind == Kind::Cylinder && std::abs(s.dir.normalized().dot(d)) >= std::cos(MESHFIT_SNAP_ANGLE);
}

std::vector<Point3> pointsOf(const Topo& t, const std::vector<int>& tris) {
    std::vector<Point3> p;
    for (int v : regionVertices(t, tris)) p.push_back(t.mesh->vertices[size_t(v)]);
    return p;
}

void orientedPoints(const Topo& t, const std::vector<int>& tris, std::vector<Point3>* pts, std::vector<Vec3>* nrm) {
    std::map<int, Vec3> acc;
    for (int i : tris)
        for (uint32_t k : t.mesh->triangles[size_t(i)]) {
            auto [it, ins] = acc.emplace(int(k), Vec3::Zero());
            it->second += t.area[size_t(i)] * t.normal[size_t(i)];
        }
    for (const auto& [v, n] : acc) {
        if (n.norm() <= 0) continue;
        pts->push_back(t.mesh->vertices[size_t(v)]);
        nrm->push_back(n.normalized());
    }
}

struct Grown {
    Seg seg;
    double area = 0;
    double dev = 0;
    int seed = 0;
    bool ok = false;
};

double areaOf(const Topo& t, const std::vector<int>& tris) {
    double a = 0;
    for (int i : tris) a += t.area[size_t(i)];
    return a;
}

std::vector<int> componentOf(const Topo& t, const std::vector<char>& in, int start) {
    std::vector<int> out{start};
    std::vector<char> vis(in.size(), 0);
    vis[size_t(start)] = 1;
    for (size_t q = 0; q < out.size(); ++q)
        for (int nb : t.nbr[size_t(out[q])])
            if (nb >= 0 && in[size_t(nb)] && !vis[size_t(nb)]) {
                vis[size_t(nb)] = 1;
                out.push_back(nb);
            }
    std::sort(out.begin(), out.end());
    return out;
}

Grown grow(const FitContext& c, SurfaceSpec s, int seed, const std::vector<char>& allowed) {
    const Topo& t = *c.topo;
    Grown g;
    g.seed = seed;
    const int sign = facetSign(c, s, seed);
    if (!allowed[size_t(seed)] || !plausible(c, s, seed) || !consistent(c, s, sign, seed)) return g;
    std::vector<char> in(t.nbr.size(), 0);
    for (int pass = 0; pass < 3; ++pass) {
        std::vector<int> region;
        std::deque<int> q;
        std::fill(in.begin(), in.end(), 0);
        in[size_t(seed)] = 1;
        q.push_back(seed);
        region.push_back(seed);
        size_t nextRefit = 8;
        while (!q.empty()) {
            const int cur = q.front();
            q.pop_front();
            for (int nb : t.nbr[size_t(cur)]) {
                if (nb < 0 || in[size_t(nb)] || !allowed[size_t(nb)]) continue;
                if (!consistent(c, s, sign, nb) || !smoothStep(c, s, cur, nb)) continue;
                in[size_t(nb)] = 1;
                region.push_back(nb);
                q.push_back(nb);
            }
            if (region.size() >= nextRefit) {
                nextRefit *= 2;
                auto f = refineSurface(s, pointsOf(t, region));
                if (f.ok && f.maxDev <= c.eps) s = f.surface;
            }
        }
        std::sort(region.begin(), region.end());
        auto f = refineSurface(s, pointsOf(t, region));
        const bool changed = f.ok && f.maxDev <= c.eps;
        if (changed) s = f.surface;
        std::fill(in.begin(), in.end(), 0);
        for (int i : region)
            if (consistent(c, s, sign, i)) in[size_t(i)] = 1;
        if (!in[size_t(seed)]) return g;
        g.seg.tris = componentOf(t, in, seed);
        g.seg.surface = s;
        g.seg.sign = sign;
        if (!changed || g.seg.tris.size() == region.size()) break;
    }
    if (!stripAllows(c, g.seg.tris, g.seg.surface)) return g;
    g.area = areaOf(t, g.seg.tris);
    g.dev = facetDeviation(c, g.seg.surface, g.seg.tris);
    g.ok = true;
    return g;
}

std::vector<int> neighborhood(const Topo& t, int seed, const std::vector<char>& allowed) {
    std::vector<int> out{seed};
    std::set<int> vis{seed};
    for (size_t q = 0; q < out.size() && out.size() < MESHFIT_NEIGHBORHOOD; ++q)
        for (int nb : t.nbr[size_t(out[q])])
            if (nb >= 0 && allowed[size_t(nb)] && vis.insert(nb).second && out.size() < MESHFIT_NEIGHBORHOOD) out.push_back(nb);
    return out;
}

std::vector<SurfaceSpec> curvedCandidates(const FitContext& c, const std::vector<int>& nb) {
    const Topo& t = *c.topo;
    const Mesh& m = *t.mesh;
    std::vector<SurfaceSpec> out;
    const size_t K = std::min(nb.size(), MESHFIT_RANSAC_PAIRS);
    auto verts = [&](std::initializer_list<int> ts) {
        std::vector<Point3> p;
        for (int i : ts)
            for (uint32_t v : m.triangles[size_t(i)]) {
                const Point3& q = m.vertices[v];
                if (std::none_of(p.begin(), p.end(), [&](const Point3& x) { return (x - q).norm() < 1e-12; })) p.push_back(q);
            }
        return p;
    };
    for (size_t i = 0; i < K; ++i)
        for (size_t j = i + 1; j < nb.size() && j < 2 * K; ++j) {
            const int a = nb[i], b = nb[j];
            const Vec3 na = t.normal[size_t(a)], nbv = t.normal[size_t(b)];
            const Vec3 ax = na.cross(nbv);
            const auto pts = verts({a, b});
            if (ax.norm() > 0.017) {
                if (auto f = initialSurface(Kind::Cylinder, pts, {na, nbv})) out.push_back(*f);
            }
            if (pts.size() >= 4) {
                if (auto f = initialSurface(Kind::Sphere, pts, {}); f && f->radius < 10 * t.diag) out.push_back(*f);
            }
            for (size_t k = j + 1; k < nb.size() && k < 2 * K && i < MESHFIT_RANSAC_CONE_FIRST; ++k) {
                const int d = nb[k];
                std::vector<Point3> cp{t.centroid[size_t(a)], t.centroid[size_t(b)], t.centroid[size_t(d)]};
                std::vector<Vec3> cn{na, nbv, t.normal[size_t(d)]};
                auto f = initialSurface(Kind::Cone, cp, cn);
                if (!f) continue;
                double sum = 0;
                int cnt = 0;
                for (const auto& q : verts({a, b, d})) {
                    const Vec3 w = q - f->point;
                    const double tt = w.dot(f->dir);
                    if (tt <= 0) continue;
                    sum += std::atan2((w - tt * f->dir).norm(), tt);
                    ++cnt;
                }
                if (cnt) f->halfAngle = sum / cnt;
                if (f->halfAngle > 0.02 && f->halfAngle < 1.55) out.push_back(*f);
            }
        }
    return out;
}

std::vector<Grown> hypotheses(const FitContext& c, int seed, const std::vector<char>& allowed) {
    const Topo& t = *c.topo;
    std::vector<Grown> out;
    if (t.area[size_t(seed)] <= 0) return out;
    SurfaceSpec pl;
    pl.kind = Kind::Plane;
    pl.point = t.centroid[size_t(seed)];
    pl.dir = t.normal[size_t(seed)];
    if (auto g = grow(c, pl, seed, allowed); g.ok) out.push_back(std::move(g));
    const auto nb = neighborhood(t, seed, allowed);
    if (nb.size() < 2) return out;
    std::map<int, std::pair<double, SurfaceSpec>> best;
    for (const auto& s : curvedCandidates(c, nb)) {
        const int sign = facetSign(c, s, seed);
        if (!consistent(c, s, sign, seed)) continue;
        double a = 0;
        for (int i : nb)
            if (consistent(c, s, sign, i)) a += t.area[size_t(i)];
        auto& b = best[int(s.kind)];
        if (a > b.first) b = {a, s};
    }
    {
        std::vector<Point3> pts;
        std::vector<Vec3> nrm;
        for (size_t i = 0; i < nb.size() && i < 2 * MESHFIT_RANSAC_PAIRS; ++i)
            if (t.area[size_t(nb[i])] > 0) {
                pts.push_back(t.centroid[size_t(nb[i])]);
                nrm.push_back(t.normal[size_t(nb[i])]);
            }
        if (pts.size() >= size_t(parameterCount(Kind::Torus) + MESHFIT_MIN_EXTRA_VERTICES)) {
            std::vector<int> lead(nb.begin(), nb.begin() + std::ptrdiff_t(std::min(nb.size(), 2 * MESHFIT_RANSAC_PAIRS)));
            auto f = fitSurface(Kind::Torus, pts, nrm);
            if (f.ok) f = refineSurface(f.surface, pointsOf(t, lead));
            if (f.ok && plausible(c, f.surface, seed)) {
                const int sign = facetSign(c, f.surface, seed);
                if (consistent(c, f.surface, sign, seed)) {
                    double a = 0;
                    for (int i : nb)
                        if (consistent(c, f.surface, sign, i)) a += t.area[size_t(i)];
                    auto& b = best[int(Kind::Torus)];
                    if (a > b.first) b = {a, f.surface};
                }
            }
        }
    }
    for (const auto& [k, v] : best) {
        if (auto g = grow(c, v.second, seed, allowed); g.ok && g.seg.tris.size() >= 2) out.push_back(std::move(g));
    }
    return out;
}

std::optional<Seg> fitAll(const FitContext& c, const std::vector<int>& tris, int maxRank = 4) {
    const Topo& t = *c.topo;
    std::vector<Point3> pts;
    std::vector<Vec3> nrm;
    orientedPoints(t, tris, &pts, &nrm);
    std::optional<Seg> best;
    double bestDev = 0;
    for (Kind k : {Kind::Plane, Kind::Cylinder, Kind::Cone, Kind::Sphere, Kind::Torus}) {
        if (simplicity(k) > maxRank) break;
        auto f = fitSurface(k, pts, nrm);
        if (!f.ok || f.maxDev > c.eps || !plausible(c, f.surface, tris.front()) || !stripAllows(c, tris, f.surface)) continue;
        const int sign = facetSign(c, f.surface, tris.front());
        if (!regionConsistent(c, f.surface, sign, tris)) continue;
        const double dev = facetDeviation(c, f.surface, tris);
        if (best && dev >= bestDev - c.eps) continue;
        best = Seg{f.surface, tris, sign};
        bestDev = dev;
    }
    return best;
}

}

Result<std::vector<Seg>> segment(const FitContext& c, const Cancel* cancel) {
    const Topo& t = *c.topo;
    const int n = int(t.nbr.size());
    std::vector<int> order = std::vector<int>(size_t(n));
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return t.area[size_t(a)] > t.area[size_t(b)]; });
    const std::vector<char> all(size_t(n), 1);
    std::vector<Grown> cands;
    std::vector<char> covered(size_t(n), 0);
    size_t seeds = 0;
    for (int s : order) {
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        if (covered[size_t(s)]) continue;
        covered[size_t(s)] = 1;
        if (++seeds > MESHFIT_MAX_SEEDS) break;
        for (auto& g : hypotheses(c, s, all)) {
            for (int i : g.seg.tris) covered[size_t(i)] = 1;
            cands.push_back(std::move(g));
        }
    }
    std::stable_sort(cands.begin(), cands.end(), [&](const Grown& a, const Grown& b) {
        if (a.seg.tris.size() != b.seg.tris.size()) return a.seg.tris.size() > b.seg.tris.size();
        if (std::abs(a.area - b.area) > 1e-9 * std::max(a.area, b.area)) return a.area > b.area;
        if (std::abs(a.dev - b.dev) > c.eps) return a.dev < b.dev;
        return simplicity(a.seg.surface.kind) < simplicity(b.seg.surface.kind);
    });
    std::vector<int> regionOf(size_t(n), -1);
    std::vector<Seg> regions;
    std::vector<char> free(size_t(n), 1);
    for (auto& g : cands) {
        std::vector<int> rest;
        for (int i : g.seg.tris)
            if (regionOf[size_t(i)] < 0) rest.push_back(i);
        if (rest.empty()) continue;
        Seg s = g.seg;
        if (rest.size() < g.seg.tris.size()) {
            int seed = rest.front();
            double best = -1;
            for (int i : rest)
                if (t.area[size_t(i)] > best) best = t.area[size_t(i)], seed = i;
            auto g2 = grow(c, g.seg.surface, seed, free);
            if (!g2.ok || g2.seg.tris.size() < 2) continue;
            s = g2.seg;
        }
        const int id = int(regions.size());
        for (int i : s.tris) regionOf[size_t(i)] = id, free[size_t(i)] = 0;
        regions.push_back(std::move(s));
    }
    {
        std::vector<char> un(size_t(n), 0), seen(size_t(n), 0);
        for (int i = 0; i < n; ++i) un[size_t(i)] = regionOf[size_t(i)] < 0;
        for (int s = 0; s < n; ++s) {
            if (!un[size_t(s)] || seen[size_t(s)]) continue;
            if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
            const auto comp = componentOf(t, un, s);
            for (int i : comp) seen[size_t(i)] = 1;
            if (auto seg = fitAll(c, comp)) {
                const int id = int(regions.size());
                for (int i : seg->tris) regionOf[size_t(i)] = id;
                regions.push_back(std::move(*seg));
            }
        }
    }
    auto rebuild = [&]() {
        for (auto& r : regions) r.tris.clear();
        for (int i = 0; i < n; ++i)
            if (regionOf[size_t(i)] >= 0) regions[size_t(regionOf[size_t(i)])].tris.push_back(i);
    };
    auto adjacentRegions = [&](size_t a) {
        std::set<int> nbs;
        for (int i : regions[a].tris)
            for (int nb : t.nbr[size_t(i)])
                if (nb >= 0 && regionOf[size_t(nb)] >= 0 && regionOf[size_t(nb)] != int(a)) nbs.insert(regionOf[size_t(nb)]);
        return nbs;
    };
    const auto area = [&](const std::vector<int>& tris) { return areaOf(t, tris); };
    auto mergePass = [&]() {
        while (attachAndMerge(
            t.nbr, regionOf, regions, area, [&](const Seg& r, int i) { return consistent(c, r.surface, r.sign, i); },
            [](const Seg&) { return true; },
            [&](const Seg& rb, const Seg& ra) {
                std::vector<int> uni = ra.tris;
                uni.insert(uni.end(), rb.tris.begin(), rb.tris.end());
                return regionConsistent(c, rb.surface, rb.sign, uni);
            },
            true)) {
        }
    };
    mergePass();
    {
        std::vector<int> stripOf(regions.size(), 0);
        for (size_t r = 0; r < regions.size(); ++r) {
            if (regions[r].tris.empty() || regions[r].surface.kind != Kind::Plane) continue;
            bool interior = false;
            std::map<int, int> cnt;
            for (int i : regions[r].tris)
                for (int k = 0; k < 3; ++k) {
                    const int nb = t.nbr[size_t(i)][size_t(k)];
                    if (nb >= 0 && regionOf[size_t(nb)] == int(r)) continue;
                    cnt[int(t.mesh->triangles[size_t(i)][size_t(k)])]++;
                }
            for (int v : regionVertices(t, regions[r].tris)) interior = interior || !cnt.count(v);
            stripOf[r] = interior ? 0 : 1;
        }
        std::vector<char> done(regions.size(), 0);
        for (size_t r = 0; r < regions.size(); ++r) {
            if (!stripOf[r] || done[r]) continue;
            std::vector<int> cluster{int(r)};
            done[r] = 1;
            for (size_t q = 0; q < cluster.size(); ++q)
                for (int i : regions[size_t(cluster[q])].tris)
                    for (int nb : t.nbr[size_t(i)]) {
                        if (nb < 0) continue;
                        const int rb = regionOf[size_t(nb)];
                        if (rb < 0 || done[size_t(rb)] || !stripOf[size_t(rb)]) continue;
                        if (t.normal[size_t(i)].dot(t.normal[size_t(nb)]) < c.cosFacet) continue;
                        done[size_t(rb)] = 1;
                        cluster.push_back(rb);
                    }
            if (cluster.size() < 2) continue;
            std::vector<int> tris;
            for (int rr : cluster) tris.insert(tris.end(), regions[size_t(rr)].tris.begin(), regions[size_t(rr)].tris.end());
            std::sort(tris.begin(), tris.end());
            if (auto seg = fitAll(c, tris); seg && seg->surface.kind != Kind::Plane) {
                for (int rr : cluster) regions[size_t(rr)].tris.clear();
                const int id = int(regions.size());
                for (int i : seg->tris) regionOf[size_t(i)] = id;
                regions.push_back(std::move(*seg));
                stripOf.push_back(0);
                done.push_back(1);
            }
        }
    }
    auto bandLike = [&](const std::vector<int>& tris) {
        std::set<int> bnd;
        std::vector<char> in(size_t(n), 0);
        for (int i : tris) in[size_t(i)] = 1;
        for (int i : tris)
            for (int k = 0; k < 3; ++k) {
                const int nb = t.nbr[size_t(i)][size_t(k)];
                if (nb >= 0 && in[size_t(nb)]) continue;
                bnd.insert(int(t.mesh->triangles[size_t(i)][size_t(k)]));
                bnd.insert(int(t.mesh->triangles[size_t(i)][size_t((k + 1) % 3)]));
            }
        for (int v : regionVertices(t, tris))
            if (!bnd.count(v)) return false;
        return true;
    };
    size_t tries = 0;
    for (bool again = true; again && tries < MESHFIT_MAX_UNION_TRIES;) {
        again = false;
        for (size_t a = 0; a < regions.size() && tries < MESHFIT_MAX_UNION_TRIES; ++a) {
            if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
            for (bool grew = true; grew && tries < MESHFIT_MAX_UNION_TRIES;) {
                grew = false;
                if (regions[a].tris.empty() || regions[a].surface.kind == Kind::Plane || !bandLike(regions[a].tris)) break;
                std::set<int> nbs;
                for (int i : regions[a].tris)
                    for (int nb : t.nbr[size_t(i)])
                        if (nb >= 0 && regionOf[size_t(nb)] >= 0 && regionOf[size_t(nb)] != int(a) &&
                            t.normal[size_t(i)].dot(t.normal[size_t(nb)]) >= std::cos(MESHFIT_MAX_STEP_ANGLE))
                            nbs.insert(regionOf[size_t(nb)]);
                for (int b : nbs) {
                    if (regions[size_t(b)].surface.kind == Kind::Plane || !bandLike(regions[size_t(b)].tris)) continue;
                    if (++tries > MESHFIT_MAX_UNION_TRIES) break;
                    std::vector<int> uni = regions[a].tris;
                    uni.insert(uni.end(), regions[size_t(b)].tris.begin(), regions[size_t(b)].tris.end());
                    std::sort(uni.begin(), uni.end());
                    if (auto seg = fitAll(c, uni)) {
                        regions[size_t(b)].tris.clear();
                        regions[a] = std::move(*seg);
                        for (int i : regions[a].tris) regionOf[size_t(i)] = int(a);
                        grew = again = true;
                        break;
                    }
                }
            }
        }
    }
    {
        auto rowsOf = [&](size_t a, size_t b) {
            std::set<int> na = adjacentRegions(a), nb = adjacentRegions(b);
            std::set<int> onlyA, onlyB;
            auto shared = [&](size_t r, int x) {
                double len = 0;
                for (int i : regions[r].tris)
                    for (int k = 0; k < 3; ++k) {
                        const int q = t.nbr[size_t(i)][size_t(k)];
                        if (q < 0 || regionOf[size_t(q)] != x) continue;
                        const auto& tr = t.mesh->triangles[size_t(i)];
                        len += (t.mesh->vertices[tr[size_t(k)]] - t.mesh->vertices[tr[size_t((k + 1) % 3)]]).norm();
                    }
                return len;
            };
            auto beyond = [&](size_t r, const std::set<int>& cand) {
                std::set<int> out;
                double longest = 0;
                for (int x : cand) longest = std::max(longest, shared(r, x));
                for (int x : cand)
                    if (shared(r, x) >= 0.5 * longest) out.insert(x);
                return out;
            };
            for (int x : na)
                if (x != int(b) && !nb.count(x)) onlyA.insert(x);
            for (int x : nb)
                if (x != int(a) && !na.count(x)) onlyB.insert(x);
            onlyA = beyond(a, onlyA);
            onlyB = beyond(b, onlyB);
            return std::pair{onlyA, onlyB};
        };
        auto tangentAlong = [&](int r, const SurfaceSpec& s, int sign, const std::vector<char>& inBand) {
            bool any = false;
            for (int i : regions[size_t(r)].tris)
                for (int k = 0; k < 3; ++k) {
                    const int nb = t.nbr[size_t(i)][size_t(k)];
                    if (nb < 0 || !inBand[size_t(nb)]) continue;
                    any = true;
                    for (int e = 0; e < 2; ++e) {
                        const Point3& x = t.mesh->vertices[t.mesh->triangles[size_t(i)][size_t((k + e) % 3)]];
                        const Vec3 ns = double(sign) * surfaceNormal(s, x);
                        const Vec3 nr = double(regions[size_t(r)].sign) * surfaceNormal(regions[size_t(r)].surface, x);
                        if (!(ns.dot(nr) >= std::cos(MESHFIT_BAND_TANGENT))) return false;
                    }
                }
            return any;
        };
        for (size_t a = 0; a < regions.size(); ++a) {
            if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
            if (regions[a].tris.empty() || regions[a].mesh || !bandLike(regions[a].tris)) continue;
            for (int b : adjacentRegions(a)) {
                if (size_t(b) <= a || regions[size_t(b)].tris.empty() || !bandLike(regions[size_t(b)].tris)) continue;
                bool sharp = false;
                for (int i : regions[a].tris)
                    for (int nb : t.nbr[size_t(i)])
                        sharp = sharp || (nb >= 0 && regionOf[size_t(nb)] == b &&
                                          t.normal[size_t(i)].dot(t.normal[size_t(nb)]) < std::cos(MESHFIT_MAX_STEP_ANGLE));
                if (!sharp) continue;
                const auto [onlyA, onlyB] = rowsOf(a, size_t(b));
                if (onlyA.size() != 1 || onlyB.size() != 1 || *onlyA.begin() == *onlyB.begin()) continue;
                std::vector<int> uni = regions[a].tris;
                uni.insert(uni.end(), regions[size_t(b)].tris.begin(), regions[size_t(b)].tris.end());
                std::sort(uni.begin(), uni.end());
                std::optional<Seg> seg;
                {
                    std::vector<Point3> pts;
                    std::vector<Vec3> nrm;
                    orientedPoints(t, uni, &pts, &nrm);
                    for (Kind k : {Kind::Cylinder, Kind::Cone, Kind::Sphere, Kind::Torus}) {
                        auto f = fitSurface(k, pts, nrm);
                        if (!f.ok || f.maxDev > c.eps || !plausible(c, f.surface, uni.front())) continue;
                        const int sign = facetSign(c, f.surface, uni.front());
                        if (!std::all_of(uni.begin(), uni.end(), [&](int i) { return consistent(c, f.surface, sign, i); })) continue;
                        seg = Seg{f.surface, uni, sign};
                        break;
                    }
                }
                if (!seg) continue;
                std::vector<char> inBand(size_t(n), 0);
                for (int i : uni) inBand[size_t(i)] = 1;
                if (!tangentAlong(*onlyA.begin(), seg->surface, seg->sign, inBand) ||
                    !tangentAlong(*onlyB.begin(), seg->surface, seg->sign, inBand))
                    continue;
                regions[size_t(b)].tris.clear();
                regions[a] = std::move(*seg);
                regions[a].band = true;
                for (int i : regions[a].tris) regionOf[size_t(i)] = int(a);
                break;
            }
        }
    }
    for (size_t a = 0; a < regions.size(); ++a) {
        Seg& r = regions[a];
        if (r.tris.empty() || r.surface.kind == Kind::Plane) continue;
        std::vector<int> keep;
        bool moved = false;
        for (int i : r.tris) {
            int to = -1;
            for (int nb : t.nbr[size_t(i)]) {
                const int q = nb >= 0 ? regionOf[size_t(nb)] : -1;
                if (q < 0 || q == int(a) || regions[size_t(q)].tris.size() <= r.tris.size()) continue;
                if (consistent(c, regions[size_t(q)].surface, regions[size_t(q)].sign, i)) {
                    to = q;
                    break;
                }
            }
            if (to < 0) {
                keep.push_back(i);
                continue;
            }
            regionOf[size_t(i)] = to;
            regions[size_t(to)].tris.push_back(i);
            std::sort(regions[size_t(to)].tris.begin(), regions[size_t(to)].tris.end());
            moved = true;
        }
        if (!moved) continue;
        if (keep.empty()) {
            r.tris.clear();
            continue;
        }
        std::vector<char> in(size_t(n), 0);
        for (int i : keep) in[size_t(i)] = 1;
        std::vector<Seg> parts;
        const SurfaceSpec old = r.surface;
        const int oldSign = r.sign;
        for (int i : keep) {
            if (!in[size_t(i)]) continue;
            auto comp = componentOf(t, in, i);
            for (int j : comp) in[size_t(j)] = 0;
            if (auto f = fitAll(c, comp)) parts.push_back(std::move(*f));
            else parts.push_back(Seg{old, comp, oldSign});
        }
        for (size_t pi = 0; pi < parts.size(); ++pi) {
            const int id = pi == 0 ? int(a) : int(regions.size());
            for (int j : parts[pi].tris) regionOf[size_t(j)] = id;
            if (pi == 0) regions[a] = std::move(parts[pi]);
            else regions.push_back(std::move(parts[pi]));
        }
    }
    for (auto& r : regions) {
        if (r.tris.empty() || simplicity(r.surface.kind) == 0) continue;
        if (auto simpler = fitAll(c, r.tris, simplicity(r.surface.kind) - 1);
            simpler && facetDeviation(c, simpler->surface, r.tris) <= facetDeviation(c, r.surface, r.tris) + c.eps)
            r = std::move(*simpler);
    }
    mergePass();
    {
        bool any = false;
        for (auto& r : regions) {
            if (r.tris.empty() || r.surface.kind == Kind::Plane || r.band) continue;
            if (int(regionVertices(t, r.tris).size()) >= parameterCount(r.surface.kind) + MESHFIT_MIN_EXTRA_VERTICES) continue;
            for (int i : r.tris) regionOf[size_t(i)] = -1;
            r.tris.clear();
            any = true;
        }
        for (bool grew = any; grew;) {
            grew = false;
            for (auto& r : regions) {
                if (r.tris.size() != 1 || r.surface.kind != Kind::Plane) continue;
                const int i = r.tris.front();
                bool touches = false;
                for (int nb : t.nbr[size_t(i)]) touches = touches || (nb >= 0 && regionOf[size_t(nb)] < 0);
                if (!touches) continue;
                regionOf[size_t(i)] = -1;
                r.tris.clear();
                grew = true;
            }
        }
        if (any) mergePass();
        if (any) {
            std::vector<int> order;
            for (int i = 0; i < n; ++i)
                if (regionOf[size_t(i)] < 0 && t.normal[size_t(i)].squaredNorm() > 0) order.push_back(i);
            std::sort(order.begin(), order.end(), [&](int a, int b) { return t.area[size_t(a)] != t.area[size_t(b)] ? t.area[size_t(a)] > t.area[size_t(b)] : a < b; });
            bool grown = false;
            for (int seed : order) {
                if (regionOf[size_t(seed)] >= 0) continue;
                SurfaceSpec pl;
                pl.kind = Kind::Plane;
                pl.point = t.centroid[size_t(seed)];
                pl.dir = t.normal[size_t(seed)];
                std::vector<int> tris{seed};
                std::set<int> in{seed};
                for (size_t q = 0; q < tris.size(); ++q)
                    for (int nb : t.nbr[size_t(tris[q])])
                        if (nb >= 0 && regionOf[size_t(nb)] < 0 && !in.count(nb) && consistent(c, pl, 1, nb)) {
                            in.insert(nb);
                            tris.push_back(nb);
                        }
                if (tris.size() < 2) continue;
                std::sort(tris.begin(), tris.end());
                Seg s;
                s.surface = pl;
                s.tris = tris;
                s.sign = 1;
                const int id = int(regions.size());
                for (int i : tris) regionOf[size_t(i)] = id;
                regions.push_back(std::move(s));
                grown = true;
            }
            if (grown) mergePass();
        }
    }
    {
        std::vector<int> cand;
        for (size_t r = 0; r < regions.size(); ++r)
            if (!regions[r].tris.empty() && regions[r].surface.kind != Kind::Plane &&
                int(regionVertices(t, regions[r].tris).size()) >= parameterCount(regions[r].surface.kind) + MESHFIT_MIN_EXTRA_VERTICES)
                cand.push_back(int(r));
        std::vector<double> candArea(regions.size(), 0.0);
        for (int r : cand) candArea[size_t(r)] = areaOf(t, regions[size_t(r)].tris);
        std::stable_sort(cand.begin(), cand.end(), [&](int a, int b) { return candArea[size_t(a)] > candArea[size_t(b)]; });
        std::vector<int> order;
        for (int i = 0; i < n; ++i)
            if (regionOf[size_t(i)] < 0 && t.normal[size_t(i)].squaredNorm() > 0) order.push_back(i);
        std::sort(order.begin(), order.end(), [&](int a, int b) { return t.area[size_t(a)] != t.area[size_t(b)] ? t.area[size_t(a)] > t.area[size_t(b)] : a < b; });
        bool grown = false;
        for (int seed : order) {
            if (regionOf[size_t(seed)] >= 0) continue;
            for (int r : cand) {
                const SurfaceSpec s = regions[size_t(r)].surface;
                const int sign = facetSign(c, s, seed);
                if (!consistent(c, s, sign, seed)) continue;
                std::vector<int> tris{seed};
                std::set<int> in{seed};
                for (size_t q = 0; q < tris.size(); ++q)
                    for (int nb : t.nbr[size_t(tris[q])])
                        if (nb >= 0 && regionOf[size_t(nb)] < 0 && !in.count(nb) && consistent(c, s, sign, nb) && smoothStep(c, s, tris[q], nb)) {
                            in.insert(nb);
                            tris.push_back(nb);
                        }
                if (tris.size() < 2) continue;
                std::sort(tris.begin(), tris.end());
                Seg g;
                g.surface = s;
                g.tris = tris;
                g.sign = sign;
                const int id = int(regions.size());
                for (int i : tris) regionOf[size_t(i)] = id;
                regions.push_back(std::move(g));
                grown = true;
                break;
            }
        }
        if (grown) mergePass();
    }
    {
        const Mesh& m = *t.mesh;
        auto sliverOn = [&](const SurfaceSpec& S, int i) {
            const auto& tr = m.triangles[size_t(i)];
            double longest = 0, mid = 0;
            for (int k = 0; k < 3; ++k) {
                const Point3 &a = m.vertices[tr[size_t(k)]], &b = m.vertices[tr[size_t((k + 1) % 3)]];
                if (!(std::abs(signedDistance(S, a)) <= c.eps)) return false;
                longest = std::max(longest, (b - a).norm());
                mid = std::max(mid, std::abs(signedDistance(S, Point3((a + b) / 2))));
            }
            if (!(std::abs(signedDistance(S, t.centroid[size_t(i)])) <= c.sagitta) || longest <= 0) return false;
            if (2 * t.area[size_t(i)] / longest <= MESHFIT_SLIVER_FACTOR * mid) return true;
            if (t.area[size_t(i)] <= 0) return true;
            double spread = 0;
            for (int a = 0; a < 3; ++a)
                for (int b = a + 1; b < 3; ++b)
                    spread = std::max(spread, std::acos(std::clamp(surfaceNormal(S, m.vertices[tr[size_t(a)]]).dot(surfaceNormal(S, m.vertices[tr[size_t(b)]])), -1.0, 1.0)));
            const double ang = std::acos(std::clamp(std::abs(t.normal[size_t(i)].dot(surfaceNormal(S, t.centroid[size_t(i)]))), 0.0, 1.0));
            return spread <= MESHFIT_MAX_STEP_ANGLE && ang <= MESHFIT_MAX_FACET_ANGLE + spread;
        };
        auto agrees = [&](const Seg& r, int i) { return consistent(c, r.surface, r.sign, i) || sliverOn(r.surface, i); };
        bool any = false;
        while (attachAndMerge(
            t.nbr, regionOf, regions, area, [&](const Seg& r, int i) { return !r.mesh && sliverOn(r.surface, i); },
            [](const Seg& r) { return !r.mesh && r.surface.kind != Kind::Plane; },
            [&](const Seg& rb, const Seg& ra) {
                return !rb.mesh && std::all_of(ra.tris.begin(), ra.tris.end(), [&](int i) { return agrees(rb, i); });
            },
            false))
            any = true;
        if (any) {
            rebuild();
            mergePass();
        }
    }
    {
        std::vector<char> seen(size_t(n), 0);
        for (int i0 = 0; i0 < n; ++i0) {
            if (regionOf[size_t(i0)] >= 0 || seen[size_t(i0)]) continue;
            std::vector<int> comp{i0};
            seen[size_t(i0)] = 1;
            for (size_t q = 0; q < comp.size(); ++q)
                for (int nb : t.nbr[size_t(comp[q])])
                    if (nb >= 0 && regionOf[size_t(nb)] < 0 && !seen[size_t(nb)]) seen[size_t(nb)] = 1, comp.push_back(nb);
            std::set<int> cyl;
            for (int i : comp)
                for (int nb : t.nbr[size_t(i)])
                    if (nb >= 0 && regionOf[size_t(nb)] >= 0) {
                        const Seg& r = regions[size_t(regionOf[size_t(nb)])];
                        if (!r.mesh && r.surface.kind == Kind::Cylinder) cyl.insert(regionOf[size_t(nb)]);
                    }
            if (cyl.size() < 2) continue;
            std::vector<Point3> centers;
            double radius = -1;
            bool same = true;
            const std::vector<int> cs(cyl.begin(), cyl.end());
            for (size_t x = 0; x < cs.size(); ++x)
                for (size_t y = x + 1; y < cs.size(); ++y) {
                    const SurfaceSpec& A = regions[size_t(cs[x])].surface;
                    const SurfaceSpec& B = regions[size_t(cs[y])].surface;
                    if (std::abs(A.radius - B.radius) > 10 * c.eps) continue;
                    const Vec3 da = A.dir.normalized(), db = B.dir.normalized();
                    const Vec3 w = A.point - B.point;
                    const double bb = da.dot(db), den = 1 - bb * bb;
                    if (den < 1e-6) continue;
                    const double sa = (bb * db.dot(w) - da.dot(w)) / den, sb = (db.dot(w) - bb * da.dot(w)) / den;
                    const Point3 pa = A.point + sa * da, pb = B.point + sb * db;
                    if ((pa - pb).norm() > 10 * c.eps) continue;
                    if (radius >= 0 && std::abs(radius - A.radius) > 10 * c.eps) same = false;
                    radius = A.radius;
                    centers.push_back((pa + pb) / 2);
                }
            if (centers.empty() || !same) continue;
            Point3 o = Point3::Zero();
            for (const auto& p : centers) o += p;
            o /= double(centers.size());
            bool one = true;
            for (const auto& p : centers) one = one && (p - o).norm() <= 10 * c.eps;
            if (!one) continue;
            SurfaceSpec s;
            s.kind = Kind::Sphere;
            s.point = o;
            s.dir = Vec3::UnitZ();
            s.radius = radius;
            bool on = true;
            for (int v : regionVertices(t, comp)) on = on && std::abs(signedDistance(s, t.mesh->vertices[size_t(v)])) <= c.eps;
            for (int i : comp) on = on && std::abs(signedDistance(s, t.centroid[size_t(i)])) <= c.sagitta;
            if (!on) continue;
            const int sign = facetSign(c, s, comp.front());
            if (!std::all_of(comp.begin(), comp.end(), [&](int i) { return consistent(c, s, sign, i); })) continue;
            std::sort(comp.begin(), comp.end());
            Seg sg;
            sg.surface = s;
            sg.tris = comp;
            sg.sign = sign;
            sg.band = true;
            for (int i : comp) regionOf[size_t(i)] = int(regions.size());
            regions.push_back(std::move(sg));
        }
    }
    {
        const size_t R = regions.size();
        auto unit = [&](int i) { return regionOf[size_t(i)] >= 0 ? size_t(regionOf[size_t(i)]) : R + size_t(i); };
        std::vector<char> eligible(R, 0);
        for (size_t a = 0; a < R; ++a) {
            const Seg& r = regions[a];
            if (r.tris.empty() || r.mesh || r.band || r.surface.kind == Kind::Other) continue;
            if (r.surface.kind != Kind::Plane) {
                eligible[a] = 1;
                continue;
            }
            std::set<int> boundary;
            for (int i : r.tris)
                for (int k = 0; k < 3; ++k) {
                    const int nb = t.nbr[size_t(i)][size_t(k)];
                    if (nb >= 0 && regionOf[size_t(nb)] == int(a)) continue;
                    boundary.insert(int(t.mesh->triangles[size_t(i)][size_t(k)]));
                    boundary.insert(int(t.mesh->triangles[size_t(i)][size_t((k + 1) % 3)]));
                }
            bool interior = false;
            for (int v : regionVertices(t, r.tris)) interior = interior || !boundary.count(v);
            eligible[a] = !interior;
        }
        auto ok = [&](size_t u) { return u >= R || eligible[u]; };
        std::vector<size_t> parent(R + size_t(n));
        for (size_t u = 0; u < parent.size(); ++u) parent[u] = u;
        auto find = [&](size_t u) {
            while (parent[u] != u) u = parent[u] = parent[parent[u]];
            return u;
        };
        for (int i = 0; i < n; ++i)
            for (int nb : t.nbr[size_t(i)]) {
                if (nb < 0) continue;
                const size_t a = unit(i), b = unit(nb);
                if (a == b || !ok(a) || !ok(b)) continue;
                if (t.normal[size_t(i)].dot(t.normal[size_t(nb)]) < std::cos(MESHFIT_MAX_STEP_ANGLE)) continue;
                const size_t ra = find(a), rb = find(b);
                if (ra != rb) parent[std::max(ra, rb)] = std::min(ra, rb);
            }
        for (bool grew = true; grew;) {
            grew = false;
            for (size_t a = 0; a < R; ++a) {
                const Seg& r = regions[a];
                if (eligible[a] || r.tris.empty() || r.mesh || r.band || r.surface.kind != Kind::Plane) continue;
                std::set<size_t> roots;
                for (int i : r.tris)
                    for (int nb : t.nbr[size_t(i)]) {
                        if (nb < 0 || regionOf[size_t(nb)] == int(a) || !ok(unit(nb))) continue;
                        if (t.normal[size_t(i)].dot(t.normal[size_t(nb)]) < std::cos(MESHFIT_MAX_STEP_ANGLE)) continue;
                        roots.insert(find(unit(nb)));
                    }
                if (roots.size() != 1) continue;
                eligible[a] = 1;
                const size_t ra = find(a), rb = *roots.begin();
                if (ra != rb) parent[std::max(ra, rb)] = std::min(ra, rb);
                grew = true;
            }
        }
        std::map<size_t, std::vector<int>> zones;
        for (int i = 0; i < n; ++i)
            if (ok(unit(i))) zones[find(unit(i))].push_back(i);
        bool changed = false;
        for (auto& [root, tris] : zones) {
            std::set<int> regs;
            bool unlabeled = false;
            for (int i : tris) {
                if (regionOf[size_t(i)] >= 0) regs.insert(regionOf[size_t(i)]);
                else unlabeled = true;
            }
            std::vector<std::array<double, 4>> shapes;
            for (int a : regs) {
                const SurfaceSpec& s = regions[size_t(a)].surface;
                const std::array<double, 4> z = s.kind == Kind::Plane ? std::array<double, 4>{-1, s.dir.x(), s.dir.y(), s.dir.z()}
                                                                       : std::array<double, 4>{double(int(s.kind)), s.radius, s.minorRadius, s.halfAngle};
                bool seen = false;
                for (const auto& q : shapes) {
                    bool same = true;
                    for (size_t k = 0; k < 4; ++k) same = same && std::abs(q[k] - z[k]) <= std::max(10 * c.eps, 1e-4 * std::abs(z[k]));
                    seen = seen || same;
                }
                if (!seen) shapes.push_back(z);
            }
            if (!((unlabeled && regs.size() >= 2) || (regs.size() >= MESHFIT_FREEFORM_MIN_PIECES && shapes.size() >= 2))) continue;
            if (tris.size() < MESHFIT_SPLINE_MIN_TRIANGLES) continue;
            if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
            std::sort(tris.begin(), tris.end());
            std::vector<SplinePiece> pieces;
            if (int(tris.size()) == n) {
                if (auto b = fitSplineBall(c, tris)) pieces.push_back({*b, tris});
            } else if (auto cr = fitCreasedRing(c, tris)) {
                pieces = std::move(*cr);
            } else if (auto sf = fitSplinePatch(c, tris)) {
                pieces.push_back({*sf, tris});
            }
            for (auto& pc : pieces) {
                Seg sg;
                sg.surface = std::move(pc.surface);
                sg.tris = std::move(pc.tris);
                sg.sign = facetSign(c, sg.surface, sg.tris.front());
                for (int i : sg.tris) regionOf[size_t(i)] = int(regions.size());
                regions.push_back(std::move(sg));
                changed = true;
            }
        }
        if (changed) rebuild();
    }
    if (std::any_of(regions.begin(), regions.end(), [](const Seg& r) { return !r.tris.empty(); }) ||
        std::count(regionOf.begin(), regionOf.end(), -1) == n) {
        std::vector<bool> seen(size_t(n), false);
        for (int i0 = 0; i0 < n; ++i0) {
            if (regionOf[size_t(i0)] >= 0 || seen[size_t(i0)]) continue;
            std::vector<int> patch{i0};
            seen[size_t(i0)] = true;
            for (size_t q = 0; q < patch.size(); ++q)
                for (int nb : t.nbr[size_t(patch[q])])
                    if (nb >= 0 && regionOf[size_t(nb)] < 0 && !seen[size_t(nb)]) seen[size_t(nb)] = true, patch.push_back(nb);
            std::sort(patch.begin(), patch.end());
            if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
            std::vector<size_t> islands;
            {
                const std::set<int> inPatch(patch.begin(), patch.end());
                std::set<int> cand;
                for (size_t a = 0; a < regions.size(); ++a) {
                    const Seg& r = regions[a];
                    if (!r.tris.empty() && !r.mesh && r.surface.kind != Kind::Plane && r.surface.kind != Kind::Other) cand.insert(int(a));
                }
                for (bool changed = true; changed;) {
                    changed = false;
                    for (auto it = cand.begin(); it != cand.end();) {
                        bool enclosed = true;
                        for (int i : regions[size_t(*it)].tris)
                            for (int nb : t.nbr[size_t(i)]) enclosed = enclosed && (nb < 0 || inPatch.count(nb) > 0 || cand.count(regionOf[size_t(nb)]) > 0);
                        if (enclosed) ++it;
                        else it = cand.erase(it), changed = true;
                    }
                }
                for (int a : cand) {
                    bool touches = false;
                    for (int i : regions[size_t(a)].tris)
                        for (int nb : t.nbr[size_t(i)]) touches = touches || (nb >= 0 && inPatch.count(nb) > 0);
                    if (touches) islands.push_back(size_t(a));
                }
            }
            std::optional<SurfaceSpec> sf;
            {
                size_t whole = patch.size();
                for (size_t a : islands) whole += regions[a].tris.size();
                if (whole == size_t(n)) {
                    std::vector<int> joined = patch;
                    for (size_t a : islands) joined.insert(joined.end(), regions[a].tris.begin(), regions[a].tris.end());
                    std::sort(joined.begin(), joined.end());
                    if (auto ball = fitSplineBall(c, joined)) {
                        for (size_t a : islands) regions[a].tris.clear();
                        Seg sg;
                        sg.surface = *ball;
                        sg.tris = joined;
                        sg.sign = facetSign(c, sg.surface, joined.front());
                        for (int i : joined) regionOf[size_t(i)] = int(regions.size());
                        regions.push_back(std::move(sg));
                    }
                    continue;
                }
            }
            if (!islands.empty()) {
                std::vector<int> joined = patch;
                for (size_t a : islands) joined.insert(joined.end(), regions[a].tris.begin(), regions[a].tris.end());
                std::sort(joined.begin(), joined.end());
                if ((sf = fitSplinePatch(c, joined))) {
                    patch = joined;
                    for (size_t a : islands) regions[a].tris.clear();
                }
            }
            std::optional<std::vector<SplinePiece>> pieces;
            if (!sf) pieces = fitCreasedRing(c, patch);
            if (!sf && !pieces) sf = fitSplinePatch(c, patch);
            if (!sf) {
                if (pieces)
                    for (auto& pc : *pieces) {
                        Seg sg;
                        sg.surface = std::move(pc.surface);
                        sg.tris = std::move(pc.tris);
                        sg.sign = facetSign(c, sg.surface, sg.tris.front());
                        for (int i : sg.tris) regionOf[size_t(i)] = int(regions.size());
                        regions.push_back(std::move(sg));
                    }
                continue;
            }
            Seg sg;
            sg.surface = *sf;
            sg.tris = patch;
            sg.sign = facetSign(c, sg.surface, patch.front());
            for (int i : patch) regionOf[size_t(i)] = int(regions.size());
            regions.push_back(std::move(sg));
        }
    }
    const auto unlabeled = size_t(std::count(regionOf.begin(), regionOf.end(), -1));
    if (unlabeled > 0) {
        const bool recognized = std::any_of(regions.begin(), regions.end(), [](const Seg& r) { return !r.tris.empty(); });
        bool degenerate = false;
        for (int i = 0; i < n; ++i) degenerate = degenerate || (regionOf[size_t(i)] < 0 && t.normal[size_t(i)].squaredNorm() == 0);
        if (!recognized || degenerate || unlabeled > MESHFIT_MAX_MESH_FACES)
            return Error("MESHFIT_UNRECOGNIZED").with("triangles", double(unlabeled));
        for (int i = 0; i < n; ++i) {
            if (regionOf[size_t(i)] >= 0) continue;
            Seg s;
            s.surface.kind = Kind::Plane;
            s.surface.point = t.centroid[size_t(i)];
            s.surface.dir = t.normal[size_t(i)];
            s.tris = {i};
            s.mesh = true;
            regionOf[size_t(i)] = int(regions.size());
            regions.push_back(std::move(s));
        }
    }
    std::vector<Seg> out;
    for (auto& r : regions) {
        if (r.tris.empty()) continue;
        std::sort(r.tris.begin(), r.tris.end());
        if (r.mesh || r.surface.kind == Kind::Other) {
            out.push_back(std::move(r));
            continue;
        }
        auto f = refineSurface(r.surface, pointsOf(t, r.tris));
        if (f.ok && f.maxDev <= c.eps) r.surface = f.surface;
        r.surface = canonical(r.surface);
        r.sign = facetSign(c, r.surface, r.tris.front());
        out.push_back(std::move(r));
    }
    std::sort(out.begin(), out.end(), [](const Seg& a, const Seg& b) { return a.tris.front() < b.tris.front(); });
    return out;
}

}
