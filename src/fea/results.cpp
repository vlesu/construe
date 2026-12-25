// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "fea/fea_internal.h"

#include <algorithm>
#include <limits>
#include <cmath>

namespace construe::fea {

double nodeValue(const Model& model, const Solution& s, int part, int node, Quantity q) {
    const auto& pr = s.parts[size_t(part)];
    const Vec3& u = pr.displacement[size_t(node)];
    const auto& st = pr.stress[size_t(node)];
    switch (q) {
    case Quantity::Displacement: return u.norm();
    case Quantity::DisplacementX: return u.x();
    case Quantity::DisplacementY: return u.y();
    case Quantity::DisplacementZ: return u.z();
    case Quantity::VonMises: return detail::vonMises(st);
    case Quantity::Principal1: return detail::principal(st)[0];
    case Quantity::Principal2: return detail::principal(st)[1];
    case Quantity::Principal3: return detail::principal(st)[2];
    case Quantity::StressXX: return st[0];
    case Quantity::StressYY: return st[1];
    case Quantity::StressZZ: return st[2];
    case Quantity::StressXY: return st[3];
    case Quantity::StressYZ: return st[4];
    case Quantity::StressZX: return st[5];
    case Quantity::Safety: {
        const double y = model.parts[size_t(part)].material.yieldStrength;
        if (!(y > 0)) return std::numeric_limits<double>::infinity();
        const double vm = detail::vonMises(st);
        return vm > 0 ? std::min(y / vm, detail::FEA_SAFETY_INF) : detail::FEA_SAFETY_INF;
    }
    }
    return 0;
}

namespace {

bool barycentric(const std::array<Point3, 4>& c, const Point3& p, double L[4]) {
    Eigen::Matrix3d A;
    A.col(0) = c[1] - c[0], A.col(1) = c[2] - c[0], A.col(2) = c[3] - c[0];
    const double det = A.determinant();
    if (!(std::fabs(det) > 0)) return false;
    const Eigen::Vector3d x = A.inverse() * Eigen::Vector3d(p - c[0]);
    L[1] = x(0), L[2] = x(1), L[3] = x(2), L[0] = 1 - x(0) - x(1) - x(2);
    return true;
}

}

Result<Probe> probe(const Model& model, const Solution& s, const Point3& p, Quantity q) {
    for (size_t part = 0; part < model.parts.size(); ++part) {
        const auto& mesh = model.parts[part].mesh;
        Point3 lo = Point3::Constant(1e300), hi = Point3::Constant(-1e300);
        for (const auto& x : mesh.nodes) lo = lo.cwiseMin(x), hi = hi.cwiseMax(x);
        const double tol = 1e-6 * std::max((hi - lo).norm(), 1e-9);
        if ((p - lo).minCoeff() < -tol * 1e3 || (hi - p).minCoeff() < -tol * 1e3) continue;
        for (const auto& t : mesh.tets) {
            const std::array<Point3, 4> c = {mesh.nodes[size_t(t[0])], mesh.nodes[size_t(t[1])], mesh.nodes[size_t(t[2])], mesh.nodes[size_t(t[3])]};
            double L[4];
            if (!barycentric(c, p, L)) continue;
            const double edge = (c[1] - c[0]).norm();
            const double lt = tol / std::max(edge, 1e-12);
            if (L[0] < -lt || L[1] < -lt || L[2] < -lt || L[3] < -lt) continue;
            double N[10], dN[10][3];
            detail::tetShape(L[1], L[2], L[3], N, dN);
            double v = 0;
            for (int a = 0; a < 10; ++a) v += N[a] * nodeValue(model, s, int(part), t[size_t(a)], q);
            return Probe{v, int(part)};
        }
    }
    return Error("FEA_POINT_OUTSIDE");
}

std::vector<SectionTriangle> section(const Model& model, const Solution& s, const Point3& point, const Vec3& normal, Quantity q) {
    std::vector<SectionTriangle> out;
    if (!(normal.norm() > 0)) return out;
    const Vec3 nrm = normal.normalized();
    for (size_t part = 0; part < model.parts.size(); ++part) {
        const auto& mesh = model.parts[part].mesh;
        for (const auto& t : mesh.tets) {
            Point3 c[4];
            double d[4], v[4];
            int pos = 0, neg = 0;
            for (int a = 0; a < 4; ++a) {
                c[a] = mesh.nodes[size_t(t[size_t(a)])];
                d[a] = (c[a] - point).dot(nrm);
                v[a] = nodeValue(model, s, int(part), t[size_t(a)], q);
                pos += d[a] > 0, neg += d[a] <= 0;
            }
            if (pos == 0 || neg == 0) continue;
            std::vector<std::pair<Point3, double>> cut;
            static const int E[6][2] = {{0, 1}, {0, 2}, {0, 3}, {1, 2}, {1, 3}, {2, 3}};
            for (const auto& e : E) {
                const int i = e[0], j = e[1];
                if ((d[i] > 0) == (d[j] > 0)) continue;
                const double w = d[i] / (d[i] - d[j]);
                cut.push_back({c[i] + (c[j] - c[i]) * w, v[i] + (v[j] - v[i]) * w});
            }
            if (cut.size() == 3) {
                out.push_back({{cut[0].first, cut[1].first, cut[2].first}, {cut[0].second, cut[1].second, cut[2].second}, int(part)});
            } else if (cut.size() == 4) {
                Point3 m = Point3::Zero();
                for (const auto& x : cut) m += x.first;
                m /= 4;
                const Vec3 ax = (cut[0].first - m).normalized(), ay = nrm.cross(ax);
                std::sort(cut.begin(), cut.end(), [&](const auto& a, const auto& b) {
                    return std::atan2((a.first - m).dot(ay), (a.first - m).dot(ax)) < std::atan2((b.first - m).dot(ay), (b.first - m).dot(ax));
                });
                out.push_back({{cut[0].first, cut[1].first, cut[2].first}, {cut[0].second, cut[1].second, cut[2].second}, int(part)});
                out.push_back({{cut[0].first, cut[2].first, cut[3].first}, {cut[0].second, cut[2].second, cut[3].second}, int(part)});
            }
        }
    }
    return out;
}

bool converged(const std::vector<ConvergenceRow>& rows) {
    if (rows.size() < 2) return false;
    const auto& a = rows[rows.size() - 2];
    const auto& b = rows.back();
    auto close = [](double x, double y) {
        const double m = std::max(std::fabs(x), std::fabs(y));
        return m == 0 || std::fabs(x - y) <= detail::FEA_CONVERGENCE_TOL * m;
    };
    if (!close(a.maxVonMises, b.maxVonMises) || !close(a.maxDisplacement, b.maxDisplacement)) return false;
    for (size_t i = 0; i < std::min(a.probes.size(), b.probes.size()); ++i)
        if (!close(a.probes[i], b.probes[i])) return false;
    return true;
}

}
