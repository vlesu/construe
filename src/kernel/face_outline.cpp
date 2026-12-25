// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "kernel/algorithms.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "kernel/queries.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <map>
#include <optional>
#include <tuple>

namespace construe::kernel {

namespace {

using Field = std::function<std::optional<double>(const Point3&, const Vec3&)>;

std::vector<std::vector<Point3>> zeroLines(const Kernel& k, const Shape& s, int face, const Field& fn) {
    std::vector<std::vector<Point3>> out;
    auto ev = geometry(k).faceEvaluator(s, face);
    if (!ev || !*ev || (*ev)->dim != 2) return out;
    const GeometryEvaluator& g = **ev;
    constexpr int M = KERNEL_OUTLINE_MARGIN, N = KERNEL_OUTLINE_GRID + 2 * M;
    auto prmAt = [&](double i, double j) {
        return std::array<double, 2>{g.lo[0] + (g.hi[0] - g.lo[0]) * (i - M) / KERNEL_OUTLINE_GRID,
                                     g.lo[1] + (g.hi[1] - g.lo[1]) * (j - M) / KERNEL_OUTLINE_GRID};
    };
    auto value = [&](const std::array<double, 2>& prm, Point3* at) -> std::optional<double> {
        Point3 p;
        std::array<Vec3, 2> d1;
        std::array<Vec3, 3> d2;
        if (!g.eval(prm.data(), p, d1, d2)) return std::nullopt;
        const Vec3 nn = d1[0].cross(d1[1]);
        if (nn.norm() <= 0) return std::nullopt;
        if (at) *at = p;
        return fn(p, g.orient * nn.normalized());
    };
    std::vector<std::optional<double>> f((N + 1) * (N + 1));
    for (int i = 0; i <= N; ++i)
        for (int j = 0; j <= N; ++j) f[size_t(i * (N + 1) + j)] = value(prmAt(i, j), nullptr);
    auto F = [&](int i, int j) { return f[size_t(i * (N + 1) + j)]; };
    using Key = std::tuple<int, int, int>;
    std::map<Key, std::optional<Point3>> points;
    auto crossing = [&](int i, int j, int dir) -> std::optional<Key> {
        const int i2 = i + (dir == 0), j2 = j + (dir == 1);
        const auto a = F(i, j), b = F(i2, j2);
        if (!a || !b || (*a > 0) == (*b > 0)) return std::nullopt;
        const Key key{i, j, dir};
        if (!points.count(key)) {
            double t0 = 0, t1 = 1, f0 = *a;
            for (int it = 0; it < KERNEL_OUTLINE_REFINE; ++it) {
                const double tm = (t0 + t1) / 2;
                const auto fm = value(prmAt(i + tm * (dir == 0), j + tm * (dir == 1)), nullptr);
                if (!fm) break;
                if ((*fm > 0) == (f0 > 0)) t0 = tm, f0 = *fm;
                else t1 = tm;
            }
            const double t = (t0 + t1) / 2;
            Point3 p;
            const auto v = value(prmAt(i + t * (dir == 0), j + t * (dir == 1)), &p);
            points[key] = v && geometry(k).distanceToFace(s, face, p) <= KERNEL_OUTLINE_TOL ? std::optional<Point3>(p) : std::nullopt;
        }
        return key;
    };
    std::vector<std::pair<Key, Key>> segs;
    for (int i = 0; i < N; ++i)
        for (int j = 0; j < N; ++j) {
            std::vector<Key> c;
            for (const auto& e : {crossing(i, j, 0), crossing(i + 1, j, 1), crossing(i, j + 1, 0), crossing(i, j, 1)})
                if (e) c.push_back(*e);
            for (size_t q = 0; q + 1 < c.size(); q += 2) segs.emplace_back(c[q], c[q + 1]);
        }
    std::multimap<Key, size_t> at;
    for (size_t q = 0; q < segs.size(); ++q) at.emplace(segs[q].first, q), at.emplace(segs[q].second, q);
    std::vector<bool> used(segs.size(), false);
    auto ok = [&](const Key& key) { return points[key].has_value(); };
    for (size_t q0 = 0; q0 < segs.size(); ++q0) {
        if (used[q0] || !ok(segs[q0].first) || !ok(segs[q0].second)) continue;
        std::vector<Key> line{segs[q0].first, segs[q0].second};
        used[q0] = true;
        for (int end = 0; end < 2; ++end) {
            for (bool grew = true; grew;) {
                grew = false;
                const Key tip = line.back();
                auto [lo, hi] = at.equal_range(tip);
                for (auto it = lo; it != hi; ++it) {
                    const size_t q = it->second;
                    if (used[q]) continue;
                    const Key next = segs[q].first == tip ? segs[q].second : segs[q].first;
                    if (!ok(next)) continue;
                    used[q] = true;
                    line.push_back(next);
                    grew = true;
                    break;
                }
            }
            std::reverse(line.begin(), line.end());
        }
        std::vector<Point3> pl;
        for (const auto& key : line) pl.push_back(*points[key]);
        if (pl.size() >= 2) out.push_back(std::move(pl));
    }
    return out;
}

}

std::vector<std::vector<Point3>> faceSilhouette(const Kernel& k, const Shape& s, int face, const Vec3& d) {
    const Vec3 dn = d.normalized();
    return zeroLines(k, s, face, [&](const Point3&, const Vec3& nrm) { return std::optional<double>(nrm.dot(dn)); });
}

std::vector<std::vector<Point3>> facePlaneSection(const Kernel& k, const Shape& s, int face, const Point3& O, const Vec3& n) {
    const Vec3 nn = n.normalized();
    return zeroLines(k, s, face, [&](const Point3& p, const Vec3&) { return std::optional<double>((p - O).dot(nn)); });
}

}
