// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen_assembly/motion.h"
#include "regen_assembly/assembly_solve.h"
#include "regen/part_model.h"
#include "kernel/kernel.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <memory>
#include <mutex>
#include <set>

namespace construe::regen {

namespace {

using V3 = Eigen::Vector3d;

struct Tri {
    std::array<V3, 3> v;
    V3 lo, hi;
};

struct Mesh {
    std::vector<Tri> tris;
    struct Node {
        V3 lo, hi;
        int left = -1, right = -1, first = 0, count = 0;
    };
    std::vector<Node> nodes;
    V3 lo = V3::Constant(1e300), hi = V3::Constant(-1e300);
};

void build(Mesh& m, int node, int first, int count) {
    Mesh::Node n;
    n.lo = V3::Constant(1e300), n.hi = V3::Constant(-1e300);
    for (int i = first; i < first + count; ++i) n.lo = n.lo.cwiseMin(m.tris[size_t(i)].lo), n.hi = n.hi.cwiseMax(m.tris[size_t(i)].hi);
    n.first = first, n.count = count;
    m.nodes[size_t(node)] = n;
    if (count <= 8) return;
    int axis = 0;
    const V3 ext = n.hi - n.lo;
    if (ext.y() > ext[axis]) axis = 1;
    if (ext.z() > ext[axis]) axis = 2;
    const int mid = first + count / 2;
    std::nth_element(m.tris.begin() + first, m.tris.begin() + mid, m.tris.begin() + first + count,
                     [axis](const Tri& a, const Tri& b) { return a.lo[axis] + a.hi[axis] < b.lo[axis] + b.hi[axis]; });
    const int l = int(m.nodes.size());
    m.nodes.emplace_back();
    m.nodes.emplace_back();
    m.nodes[size_t(node)].left = l, m.nodes[size_t(node)].right = l + 1;
    build(m, l, first, mid - first);
    build(m, l + 1, mid, first + count - mid);
}

std::shared_ptr<const Mesh> meshOf(const kernel::Kernel& k, const kernel::Shape& s) {
    auto m = std::make_shared<Mesh>();
    auto t = kernel::tessellation(k).tessellate(s, kernel::TessParams(COLLISION_TOL / 4, 0.1));
    if (!t) return m;
    for (const auto& f : t->faces) {
        const size_t nv = f.positions.size() / 3;
        std::vector<V3> p(nv), n(nv);
        for (size_t i = 0; i < nv; ++i) {
            p[i] = V3(f.positions[3 * i], f.positions[3 * i + 1], f.positions[3 * i + 2]);
            n[i] = f.normals.size() == f.positions.size() ? V3(f.normals[3 * i], f.normals[3 * i + 1], f.normals[3 * i + 2]) : V3::Zero();
            if (n[i].norm() > 0) n[i].normalize();
        }
        for (size_t i = 0; i + 2 < f.triangles.size(); i += 3) {
            Tri tr;
            for (int c = 0; c < 3; ++c) {
                const size_t vi = f.triangles[i + size_t(c)];
                tr.v[size_t(c)] = p[vi] - n[vi] * (COLLISION_TOL / 2);
            }
            tr.lo = tr.v[0].cwiseMin(tr.v[1]).cwiseMin(tr.v[2]);
            tr.hi = tr.v[0].cwiseMax(tr.v[1]).cwiseMax(tr.v[2]);
            m->lo = m->lo.cwiseMin(tr.lo), m->hi = m->hi.cwiseMax(tr.hi);
            m->tris.push_back(tr);
        }
    }
    if (m->tris.empty()) return m;
    m->nodes.emplace_back();
    build(*m, 0, 0, int(m->tris.size()));
    return m;
}

std::shared_ptr<const Mesh> cachedMesh(const kernel::Kernel& k, const std::shared_ptr<const PartState>& owner, size_t body) {
    struct Entry {
        std::weak_ptr<const PartState> owner;
        std::shared_ptr<const Mesh> mesh;
    };
    static std::mutex mu;
    static std::map<std::pair<const PartState*, size_t>, Entry> cache;
    const auto key = std::make_pair(owner.get(), body);
    {
        std::lock_guard<std::mutex> g(mu);
        for (auto it = cache.begin(); it != cache.end();) it = it->second.owner.expired() ? cache.erase(it) : std::next(it);
        if (auto it = cache.find(key); it != cache.end() && it->second.owner.lock() == owner) return it->second.mesh;
    }
    auto m = meshOf(k, owner->bodies[body].shape);
    std::lock_guard<std::mutex> g(mu);
    cache[key] = {owner, m};
    return m;
}

constexpr double COLLISION_SEPARATION = COLLISION_TOL / 1000;

bool trianglesCross(const std::array<V3, 3>& a, const std::array<V3, 3>& b) {
    auto project = [](const std::array<V3, 3>& t, const V3& ax, double& lo, double& hi) {
        lo = hi = t[0].dot(ax);
        for (int i = 1; i < 3; ++i) {
            const double d = t[size_t(i)].dot(ax);
            lo = std::min(lo, d), hi = std::max(hi, d);
        }
    };
    auto separated = [&](const V3& ax) {
        if (ax.squaredNorm() < 1e-24) return false;
        double a0, a1, b0, b1;
        project(a, ax, a0, a1);
        project(b, ax, b0, b1);
        const double e = COLLISION_SEPARATION * ax.norm();
        return a1 < b0 + e || b1 < a0 + e;
    };
    const V3 na = (a[1] - a[0]).cross(a[2] - a[0]), nb = (b[1] - b[0]).cross(b[2] - b[0]);
    if (separated(na) || separated(nb)) return false;
    if (na.cross(nb).squaredNorm() < 1e-18 * na.squaredNorm() * nb.squaredNorm()) return false;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            if (separated((a[size_t((i + 1) % 3)] - a[size_t(i)]).cross(b[size_t((j + 1) % 3)] - b[size_t(j)]))) return false;
    return true;
}

bool boxes(const V3& alo, const V3& ahi, const V3& blo, const V3& bhi) {
    return (alo.array() <= bhi.array()).all() && (blo.array() <= ahi.array()).all();
}

std::optional<V3> crossing(const Mesh& a, const Mesh& b, const Motion3& M, V3& lo, V3& hi) {
    if (a.tris.empty() || b.tris.empty()) return std::nullopt;
    std::optional<V3> first;
    lo = V3::Constant(1e300), hi = V3::Constant(-1e300);
    int found = 0;
    for (const Tri& tb : b.tris) {
        Tri t;
        for (int c = 0; c < 3; ++c) t.v[size_t(c)] = M.apply(tb.v[size_t(c)]);
        t.lo = t.v[0].cwiseMin(t.v[1]).cwiseMin(t.v[2]);
        t.hi = t.v[0].cwiseMax(t.v[1]).cwiseMax(t.v[2]);
        if (!boxes(t.lo, t.hi, a.lo, a.hi)) continue;
        std::vector<int> stack{0};
        while (!stack.empty()) {
            const auto& n = a.nodes[size_t(stack.back())];
            stack.pop_back();
            if (!boxes(t.lo, t.hi, n.lo, n.hi)) continue;
            if (n.left >= 0) {
                stack.push_back(n.left), stack.push_back(n.right);
                continue;
            }
            for (int i = n.first; i < n.first + n.count; ++i)
                if (trianglesCross(a.tris[size_t(i)].v, t.v)) {
                    const V3 c = (t.v[0] + t.v[1] + t.v[2]) / 3;
                    if (!first) first = c;
                    lo = lo.cwiseMin(t.lo), hi = hi.cwiseMax(t.hi);
                    if (++found > 64) return first;
                }
        }
    }
    return first;
}

bool inside(const Mesh& m, const V3& p) {
    if (!boxes(p, p, m.lo, m.hi)) return false;
    const V3 d = V3(0.5773502691896258, 0.5773502691896257, 0.5773502691896259);
    int hits = 0;
    for (const Tri& t : m.tris) {
        const V3 e1 = t.v[1] - t.v[0], e2 = t.v[2] - t.v[0], h = d.cross(e2);
        const double a = e1.dot(h);
        if (std::abs(a) < 1e-14) continue;
        const V3 s = p - t.v[0];
        const double u = s.dot(h) / a;
        if (u < 0 || u > 1) continue;
        const V3 q = s.cross(e1);
        const double v = d.dot(q) / a;
        if (v < 0 || u + v > 1) continue;
        if (e2.dot(q) / a > 0) ++hits;
    }
    return hits % 2 == 1;
}

struct PlacedBody {
    std::string path;
    Motion3 world;
    std::shared_ptr<const Mesh> mesh;
    const PartState* state = nullptr;
};

bool threadPair(const PlacedBody& a, const PlacedBody& b) {
    for (const auto& ta : a.state->threads)
        for (const auto& tb : b.state->threads) {
            if (ta.internal == tb.internal || std::abs(ta.d - tb.d) > COLLISION_TOL) continue;
            const Vec3 da = a.world.applyDir(ta.dir).normalized(), db = b.world.applyDir(tb.dir).normalized();
            if (std::abs(da.dot(db)) < 1 - 1e-6) continue;
            const Vec3 ob = b.world.apply(tb.origin) - a.world.apply(ta.origin);
            if ((ob - ob.dot(da) * da).norm() <= COLLISION_TOL) return true;
        }
    return false;
}

}

std::vector<CollisionPair> findCollisions(const kernel::Kernel& k, const AssemblyState& st, const CollisionSettings& cs) {
    std::vector<CollisionPair> out;
    if (cs.off) return out;
    std::vector<PlacedBody> bodies;
    for (const auto& e : st.instances) {
        if (!e.state || e.suppressed || e.error || e.kind != "part") continue;
        if (!cs.only.empty() && std::none_of(cs.only.begin(), cs.only.end(), [&](const std::string& p) {
                return e.path == p || e.path.rfind(p + "/", 0) == 0;
            }))
            continue;
        for (size_t b = 0; b < e.state->bodies.size(); ++b) bodies.push_back({e.path, e.world, cachedMesh(k, e.state, b), e.state.get()});
    }
    auto excluded = [&](const std::string& a, const std::string& b) {
        for (const auto& p : cs.excluded)
            if ((p[0] == a && p[1] == b) || (p[0] == b && p[1] == a)) return true;
        return false;
    };
    std::set<std::pair<std::string, std::string>> seen;
    for (size_t i = 0; i < bodies.size(); ++i)
        for (size_t j = i + 1; j < bodies.size(); ++j) {
            const PlacedBody &A = bodies[i], &B = bodies[j];
            if (A.path == B.path || excluded(A.path, B.path) || threadPair(A, B)) continue;
            const auto key = std::minmax(A.path, B.path);
            if (seen.count(key)) continue;
            Motion3 Ainv;
            Ainv.R = A.world.R.transpose();
            Ainv.t = -(Ainv.R * A.world.t);
            const Motion3 M = Ainv * B.world;
            V3 lo, hi;
            std::optional<V3> p = crossing(*A.mesh, *B.mesh, M, lo, hi);
            if (!p && !A.mesh->tris.empty() && !B.mesh->tris.empty()) {
                const V3 pb = M.apply(B.mesh->tris[0].v[0]);
                Motion3 Minv;
                Minv.R = M.R.transpose();
                Minv.t = -(Minv.R * M.t);
                const V3 pa = Minv.apply(A.mesh->tris[0].v[0]);
                if (inside(*A.mesh, pb)) p = pb, lo = hi = pb;
                else if (inside(*B.mesh, pa)) p = M.apply(pa), lo = hi = *p;
            }
            if (!p) continue;
            seen.insert(key);
            CollisionPair c;
            c.pair = {key.first, key.second};
            c.point = A.world.apply(*p);
            c.boxMin = A.world.apply(lo).cwiseMin(A.world.apply(hi));
            c.boxMax = A.world.apply(lo).cwiseMax(A.world.apply(hi));
            out.push_back(c);
        }
    std::sort(out.begin(), out.end(), [](const CollisionPair& a, const CollisionPair& b) { return a.pair < b.pair; });
    return out;
}

}
