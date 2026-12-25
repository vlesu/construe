// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "kernel/algorithms.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_topology.h"
#include "kernel/queries.h"
#include "kernel/shape.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <numeric>

namespace construe::kernel {

CanonicalTopology canonicalTopology(const Kernel& k, const Shape& s) {
    CanonicalTopology ct;
    const Counts raw = kernel::topology(k).counts(s);
    std::vector<bool> seam(raw.edges, false), essential(raw.vertices, false);
    for (int e = 0; e < raw.edges; ++e) {
        const auto [f1, f2] = kernel::topology(k).edgeFaces(s, e);
        if (f1 == f2) {
            seam[e] = true;
            ct.seams.push_back(e);
        }
    }
    for (int v = 0; v < raw.vertices; ++v)
        if (kernel::topology(k).vertexFaces(s, v).size() >= 3) {
            essential[v] = true;
            ct.essentialVertices.push_back(v);
        }
    for (int v = 0; v < raw.vertices; ++v) {
        if (essential[v]) continue;
        const std::vector<int> es = kernel::topology(k).vertexEdges(s, v);
        bool allOpenSeams = !es.empty();
        for (int e : es) allOpenSeams = allOpenSeams && seam[e] && kernel::topology(k).edgeVertices(s, e).first != kernel::topology(k).edgeVertices(s, e).second;
        if (!allOpenSeams) continue;
        bool curved = false;
        for (int f : kernel::topology(k).vertexFaces(s, v)) curved = curved || kernel::geometry(k).faceSurface(s, f).kind != SurfaceInfo::Kind::Plane;
        if (curved) ct.specialVertices.push_back(v);
    }
    std::vector<int> parent(raw.edges);
    std::iota(parent.begin(), parent.end(), 0);
    std::function<int(int)> find = [&](int x) { return parent[x] == x ? x : parent[x] = find(parent[x]); };
    for (int v = 0; v < raw.vertices; ++v) {
        if (essential[v]) continue;
        std::vector<int> es;
        for (int e : kernel::topology(k).vertexEdges(s, v))
            if (!seam[e]) es.push_back(e);
        for (size_t i = 0; i + 1 < es.size(); ++i)
            for (size_t j = i + 1; j < es.size(); ++j)
                if (kernel::topology(k).edgeFaces(s, es[i]) == kernel::topology(k).edgeFaces(s, es[j])) {
                    const int a = find(es[i]), b = find(es[j]);
                    if (a != b) parent[std::max(a, b)] = std::min(a, b);
                }
    }
    std::map<int, LogicalEdge> groups;
    for (int e = 0; e < raw.edges; ++e) {
        if (seam[e]) continue;
        LogicalEdge& le = groups[find(e)];
        le.edges.push_back(e);
        le.faces = kernel::topology(k).edgeFaces(s, e);
    }
    for (auto& [root, le] : groups) {
        std::sort(le.edges.begin(), le.edges.end());
        std::map<int, int> count;
        for (int e : le.edges) {
            const auto [v1, v2] = kernel::topology(k).edgeVertices(s, e);
            ++count[v1];
            ++count[v2];
        }
        for (const auto& [v, c] : count)
            if (essential[v] && c == 1) le.ends.push_back(v);
        if (le.ends.size() != 2) le.ends.clear();
        ct.logicalEdges.push_back(le);
    }
    std::sort(ct.logicalEdges.begin(), ct.logicalEdges.end(),
              [](const LogicalEdge& a, const LogicalEdge& b) { return a.edges.front() < b.edges.front(); });
    ct.counts = {raw.solids, raw.faces, static_cast<int>(ct.logicalEdges.size()),
                 static_cast<int>(ct.essentialVertices.size())};
    return ct;
}

std::vector<int> chainOrder(const LogicalEdge& L, const std::function<std::pair<int, int>(int)>& edgeVertices) {
    if (L.edges.size() <= 1) return L.edges;
    std::vector<int> out;
    std::vector<bool> used(L.edges.size(), false);
    size_t first = 0;
    int v = -1;
    if (L.ends.size() == 2) {
        bool found = false;
        for (size_t i = 0; i < L.edges.size() && !found; ++i) {
            const auto [a, b] = edgeVertices(L.edges[i]);
            if (a == L.ends[0] || b == L.ends[0]) first = i, v = a == L.ends[0] ? b : a, found = true;
        }
        if (!found) return {};
    } else {
        v = edgeVertices(L.edges[0]).second;
    }
    used[first] = true;
    out.push_back(L.edges[first]);
    while (out.size() < L.edges.size()) {
        size_t next = L.edges.size();
        for (size_t i = 0; i < L.edges.size() && next == L.edges.size(); ++i) {
            if (used[i]) continue;
            const auto [a, b] = edgeVertices(L.edges[i]);
            if (a == v || b == v) next = i, v = a == v ? b : a;
        }
        if (next == L.edges.size()) return {};
        used[next] = true;
        out.push_back(L.edges[next]);
    }
    return out;
}

std::vector<int> chainOrder(const Kernel& k, const Shape& s, const LogicalEdge& L) {
    return chainOrder(L, [&](int e) { return kernel::topology(k).edgeVertices(s, e); });
}

Point3 logicalEdgeKey(const Kernel& k, const Shape& s, const LogicalEdge& e) {
    Point3 sum = Point3::Zero();
    double len = 0;
    for (int x : e.edges) {
        const double l = kernel::measure(k).edgeLength(s, x);
        sum += l * kernel::measure(k).edgeCentroid(s, x);
        len += l;
    }
    return len > 0 ? Point3(sum / len) : sum;
}

Vec3 seamDirection(const Vec3& d) {
    const Vec3 n = d.normalized();
    Vec3 a = Vec3::UnitX();
    if (std::abs(n.x()) > std::abs(n.y()) && std::abs(n.x()) > std::abs(n.z())) a = Vec3::UnitY();
    else if (std::abs(n.y()) >= std::abs(n.z()) && std::abs(n.y()) >= std::abs(n.x())) a = Vec3::UnitZ();
    return (a - a.dot(n) * n).normalized();
}

}
