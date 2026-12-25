// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "meshfit/meshfit_internal.h"

#include <Eigen/Dense>

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <vector>

namespace construe::meshfit {

double estimateNoise(const Topo& topo) {
    const Mesh& m = *topo.mesh;
    const size_t nv = m.vertices.size();
    if (nv == 0) return 0;
    std::vector<std::vector<int>> vtris(nv);
    for (size_t t = 0; t < m.triangles.size(); ++t)
        for (uint32_t v : m.triangles[t]) vtris[v].push_back(int(t));
    const double cosFlat = std::cos(MESHFIT_NOISE_FLAT_ANGLE);
    const size_t step = std::max<size_t>(1, nv / MESHFIT_NOISE_SAMPLES);
    std::vector<double> devs, corrs, ratios;
    for (size_t v0 = 0; v0 < nv; v0 += step) {
        std::set<int> tris(vtris[v0].begin(), vtris[v0].end());
        std::set<uint32_t> ring;
        for (int t : tris)
            for (uint32_t v : m.triangles[size_t(t)]) ring.insert(v);
        for (uint32_t v : ring) tris.insert(vtris[v].begin(), vtris[v].end());
        Vec3 n = Vec3::Zero();
        for (int t : tris) n += topo.area[size_t(t)] * topo.normal[size_t(t)];
        if (!(n.norm() > 0)) continue;
        n.normalize();
        bool flat = true;
        for (int t : tris) flat = flat && topo.normal[size_t(t)].dot(n) >= cosFlat;
        if (!flat) continue;
        std::set<uint32_t> pts;
        for (int t : tris)
            for (uint32_t v : m.triangles[size_t(t)]) pts.insert(v);
        if (pts.size() < MESHFIT_NOISE_MIN_POINTS) continue;
        Point3 c = Point3::Zero();
        for (uint32_t v : pts) c += m.vertices[v];
        c /= double(pts.size());
        const Vec3 e1 = n.cross(std::abs(n.x()) < 0.9 ? Vec3::UnitX() : Vec3::UnitY()).normalized(), e2 = n.cross(e1);
        double r = 0;
        for (uint32_t v : pts) r = std::max(r, (m.vertices[v] - c).norm());
        if (!(r > 0)) continue;
        Eigen::MatrixXd A(Eigen::Index(pts.size()), 6);
        Eigen::VectorXd z(Eigen::Index(pts.size()));
        Eigen::Index i = 0;
        std::map<uint32_t, Eigen::Index> row;
        for (uint32_t v : pts) {
            row[v] = i;
            const Vec3 d = m.vertices[v] - c;
            const double x = d.dot(e1) / r, y = d.dot(e2) / r;
            A.row(i) << x * x, x * y, y * y, x, y, 1;
            z(i++) = d.dot(n);
        }
        const Eigen::VectorXd q = A.colPivHouseholderQr().solve(z);
        const Eigen::VectorXd res = A * q - z;
        double num = 0, den = 0;
        for (int t : tris) {
            const auto& tr = m.triangles[size_t(t)];
            for (int k = 0; k < 3; ++k) {
                const double a = res(row[tr[size_t(k)]]), b = res(row[tr[size_t((k + 1) % 3)]]);
                num += a * b, den += (a * a + b * b) / 2;
            }
        }
        const double sq = std::sqrt(res.squaredNorm() / double(pts.size() - 6));
        devs.push_back(sq);
        if (!(sq > MESHFIT_QUANT_REL * topo.maxCoord)) continue;
        corrs.push_back(den > 0 ? num / den : 0.0);
        if (pts.size() >= MESHFIT_NOISE_MIN_CUBIC_POINTS) {
            Eigen::MatrixXd C(A.rows(), 15);
            for (Eigen::Index k = 0; k < A.rows(); ++k) {
                const double x = A(k, 3), y = A(k, 4);
                C.row(k) << A.row(k), x * x * x, x * x * y, x * y * y, y * y * y, x * x * x * x, x * x * x * y, x * x * y * y,
                    x * y * y * y, y * y * y * y;
            }
            const Eigen::VectorXd rc = C * C.colPivHouseholderQr().solve(z) - z;
            ratios.push_back(std::sqrt(rc.squaredNorm() / double(pts.size() - 15)) / sq);
        }
    }
    if (devs.size() < MESHFIT_NOISE_MIN_PATCHES || corrs.empty()) return 0;
    auto median = [](std::vector<double>& v) {
        std::nth_element(v.begin(), v.begin() + std::ptrdiff_t(v.size() / 2), v.end());
        return v[v.size() / 2];
    };
    if (ratios.size() >= MESHFIT_NOISE_MIN_PATCHES) {
        if (median(ratios) < MESHFIT_NOISE_MIN_CUBIC_RATIO) return 0;
    } else if (median(corrs) > MESHFIT_NOISE_MAX_CORR) {
        return 0;
    }
    std::sort(devs.begin(), devs.end());
    return devs[size_t(MESHFIT_NOISE_QUANTILE * double(devs.size() - 1))];
}

}
