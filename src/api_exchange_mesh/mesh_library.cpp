// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_exchange_mesh/mesh_library.h"

#include "kernel/kernel_mass.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_tessellation.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace construe::api_exchange_mesh {

namespace {

struct MeshMass {
    double volume = 0;
    Point3 centroid = Point3::Zero();
    Eigen::Matrix3d inertia = Eigen::Matrix3d::Zero();
};

MeshMass meshMass(const meshfit::Mesh& m) {
    MeshMass out;
    Eigen::Matrix3d second = Eigen::Matrix3d::Zero();
    Vec3 first = Vec3::Zero();
    for (const auto& t : m.triangles) {
        const Vec3 a = m.vertices[t[0]], b = m.vertices[t[1]], c = m.vertices[t[2]];
        const double v = a.dot(b.cross(c)) / 6;
        out.volume += v;
        first += v * (a + b + c) / 4;
        const Vec3 s = a + b + c;
        second += v / 20 * (a * a.transpose() + b * b.transpose() + c * c.transpose() + s * s.transpose());
    }
    if (!(out.volume > 0)) return out;
    out.centroid = first / out.volume;
    const Eigen::Matrix3d C = second - out.volume * out.centroid * out.centroid.transpose();
    out.inertia = C.trace() * Eigen::Matrix3d::Identity() - C;
    return out;
}

double pointTriangle(const Vec3& p, const Vec3& a, const Vec3& b, const Vec3& c) {
    const Vec3 ab = b - a, ac = c - a, ap = p - a;
    const double d1 = ab.dot(ap), d2 = ac.dot(ap);
    if (d1 <= 0 && d2 <= 0) return ap.norm();
    const Vec3 bp = p - b;
    const double d3 = ab.dot(bp), d4 = ac.dot(bp);
    if (d3 >= 0 && d4 <= d3) return bp.norm();
    const double vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) return (p - (a + d1 / (d1 - d3) * ab)).norm();
    const Vec3 cp = p - c;
    const double d5 = ab.dot(cp), d6 = ac.dot(cp);
    if (d6 >= 0 && d5 <= d6) return cp.norm();
    const double vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) return (p - (a + d2 / (d2 - d6) * ac)).norm();
    const double va = d3 * d6 - d5 * d4;
    if (va <= 0 && (d4 - d3) >= 0 && (d5 - d6) >= 0) return (p - (b + (d4 - d3) / ((d4 - d3) + (d5 - d6)) * (c - b))).norm();
    const double den = 1 / (va + vb + vc);
    return (p - (a + ab * (vb * den) + ac * (vc * den))).norm();
}

kernel::Motion motionOf(const Eigen::Matrix3d& R, const Vec3& t) {
    kernel::Motion m;
    for (int i = 0; i < 9; ++i) m.r[size_t(i)] = R(i / 3, i % 3);
    m.t = t;
    return m;
}

}

struct MeshLibraryRecognizer::RowData {
    kernel::Shape body;
    kernel::MassProperties mass;
    api_library::PrincipalFrame frame;
    std::vector<std::array<Vec3, 3>> triangles;
};

MeshLibraryRecognizer::MeshLibraryRecognizer(const kernel::Kernel& k, std::shared_ptr<const library::Catalog> catalog,
                                             library::StandardFilter standards)
    : k_(k), candidates_(k, std::move(catalog), standards) {}

const MeshLibraryRecognizer::RowData* MeshLibraryRecognizer::rowData(const library::Package& p, const std::string& row,
                                                                     const Cancel* cancel) {
    const std::string key = p.description.id + "#" + row;
    auto it = rows_.find(key);
    if (it == rows_.end()) {
        std::shared_ptr<RowData> d;
        if (const kernel::Shape* body = candidates_.rowBody(p, row, cancel)) {
            auto r = std::make_shared<RowData>();
            r->body = *body;
            r->mass = kernel::mass(k_).massProperties(*body);
            const auto f = api_library::principalFrame(r->mass.inertia);
            const BBox3 bb = kernel::measure(k_).bbox(*body);
            const double size = bb.isEmpty() ? 0 : bb.diagonal().norm();
            if (f && r->mass.volume > 0 && size > 0) {
                r->frame = *f;
                if (auto tess = kernel::tessellation(k_).tessellate(*body, kernel::TessParams(size * 1e-4, 0.1))) {
                    for (const auto& fm : tess->faces)
                        for (size_t i = 0; i + 2 < fm.triangles.size(); i += 3) {
                            std::array<Vec3, 3> t;
                            for (int k = 0; k < 3; ++k) {
                                const size_t v = fm.triangles[i + size_t(k)];
                                t[size_t(k)] = Vec3(fm.positions[3 * v], fm.positions[3 * v + 1], fm.positions[3 * v + 2]);
                            }
                            r->triangles.push_back(t);
                        }
                    if (!r->triangles.empty()) d = r;
                }
            }
        }
        it = rows_.emplace(key, d).first;
    }
    return it->second.get();
}

std::optional<MeshLibraryMatch> MeshLibraryRecognizer::match(const meshfit::Mesh& shell, const Cancel* cancel) {
    if (candidates_.empty() || shell.vertices.empty()) return std::nullopt;
    const MeshMass mm = meshMass(shell);
    if (!(mm.volume > 0)) return std::nullopt;
    const auto mf = api_library::principalFrame(mm.inertia);
    if (!mf) return std::nullopt;
    Eigen::Vector3d lo = Eigen::Vector3d::Constant(1e300), hi = -lo;
    std::vector<Vec3> local;
    for (const auto& v : shell.vertices) {
        const Vec3 q = mf->axes.transpose() * (v - mm.centroid);
        lo = lo.cwiseMin(q), hi = hi.cwiseMax(q);
        local.push_back(q);
    }
    const Eigen::Vector3d e = hi - lo;
    const double A = e[mf->axis];
    const double W = mf->axis == 0 ? std::max(e[1], e[2]) : std::max(e[0], e[1]);
    const double tol = std::max(MESH_LIB_DIST_ABS, MESH_LIB_DIST_REL * W);
    auto sample = [&](int count) {
        std::vector<Vec3> s;
        const size_t n = local.size(), step = std::max<size_t>(1, n / size_t(count));
        for (size_t i = 0; i < n && s.size() < size_t(count); i += step) s.push_back(local[i]);
        return s;
    };
    const std::vector<Vec3> probe = sample(MESH_LIB_SAMPLE), check = sample(MESH_LIB_CHECK);
    for (const auto& c : candidates_.rows(A, W)) {
        if (cancel && cancel->isRequested()) return std::nullopt;
        const RowData* rd = rowData(*c.package, c.row, cancel);
        if (!rd || rd->frame.axis != mf->axis) continue;
        if (std::abs(mm.volume - rd->mass.volume) > MESH_LIB_MASS_TOL * rd->mass.volume) continue;
        bool moments = true;
        for (int k = 0; k < 3; ++k)
            if (std::abs(mf->moments[k] - rd->frame.moments[k]) > MESH_LIB_MASS_TOL * rd->frame.moments.maxCoeff()) moments = false;
        if (!moments) continue;
        const int ax = mf->axis, o1 = ax == 0 ? 1 : 0, o2 = ax == 2 ? 1 : 2;
        const bool round = std::abs(rd->frame.moments[o1] - rd->frame.moments[o2]) <= MESH_LIB_MASS_TOL * rd->frame.moments.maxCoeff();
        const std::array<Eigen::Vector3d, 4> signs = {Eigen::Vector3d(1, 1, 1), Eigen::Vector3d(1, -1, -1), Eigen::Vector3d(-1, 1, -1),
                                                      Eigen::Vector3d(-1, -1, 1)};
        auto turn = [&](const Eigen::Vector3d& sg, double angle) {
            Eigen::Matrix3d D = sg.asDiagonal();
            if (angle != 0) D = Eigen::AngleAxisd(angle, Eigen::Vector3d::Unit(ax)).toRotationMatrix() * D;
            return D;
        };
        auto worst = [&](const Eigen::Matrix3d& D, const std::vector<Vec3>& pts) {
            double w = 0;
            for (const auto& q : pts) {
                const Vec3 x = rd->frame.axes * (D * q) + rd->mass.centroid;
                double best = 1e300;
                for (const auto& t : rd->triangles) best = std::min(best, pointTriangle(x, t[0], t[1], t[2]));
                w = std::max(w, best);
                if (w > 50 * tol) break;
            }
            return w;
        };
        double bestW = 1e300;
        Eigen::Matrix3d bestD = Eigen::Matrix3d::Identity();
        const double step = MESH_LIB_ANGLE_STEP_DEG * std::numbers::pi / 180;
        for (const auto& sg : signs) {
            const int turns = round ? int(std::lround(2 * std::numbers::pi / step)) : 1;
            for (int k = 0; k < turns; ++k) {
                const double a = k * step;
                const Eigen::Matrix3d D = turn(sg, a);
                const double w = worst(D, probe);
                if (w < bestW) bestW = w, bestD = D;
            }
        }
        if (round) {
            const Eigen::Matrix3d D0 = bestD;
            double lo2 = -step, hi2 = step;
            auto f = [&](double a) { return worst(Eigen::AngleAxisd(a, Eigen::Vector3d::Unit(ax)).toRotationMatrix() * D0, probe); };
            const double g = (std::sqrt(5.0) - 1) / 2;
            double x1 = hi2 - g * (hi2 - lo2), x2 = lo2 + g * (hi2 - lo2), f1 = f(x1), f2 = f(x2);
            for (int it = 0; it < 30; ++it) {
                if (f1 < f2) hi2 = x2, x2 = x1, f2 = f1, x1 = hi2 - g * (hi2 - lo2), f1 = f(x1);
                else lo2 = x1, x1 = x2, f1 = f2, x2 = lo2 + g * (hi2 - lo2), f2 = f(x2);
            }
            const double a = (lo2 + hi2) / 2;
            if (f(a) < bestW) bestD = Eigen::AngleAxisd(a, Eigen::Vector3d::Unit(ax)).toRotationMatrix() * D0;
        }
        if (worst(bestD, probe) > 10 * tol) continue;
        double far = 0;
        for (const auto& q : check) {
            const Vec3 x = rd->frame.axes * (bestD * q) + rd->mass.centroid;
            far = std::max(far, kernel::measure(k_).distanceToShape(rd->body, x));
            if (far > tol) break;
        }
        if (far > tol) continue;
        const Eigen::Matrix3d R = mf->axes * bestD.transpose() * rd->frame.axes.transpose();
        return MeshLibraryMatch{c.package->description.id, c.row, motionOf(R, mm.centroid - R * rd->mass.centroid)};
    }
    return std::nullopt;
}

}
