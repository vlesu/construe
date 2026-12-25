// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "freeform/internal.h"

#include <Eigen/Dense>

#include <algorithm>
#include <cmath>
#include <deque>

namespace construe::freeform {

namespace {

Error conflict(const Binding& b) { return Error("FREEFORM_BINDING_CONFLICT").with("binding", b.name); }
Error bad(const Binding& b, const std::string& kind) { return Error("FREEFORM_BAD_BINDING").with("binding", b.name).with("kind", kind); }

std::set<Edge> cageEdges(const Cage& cage) {
    std::set<Edge> out;
    for (const auto& s : outerSides(cage))
        for (int k = 0; k < 4; ++k) out.insert(edgeOf(s.nodes[size_t(k)], s.nodes[size_t((k + 1) % 4)]));
    return out;
}

const std::string& imageOf(const Mirror& m, const std::string& n) {
    auto it = m.pairs.find(n);
    return it == m.pairs.end() ? n : it->second;
}

std::map<std::string, Eigen::Matrix3d, IdLess> orbitMaps(const std::vector<Mirror>& mirrors, const std::string& node) {
    std::map<std::string, Eigen::Matrix3d, IdLess> out{{node, Eigen::Matrix3d::Identity()}};
    std::deque<std::string> q{node};
    while (!q.empty()) {
        const std::string x = q.front();
        q.pop_front();
        for (const auto& m : mirrors) {
            const std::string& y = imageOf(m, x);
            if (out.count(y)) continue;
            const Eigen::Matrix3d R = Eigen::Matrix3d::Identity() - 2.0 * m.normal * m.normal.transpose();
            out[y] = R * out[x];
            q.push_back(y);
        }
    }
    return out;
}

Point3 mapPoint(const std::vector<Mirror>& mirrors, const std::string& from, const std::string& to, const Point3& p) {
    std::map<std::string, Point3, IdLess> pos{{from, p}};
    std::deque<std::string> q{from};
    while (!q.empty()) {
        const std::string x = q.front();
        q.pop_front();
        if (x == to) return pos[x];
        for (const auto& m : mirrors) {
            const std::string& y = imageOf(m, x);
            if (pos.count(y)) continue;
            pos[y] = reflect(m, pos[x]);
            q.push_back(y);
        }
    }
    return p;
}

}

std::set<Edge> sharpEdges(const Cage& cage, const std::vector<Binding>& bindings) {
    std::set<Edge> out = cage.creases;
    for (const auto& b : bindings) {
        if (b.kind == Binding::Kind::Edge)
            for (size_t i = 0; i + 1 < b.nodes.size(); ++i) out.insert(edgeOf(b.nodes[i], b.nodes[i + 1]));
        if (b.kind == Binding::Kind::Flat && b.fold) {
            const std::set<std::string> group(b.nodes.begin(), b.nodes.end());
            std::map<Edge, std::pair<int, int>> count;
            for (const auto& s : outerSides(cage)) {
                const bool in = std::all_of(s.nodes.begin(), s.nodes.end(), [&](const std::string& n) { return group.count(n) > 0; });
                for (int k = 0; k < 4; ++k) {
                    auto& c = count[edgeOf(s.nodes[size_t(k)], s.nodes[size_t((k + 1) % 4)])];
                    c.first += in ? 1 : 0;
                    c.second += 1;
                }
            }
            for (const auto& [e, c] : count)
                if (c.first == 1 && c.second == 2) out.insert(e);
        }
    }
    return out;
}

Status checkBinding(const Cage& cage, const Binding& b) {
    for (const auto& n : b.nodes)
        if (!cage.nodes.count(n)) return Error("API_NOT_FOUND").with("id", n);
    switch (b.kind) {
        case Binding::Kind::Node:
            if (b.nodes.size() != 1) return bad(b, "node");
            break;
        case Binding::Kind::Edge: {
            if (b.nodes.size() < 2) return bad(b, "chain");
            const auto edges = cageEdges(cage);
            for (size_t i = 0; i + 1 < b.nodes.size(); ++i)
                if (!edges.count(edgeOf(b.nodes[i], b.nodes[i + 1]))) return bad(b, "chain");
            break;
        }
        case Binding::Kind::Flat:
            if (b.nodes.size() < 3) return bad(b, "flat");
            break;
        case Binding::Kind::SurfacePoint: {
            const auto sides = outerSides(cage);
            if (std::none_of(sides.begin(), sides.end(), [&](const Side& s) { return s.key == b.side; })) return bad(b, "side");
            if (!(b.u >= 0 && b.u <= 1 && b.v >= 0 && b.v <= 1)) return bad(b, "uv");
            break;
        }
    }
    return okStatus();
}

Result<Cage> solveBindings(const Cage& input, const std::vector<Mirror>& mirrors, const std::vector<Binding>& bindings, int level) {
    Cage cage = symmetrize(input, mirrors);
    for (const auto& b : bindings)
        if (auto st = checkBinding(cage, b); !st) return st.error();
    std::map<std::string, Point3, IdLess> fixed;
    auto fix = [&](const Binding& b, const std::string& node, Point3 p) -> Status {
        for (int i : stabilizer(mirrors, node)) {
            const Mirror& m = mirrors[size_t(i)];
            const double d = (p - m.point).dot(m.normal);
            if (std::abs(d) > FREEFORM_SYMMETRY_TOL) return conflict(b);
            p -= d * m.normal;
        }
        for (const auto& m : orbit(mirrors, node)) {
            const Point3 q = mapPoint(mirrors, node, m, p);
            auto it = fixed.find(m);
            if (it != fixed.end() && (it->second - q).norm() > FREEFORM_SYMMETRY_TOL) return conflict(b);
            fixed[m] = q;
        }
        return okStatus();
    };
    for (const auto& b : bindings) {
        if (!b.target || b.kind == Binding::Kind::SurfacePoint) continue;
        const TargetGeom& t = *b.target;
        std::vector<double> params;
        for (const auto& n : b.nodes) {
            const Point3 cur = cage.nodes.at(n);
            Point3 p = cur;
            if (t.kind == TargetGeom::Kind::Point) {
                if (b.kind != Binding::Kind::Node) return bad(b, "target");
                p = t.point;
            } else if (t.kind == TargetGeom::Kind::Plane) {
                p = cur - (cur - t.planePoint).dot(t.planeNormal) * t.planeNormal;
            } else {
                if (!t.closest) return bad(b, "target");
                const auto [q, s] = t.closest(cur);
                p = q;
                params.push_back(s);
            }
            if (auto st = fix(b, n, p); !st) return st.error();
        }
        if (b.kind == Binding::Kind::Edge && params.size() >= 2) {
            const bool up = params.back() > params.front();
            for (size_t i = 0; i + 1 < params.size(); ++i)
                if ((params[i + 1] > params[i]) != up || params[i + 1] == params[i]) return conflict(b);
        }
    }
    for (const auto& [n, p] : fixed) cage.nodes[n] = p;
    std::vector<const Binding*> pts;
    for (const auto& b : bindings)
        if (b.target && b.kind == Binding::Kind::SurfacePoint) pts.push_back(&b);
    if (pts.empty()) return cage;
    const auto sharp = sharpEdges(cage, bindings);
    std::vector<std::string> samples;
    std::map<std::string, std::string, IdLess> sampleOf;
    for (const auto& [n, p] : cage.nodes) {
        if (sampleOf.count(n)) continue;
        const auto orb = orbit(mirrors, n);
        const bool free = std::none_of(orb.begin(), orb.end(), [&](const std::string& m) { return fixed.count(m) > 0; });
        for (const auto& m : orb) sampleOf[m] = free ? n : std::string();
        if (free) samples.push_back(n);
    }
    std::map<std::string, int, IdLess> col;
    for (size_t i = 0; i < samples.size(); ++i) col[samples[i]] = int(i);
    std::vector<Eigen::Matrix3d> proj;
    for (const auto& s : samples) {
        Eigen::Matrix3d P = Eigen::Matrix3d::Identity();
        for (int i : stabilizer(mirrors, s)) P = (Eigen::Matrix3d::Identity() - mirrors[size_t(i)].normal * mirrors[size_t(i)].normal.transpose()) * P;
        proj.push_back(P);
    }
    const int K = int(pts.size()), N = int(samples.size());
    Eigen::MatrixXd A = Eigen::MatrixXd::Zero(3 * K, 3 * N);
    Eigen::VectorXd d(3 * K);
    for (int k = 0; k < K; ++k) {
        const Binding& b = *pts[size_t(k)];
        const auto w = surfaceWeights(cage, sharp, b.side, b.u, b.v, level);
        const Point3 S = surfacePoint(cage, sharp, b.side, b.u, b.v, level);
        d.segment<3>(3 * k) = b.target->point - S;
        for (const auto& [node, wi] : w) {
            const std::string& s = sampleOf[node];
            if (s.empty() || wi == 0.0) continue;
            const Eigen::Matrix3d R = orbitMaps(mirrors, s).at(node);
            A.block<3, 3>(3 * k, 3 * col.at(s)) += wi * R * proj[size_t(col.at(s))];
        }
        Eigen::FullPivLU<Eigen::MatrixXd> lu(A.topRows(3 * (k + 1)) * A.topRows(3 * (k + 1)).transpose());
        lu.setThreshold(1e-12);
        if (lu.rank() < 3 * (k + 1)) return conflict(b);
    }
    const Eigen::VectorXd lambda = (A * A.transpose()).ldlt().solve(d);
    const Eigen::VectorXd x = A.transpose() * lambda;
    for (int c = 0; c < N; ++c) {
        const Vec3 xs = proj[size_t(c)] * Vec3(x.segment<3>(3 * c));
        for (const auto& [node, R] : orbitMaps(mirrors, samples[size_t(c)])) cage.nodes[node] += R * xs;
    }
    for (int k = 0; k < K; ++k) {
        const Binding& b = *pts[size_t(k)];
        if ((surfacePoint(cage, sharp, b.side, b.u, b.v, level) - b.target->point).norm() > 1e-7) return conflict(b);
    }
    return cage;
}

}
