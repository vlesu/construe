// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "sheet/sheet.h"
#include "sheet/topo_internal.h"

#include "base_geom/geom2.h"
#include "kernel/algorithms.h"
#include "kernel/kernel_boolean.h"
#include "kernel/kernel_build.h"
#include "kernel/kernel_develop.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_mass.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_projection.h"
#include "kernel/kernel_topology.h"
#include "kernel/solid_spec.h"
#include "kernel/tolerances.h"

#include <Eigen/Eigenvalues>

#include <algorithm>
#include <future>
#include <cmath>
#include <map>

namespace construe::sheet {

namespace {

Vec3 lift(const Point2& p, double z) { return {p.x(), p.y(), z}; }

std::optional<kernel::Segment3> conicSegment(const Seg& s, const Transform3& F, double z) {
    const spline::Curve& c = s.curve;
    const size_t n = c.poles.size();
    if (s.kind != Seg::Kind::Spline || c.degree != 2 || n < 3 || n % 2 == 0 || c.weights.size() != n) return std::nullopt;
    const double w = c.weights[1];
    if (!(w > 1e-9 && w < 1 - 1e-12)) return std::nullopt;
    for (size_t i = 0; i < n; ++i)
        if (std::abs(c.weights[i] - (i % 2 ? w : 1.0)) > 1e-12) return std::nullopt;
    const double phi = 2 * std::acos(w);
    const Point2 P0 = c.poles[0], M = c.poles[1], P1 = c.poles[2];
    const Point2 C = (Point2((P0 + P1) / 2) - w * w * M) / (1 - w * w);
    const Vec2 u = P0 - C, v = (Vec2(P1 - C) - u * std::cos(phi)) / std::sin(phi);
    const Eigen::Matrix2d Q = u * u.transpose() + v * v.transpose();
    Eigen::SelfAdjointEigenSolver<Eigen::Matrix2d> es(Q);
    const double ra = std::sqrt(std::max(0.0, es.eigenvalues()(1))), rb = std::sqrt(std::max(0.0, es.eigenvalues()(0)));
    if (!(rb > SHEET_MIN_LENGTH)) return std::nullopt;
    for (size_t i = 0; i < n; ++i) {
        const double t = phi * double(i) / 2;
        const Point2 q = C + (u * std::cos(t) + v * std::sin(t)) / (i % 2 ? w : 1.0);
        if ((q - c.poles[i]).norm() > 1e-9 * std::max(1.0, ra)) return std::nullopt;
    }
    const Vec2 ex = es.eigenvectors().col(1).normalized();
    kernel::Segment3 g;
    g.center = F * lift(C, z);
    g.radius = ra, g.minorRadius = rb;
    g.xDir = (F.linear() * lift(ex, 0)).normalized();
    const bool closed = (s.a - s.b).norm() <= SHEET_JOIN_TOL && phi * double(n - 1) / 2 > 2 * PI - 1e-6;
    if (closed) {
        g.kind = kernel::Segment3::Kind::Ellipse;
        return g;
    }
    const bool ccw = geom2::cross2(u, v) > 0;
    g.kind = kernel::Segment3::Kind::EllipseArc;
    g.start = F * lift(ccw ? s.a : s.b, z);
    g.end = F * lift(ccw ? s.b : s.a, z);
    g.reversed = ccw ? s.rev : !s.rev;
    return g;
}

kernel::Profile toProfile(const Region& r, const Transform3& F, double z, std::map<std::string, std::string>& labels) {
    kernel::Profile p;
    p.plane.origin = F * Vec3(0, 0, z);
    p.plane.x = F.linear() * Vec3::UnitX();
    p.plane.y = F.linear() * Vec3::UnitY();
    p.plane.normal = F.linear() * Vec3::UnitZ();
    auto loop = [&](const Loop& l, kernel::Loop3& out) {
        for (const auto& s : l) {
            kernel::Segment3 g;
            g.id = "s" + std::to_string(labels.size() + 1);
            labels[g.id] = s.label;
            switch (s.kind) {
                case Seg::Kind::Line:
                    g.kind = kernel::Segment3::Kind::Line;
                    g.p1 = F * lift(s.a, z);
                    g.p2 = F * lift(s.b, z);
                    break;
                case Seg::Kind::Arc:
                    g.kind = kernel::Segment3::Kind::Arc;
                    g.center = F * lift(s.c, z);
                    g.radius = s.r;
                    g.start = F * lift(s.a, z);
                    g.end = F * lift(s.b, z);
                    g.reversed = s.rev;
                    break;
                case Seg::Kind::Circle:
                    g.kind = kernel::Segment3::Kind::Circle;
                    g.center = F * lift(s.c, z);
                    g.radius = s.r;
                    break;
                case Seg::Kind::Spline:
                    if (auto e = conicSegment(s, F, z)) {
                        const std::string id = g.id;
                        g = *e;
                        g.id = id;
                        break;
                    }
                    g.kind = kernel::Segment3::Kind::Spline;
                    for (const auto& q : s.curve.poles) g.poles.push_back(F * lift(q, z));
                    g.weights = s.curve.weights, g.knots = s.curve.knots, g.mults = s.curve.mults, g.degree = s.curve.degree;
                    g.reversed = s.rev;
                    break;
            }
            out.segments.push_back(g);
        }
    };
    loop(r.outer, p.outer);
    for (const auto& h : r.holes) {
        p.holes.emplace_back();
        loop(h, p.holes.back());
    }
    return p;
}

std::vector<std::string> generatedBases(const kernel::OpResult& r, const std::map<std::string, std::string>& labels,
                                        const std::string& capStart, const std::string& capEnd) {
    std::vector<std::string> out;
    for (const auto& origins : r.history.faceOrigins) {
        std::string b = capStart;
        for (const auto& o : origins) {
            if (o.kind != kernel::Origin::Kind::Profile) continue;
            if (o.role == kernel::ProfileRole::Side) {
                auto it = labels.find(o.segment);
                if (it != labels.end()) b = it->second;
            } else {
                b = o.role == kernel::ProfileRole::CapStart ? capStart : capEnd;
            }
            break;
        }
        out.push_back(b);
    }
    return out;
}

Eigen::AlignedBox2d regionBox(const Region& r) {
    Eigen::AlignedBox2d b;
    auto add = [&](const Seg& s) {
        if (s.kind == Seg::Kind::Line) b.extend(s.a), b.extend(s.b);
        else if (s.kind == Seg::Kind::Spline)
            for (const auto& q : s.curve.poles) b.extend(q);
        else b.extend(Point2(s.c - Vec2(s.r, s.r))), b.extend(Point2(s.c + Vec2(s.r, s.r)));
    };
    for (const auto& s : r.outer) add(s);
    for (const auto& h : r.holes)
        for (const auto& s : h) add(s);
    return b;
}

std::string firstLabel(const Region& r) { return r.outer.empty() ? std::string() : r.outer.front().label; }

struct Ctx {
    const kernel::Kernel& k;
    const BooleanBases& boolBases;
    const Cancel* cancel;
    double T;
};

Result<Built> toolPrism(const Ctx& c, const Region& r, const Transform3& F, const std::string& feature) {
    std::map<std::string, std::string> labels;
    const kernel::Profile p = toProfile(r, F, -SHEET_TOOL_MARGIN, labels);
    auto res = kernel::build(c.k).extrude(p, kernel::Extent{kernel::Extent::Kind::Blind, c.T + 2 * SHEET_TOOL_MARGIN, {}}, false);
    if (!res) return res.error();
    return Built{res->shape, generatedBases(*res, labels, feature + ".cap(start)", feature + ".cap(end)"), 0};
}

Status applyBoolean(const Ctx& c, Built& cur, kernel::BoolKind kind, const Built& tool) {
    auto res = kernel::booleans(c.k).boolean(kind, cur.shape, tool.shape, c.cancel);
    if (!res) return res.error();
    cur.bases = c.boolBases(*res, {cur.bases, tool.bases});
    cur.shape = res->shape;
    return okStatus();
}

std::string featureOf(const std::string& label) { return label.substr(0, label.find('.')); }

struct ExtraCut {
    const Region* region = nullptr;
    std::string feature;
};

Result<Built> bevelTool(const Ctx& c, const PieceOp& op, const Transform3& F) {
    if (op.region.outer.size() < 3 || op.minus.empty() || op.minus[0].outer.empty()) return Error("KERNEL_INTERNAL");
    const double T = c.T, M = SHEET_TOOL_MARGIN;
    const Seg& s0 = op.region.outer[0];
    const Seg& sT = op.minus[0].outer[0];
    const Vec3 a0 = lift(s0.a, 0), b0 = lift(s0.b, 0), aT = lift(sT.a, T);
    const Vec3 up = aT - a0;
    Vec3 x = b0 - a0;
    if (x.norm() < SHEET_MIN_LENGTH) return Error("KERNEL_INTERNAL");
    x.normalize();
    Vec3 nrm = x.cross(up).normalized();
    const Vec3 far = lift(op.region.outer[2].a, 0);
    if (nrm.dot(far - a0) < 0) nrm = -nrm;
    double depth = M;
    for (const Region* r : {&op.region, &op.minus[0]})
        for (const auto& g : r->outer) depth = std::max(depth, nrm.dot(lift(g.a, r == &op.region ? 0 : T) - a0) + M);
    const Vec3 y = nrm.cross(x);
    Transform3 L = Transform3::Identity();
    L.linear().col(0) = x, L.linear().col(1) = y, L.linear().col(2) = nrm;
    L.translation() = a0;
    auto local = [&](const Vec3& v) {
        const Vec3 d = v - a0;
        return Point2(d.dot(x), d.dot(y));
    };
    const double len = (b0 - a0).norm();
    const double y0 = local(a0 + up * (-M / T)).y(), y1 = local(a0 + up * (1 + M / T)).y();
    const double zLo = std::min(y0, y1), zHi = std::max(y0, y1);
    Region r;
    const std::string lab = s0.label;
    const Point2 q[4] = {Point2(-depth, zLo), Point2(len + depth, zLo), Point2(len + depth, zHi), Point2(-depth, zHi)};
    for (int k = 0; k < 4; ++k) {
        Seg g;
        g.kind = Seg::Kind::Line;
        g.a = q[k], g.b = q[(k + 1) % 4], g.label = lab;
        r.outer.push_back(g);
    }
    std::map<std::string, std::string> labels;
    auto res = kernel::build(c.k).extrude(toProfile(r, F * L, 0, labels), kernel::Extent{kernel::Extent::Kind::Blind, depth, {}}, false);
    if (!res) return res.error();
    return Built{res->shape, generatedBases(*res, labels, lab, lab), 0};
}

Result<Built> prism(const Ctx& c, const Model& m, const Region& region, const std::vector<PieceOp>& ops, const Transform3& F,
                    const std::string& faceA, const std::string& faceB, const std::vector<ExtraCut>& extra, bool folded = false) {
    std::map<std::string, std::string> labels;
    const kernel::Profile p = toProfile(region, F, 0, labels);
    auto res = kernel::build(c.k).extrude(p, kernel::Extent{kernel::Extent::Kind::Blind, c.T, {}}, false);
    if (!res) return res.error();
    Built cur{res->shape, generatedBases(*res, labels, faceA, faceB), 0};
    for (const auto& op : ops) {
        if (op.kind == PieceOp::Kind::Add) {
            std::map<std::string, std::string> al;
            auto ar = kernel::build(c.k).extrude(toProfile(op.region, F, 0, al), kernel::Extent{kernel::Extent::Kind::Blind, c.T, {}}, false);
            if (!ar) return ar.error();
            Built add{ar->shape, generatedBases(*ar, al, faceA, faceB), 0};
            for (const auto& mr : op.minus) {
                auto tool = toolPrism(c, mr, F, featureOf(firstLabel(mr)));
                if (!tool) return tool.error();
                if (auto st = applyBoolean(c, add, kernel::BoolKind::Subtract, *tool); !st) return st.error();
            }
            if (auto st = applyBoolean(c, cur, kernel::BoolKind::Union, add); !st) return st.error();
            continue;
        }
        if (op.kind == PieceOp::Kind::Bevel) {
            if (!folded) continue;
            auto tool = bevelTool(c, op, F);
            if (!tool) return tool.error();
            if (auto st = applyBoolean(c, cur, kernel::BoolKind::Subtract, *tool); !st) return st.error();
            continue;
        }
        auto tool = toolPrism(c, op.region, F, featureOf(firstLabel(op.region)));
        if (!tool) return tool.error();
        const auto kind = op.kind == PieceOp::Kind::Intersect ? kernel::BoolKind::Intersect : kernel::BoolKind::Subtract;
        if (auto st = applyBoolean(c, cur, kind, *tool); !st) return st.error();
    }
    auto box = regionBox(region);
    for (const auto& op : ops)
        if (op.kind == PieceOp::Kind::Add) box.extend(regionBox(op.region));
    std::vector<ExtraCut> all;
    for (const auto& cut : m.cuts) all.push_back({&cut.region, cut.feature});
    all.insert(all.end(), extra.begin(), extra.end());
    for (const auto& cut : all) {
        if (!box.intersects(regionBox(*cut.region))) continue;
        auto tool = toolPrism(c, *cut.region, F, cut.feature);
        if (!tool) return tool.error();
        if (auto st = applyBoolean(c, cur, kernel::BoolKind::Subtract, *tool); !st) return st.error();
    }
    return cur;
}

kernel::Profile radialRect(const Piece& b, const Transform3& F, double T, double wa, double wb, double za, double zb, double phi,
                           const std::array<std::string, 4>& ids) {
    const Vec3 out3(b.out.x(), b.out.y(), 0);
    const Vec3 u = out3.cross(Vec3::UnitZ());
    const Vec3 q(b.origin.x(), b.origin.y(), b.up ? T + b.radius : -b.radius);
    Transform3 R = Transform3::Identity();
    R.translate(q);
    R.rotate(Eigen::AngleAxisd((b.up ? 1.0 : -1.0) * phi, u));
    R.translate(-q);
    const Transform3 G = F * R;
    auto P = [&](double w, double z) { return Point3(G * lift(b.origin + w * b.axis, z)); };
    kernel::Profile p;
    p.plane.origin = P(0, 0);
    p.plane.x = G.linear() * lift(b.axis, 0);
    p.plane.y = G.linear() * Vec3::UnitZ();
    p.plane.normal = p.plane.x.cross(p.plane.y);
    const Point3 c[4] = {P(wa, za), P(wb, za), P(wb, zb), P(wa, zb)};
    for (int i = 0; i < 4; ++i) {
        kernel::Segment3 s;
        s.id = ids[size_t(i)];
        s.p1 = c[i];
        s.p2 = c[(i + 1) % 4];
        p.outer.segments.push_back(s);
    }
    return p;
}

kernel::Axis bendAxis(const Piece& b, const Transform3& F, double T) {
    const Vec3 out3(b.out.x(), b.out.y(), 0);
    const Vec3 u = out3.cross(Vec3::UnitZ()) * (b.up ? 1.0 : -1.0);
    return {F * Vec3(b.origin.x(), b.origin.y(), b.up ? T + b.radius : -b.radius), (F.linear() * u).normalized()};
}

Result<Built> rolledStepped(const Ctx& c, const Model& m, const Piece& b, const Transform3& F, const std::vector<ExtraCut>& extra) {
    const double T = c.T;
    const std::array<std::string, 4> ids = {"s1", "s2", "s3", "s4"};
    const std::map<std::string, std::string> labels = {
        {"s1", b.up ? b.faceOut : b.faceIn}, {"s2", b.faceR}, {"s3", b.up ? b.faceIn : b.faceOut}, {"s4", b.faceL}};
    const kernel::Profile p = radialRect(b, F, T, b.w0, b.w1, 0, T, 0, ids);
    auto res = kernel::build(c.k).revolve(p, bendAxis(b, F, T), kernel::RevolveExtent{kernel::RevolveExtent::Kind::Angle, b.angle});
    if (!res) return res.error();
    Built cur{res->shape, generatedBases(*res, labels, b.faceS, b.faceE), 0};
    if (b.ba < kernel::KERNEL_MIN_DIMENSION) return cur;
    const int N = SHEET_SHARP_CUT_SLICES;
    const double zlo = b.up ? -SHEET_TOOL_MARGIN : std::max(-SHEET_TOOL_MARGIN, -b.radius);
    const double zhi = b.up ? std::min(T + SHEET_TOOL_MARGIN, T + b.radius) : T + SHEET_TOOL_MARGIN;
    std::vector<const Region*> regions;
    for (const auto& cut : m.cuts) regions.push_back(&cut.region);
    for (const auto& x : extra) regions.push_back(x.region);
    for (const Region* region : regions) {
        std::vector<std::vector<std::pair<double, double>>> slices(static_cast<size_t>(N));
        for (int i = 0; i < N; ++i) {
            const double s = (i + 0.5) * b.ba / N;
            const auto w = lineCrossings(*region, b.origin + s * b.out, b.axis);
            for (size_t j = 0; j + 1 < w.size(); j += 2) {
                const double wa = std::max(w[j], b.w0), wb = std::min(w[j + 1], b.w1);
                if (wb - wa > kernel::KERNEL_MIN_DIMENSION) slices[size_t(i)].push_back({wa, wb});
            }
        }
        auto same = [](const std::vector<std::pair<double, double>>& x, const std::vector<std::pair<double, double>>& y) {
            if (x.size() != y.size()) return false;
            for (size_t j = 0; j < x.size(); ++j)
                if (std::abs(x[j].first - y[j].first) > 1e-9 || std::abs(x[j].second - y[j].second) > 1e-9) return false;
            return true;
        };
        const std::string lab = firstLabel(*region);
        for (int i0 = 0; i0 < N;) {
            int i1 = i0 + 1;
            while (i1 < N && same(slices[size_t(i1)], slices[size_t(i0)])) ++i1;
            for (const auto& [wa, wb] : slices[size_t(i0)]) {
                const kernel::Profile tp = radialRect(b, F, T, wa, wb, zlo, zhi, b.angle * i0 / N, ids);
                auto tool = kernel::build(c.k).revolve(tp, bendAxis(b, F, T),
                                        kernel::RevolveExtent{kernel::RevolveExtent::Kind::Angle, b.angle * (i1 - i0) / N});
                if (!tool) return tool.error();
                const std::map<std::string, std::string> tl = {{"s1", lab}, {"s2", lab}, {"s3", lab}, {"s4", lab}};
                Built tb{tool->shape, generatedBases(*tool, tl, lab, lab), 0};
                if (auto st = applyBoolean(c, cur, kernel::BoolKind::Subtract, tb); !st) return st.error();
            }
            i0 = i1;
        }
    }
    return cur;
}

kernel::Profile developedProfile(const Region& r, const Plane& frame, std::map<std::string, std::string>& labels) {
    kernel::Profile p = toProfile(r, Transform3::Identity(), 0, labels);
    p.plane = frame;
    if (frame.normal.z() < 0) {
        auto flip = [](kernel::Loop3& l) {
            for (auto& g : l.segments) {
                if (g.kind == kernel::Segment3::Kind::Arc || g.kind == kernel::Segment3::Kind::EllipseArc) {
                    std::swap(g.start, g.end);
                    g.reversed = !g.reversed;
                } else if (g.kind == kernel::Segment3::Kind::Circle || g.kind == kernel::Segment3::Kind::Ellipse) {
                    g.reversed = !g.reversed;
                }
            }
        };
        flip(p.outer);
        for (auto& h : p.holes) flip(h);
    }
    return p;
}

Result<Built> rolled(const Ctx& c, const Model& m, const Piece& b, const Transform3& F, const std::vector<ExtraCut>& extra) {
    const double T = c.T;
    if (b.ba < kernel::KERNEL_MIN_DIMENSION) {
        const std::array<std::string, 4> ids = {"s1", "s2", "s3", "s4"};
        const std::map<std::string, std::string> labels = {
            {"s1", b.up ? b.faceOut : b.faceIn}, {"s2", b.faceR}, {"s3", b.up ? b.faceIn : b.faceOut}, {"s4", b.faceL}};
        const kernel::Profile p = radialRect(b, F, T, b.w0, b.w1, 0, T, 0, ids);
        auto res = kernel::build(c.k).revolve(p, bendAxis(b, F, T), kernel::RevolveExtent{kernel::RevolveExtent::Kind::Angle, b.angle});
        if (!res) return res.error();
        return Built{res->shape, generatedBases(*res, labels, b.faceS, b.faceE), 0};
    }
    if (pieceMap(b) != PieceMap::Cone && b.radius < kernel::KERNEL_MIN_DIMENSION) return rolledStepped(c, m, b, F, extra);
    auto zd = zoneDevelop(b, T, m.params.kFactor);
    if (!zd) return zd.error();
    auto toWorld = [&](kernel::DevelopMap mp) {
        mp.origin = F * mp.origin;
        mp.axis = (F.linear() * mp.axis).normalized();
        mp.xRef = (F.linear() * mp.xRef).normalized();
        return mp;
    };
    if (pieceMap(b) == PieceMap::Cone && std::min(b.radius, b.radius2) < kernel::KERNEL_MIN_DIMENSION) {
        auto turn = coneTurn(b, T, m.params.kFactor);
        if (!turn) return turn.error();
        const std::array<std::string, 4> ids = {"s1", "s2", "s3", "s4"};
        const std::map<std::string, std::string> labels = {
            {"s1", b.up ? b.faceOut : b.faceIn}, {"s2", b.faceR}, {"s3", b.up ? b.faceIn : b.faceOut}, {"s4", b.faceL}};
        const kernel::Profile p = radialRect(b, F, T, b.w0, b.w1, 0, T, 0, ids);
        const kernel::Axis ax{F * turn->A, (F.linear() * turn->d).normalized()};
        auto res = kernel::build(c.k).revolve(p, ax, kernel::RevolveExtent{kernel::RevolveExtent::Kind::Angle, turn->psi});
        if (!res) return res.error();
        Built cur{res->shape, generatedBases(*res, labels, b.faceS, b.faceE), 0};
        Eigen::AlignedBox2d box = regionBox(b.region);
        box.min().array() += 10 * SHEET_MATCH_TOL, box.max().array() -= 10 * SHEET_MATCH_TOL;
        std::vector<const Region*> regions;
        for (const auto& cut : m.cuts) regions.push_back(&cut.region);
        for (const auto& x : extra) regions.push_back(x.region);
        for (const Region* r : regions) {
            if (!box.intersects(regionBox(*r))) continue;
            kernel::DevelopedSpec ts;
            ts.map = toWorld(zd->map);
            ts.inner = zd->inner - SHEET_TOOL_MARGIN, ts.outer = zd->outer + SHEET_TOOL_MARGIN;
            std::map<std::string, std::string> tl;
            ts.region = developedProfile(*r, zd->frame, tl);
            auto tool = kernel::develop(c.k).developedSolid(ts, c.cancel);
            if (!tool) return tool.error();
            const Built tb{tool->shape, generatedBases(*tool, tl, b.faceIn, b.faceOut), 0};
            if (auto st = applyBoolean(c, cur, kernel::BoolKind::Subtract, tb); !st) return st.error();
        }
        return cur;
    }
    kernel::DevelopedSpec spec;
    spec.map = toWorld(zd->map);
    spec.inner = zd->inner, spec.outer = zd->outer;
    std::map<std::string, std::string> labels;
    spec.region = developedProfile(b.region, zd->frame, labels);
    const auto box = regionBox(b.region);
    std::vector<const Region*> regions;
    for (const auto& cut : m.cuts) regions.push_back(&cut.region);
    for (const auto& x : extra) regions.push_back(x.region);
    for (const Region* r : regions)
        if (box.intersects(regionBox(*r))) spec.minus.push_back(developedProfile(*r, zd->frame, labels));
    auto res = kernel::develop(c.k).developedSolid(spec, c.cancel);
    if (!res) return res.error();
    return Built{res->shape, generatedBases(*res, labels, b.faceIn, b.faceOut), 0};
}

kernel::DevelopMap foldedMap(kernel::DevelopMap mp, const Transform3& F) {
    mp.origin = F * mp.origin;
    mp.axis = (F.linear() * mp.axis).normalized();
    mp.xRef = (F.linear() * mp.xRef).normalized();
    return mp;
}

Result<Built> meshRuledBody(const Ctx& c, const Piece& p, const Transform3& F) {
    const RuledSections& r = p.ruled;
    const Vec3 N = (F.linear() * r.normal).normalized();
    const size_t M = r.pa.size() - (r.open ? 0 : 1);
    kernel::MeshSpec mesh;
    std::vector<int> ia, ib, oa, ob;
    auto vert = [&](const Point3& x, std::vector<int>& ix) {
        if (!ix.empty() && (mesh.vertices[size_t(ix.back())] - x).norm() <= 1e-9) return ix.push_back(ix.back());
        if (!r.open && !ix.empty() && (mesh.vertices[size_t(ix.front())] - x).norm() <= 1e-9)
            return ix.push_back(ix.front());
        mesh.vertices.push_back(x);
        ix.push_back(int(mesh.vertices.size()) - 1);
    };
    for (size_t k = 0; k < M; ++k) {
        const Point3 a = F * r.pa[k], b = F * r.pb[k];
        const Vec3 nk = F.linear() * r.nk[k], d = b - a;
        const double dn = d.dot(N);
        if (std::abs(dn) <= 1e-12) return Error("SHEET_LOFT").with("detail", std::string("height"));
        const Vec3 off = c.T * nk - (c.T * nk.dot(N) / dn) * d;
        vert(a, ia), vert(b, ib), vert(a + off, oa), vert(b + off, ob);
    }
    auto quad = [&](int q0, int q1, int q2, int q3) {
        if (q0 != q1 && q1 != q2 && q0 != q2) mesh.triangles.push_back({q0, q1, q2});
        if (q0 != q2 && q2 != q3 && q0 != q3) mesh.triangles.push_back({q0, q2, q3});
    };
    const size_t steps = r.open ? M - 1 : M;
    for (size_t k = 0; k < steps; ++k) {
        const size_t j = (k + 1) % M;
        quad(ia[k], ia[j], ib[j], ib[k]);
        quad(ia[j], ia[k], oa[k], oa[j]);
        quad(oa[j], oa[k], ob[k], ob[j]);
        quad(ib[k], ib[j], ob[j], ob[k]);
    }
    if (r.open) {
        quad(ia[0], ib[0], ob[0], oa[0]);
        quad(ib[M - 1], ia[M - 1], oa[M - 1], ob[M - 1]);
    }
    double vol = 0;
    for (const auto& t : mesh.triangles)
        vol += mesh.vertices[size_t(t[0])].dot(mesh.vertices[size_t(t[1])].cross(mesh.vertices[size_t(t[2])]));
    if (vol < 0)
        for (auto& t : mesh.triangles) std::swap(t[1], t[2]);
    auto sh = kernel::build(c.k).solidFromMesh(mesh, c.cancel);
    if (!sh) return sh.error();
    Built b{*sh, {}, 0};
    const Point3 A = F * r.pa.front();
    const Point3 B = F * r.pb.front();
    for (int f = 0, faces = kernel::topology(c.k).counts(*sh).faces; f < faces; ++f) {
        const Point3 q = kernel::measure(c.k).faceCentroid(*sh, f);
        const Vec3 nf = kernel::geometry(c.k).faceNormalAt(*sh, f, q);
        if (std::abs(std::abs(nf.dot(N)) - 1) < 1e-9 && (std::abs((q - A).dot(N)) < 1e-6 || std::abs((q - B).dot(N)) < 1e-6)) {
            b.bases.push_back(std::abs((q - A).dot(N)) < std::abs((q - B).dot(N)) ? "s0" : "s1");
            continue;
        }
        size_t best = 0;
        double bd = HUGE_VAL;
        for (size_t k = 0; k < M; ++k) {
            const Point3 a = F * r.pa[k], e = F * r.pb[k];
            const Vec3 d = e - a;
            const double t = std::clamp((q - a).dot(d) / d.squaredNorm(), 0.0, 1.0);
            if (const double dd = (q - (a + t * d)).norm(); dd < bd) bd = dd, best = k;
        }
        const Vec3 nk = (F.linear() * r.nk[best]).normalized();
        if (r.open && std::abs(nf.dot(nk)) < 0.5) {
            b.bases.push_back(best < M / 2 ? "e0" : "e1");
            continue;
        }
        b.bases.push_back(nf.dot(nk) < 0 ? p.faceA : p.faceB);
    }
    return b;
}

Result<Built> ruledBody(const Ctx& c, const Piece& p, const Transform3& F) {
    if (!p.ruled.pa.empty()) return meshRuledBody(c, p, F);
    const RuledSections& r = p.ruled;
    const Point3 A = F * r.ca, B = F * r.cb;
    const Vec3 n = (F.linear() * r.normal).normalized(), u = (F.linear() * r.xRef).normalized();
    auto section = [&](const Point3& C, double rad) {
        kernel::Profile pr;
        pr.plane.origin = C, pr.plane.x = u, pr.plane.normal = n, pr.plane.y = n.cross(u);
        kernel::Segment3 s;
        s.id = "c1", s.kind = kernel::Segment3::Kind::Circle, s.center = C, s.radius = rad;
        pr.outer.segments.push_back(s);
        pr.start = C + rad * u;
        return pr;
    };
    auto lf = kernel::build(c.k).loft({section(A, r.ra), section(B, r.rb)}, c.cancel);
    if (!lf) return lf.error();
    std::vector<int> caps;
    for (int f = 0; f < kernel::topology(c.k).counts(lf->shape).faces; ++f)
        if (kernel::geometry(c.k).faceSurface(lf->shape, f).kind == kernel::SurfaceInfo::Kind::Plane) caps.push_back(f);
    auto sh = kernel::build(c.k).shell(lf->shape, caps, c.T, true, c.cancel);
    if (!sh) return sh.error();
    Built b{sh->shape, {}, 0};
    const Vec3 ax = (B - A).normalized();
    auto fromAxis = [&](const Point3& q) { const Vec3 d = q - A; return (d - d.dot(ax) * ax).norm(); };
    std::vector<double> dist;
    const int faces = kernel::topology(c.k).counts(sh->shape).faces;
    for (int f = 0; f < faces; ++f) dist.push_back(fromAxis(kernel::measure(c.k).faceCentroid(sh->shape, f)));
    double inner = HUGE_VAL;
    for (int f = 0; f < faces; ++f)
        if (kernel::geometry(c.k).faceSurface(sh->shape, f).kind != kernel::SurfaceInfo::Kind::Plane) inner = std::min(inner, dist[size_t(f)]);
    for (int f = 0; f < faces; ++f) {
        const Point3 q = kernel::measure(c.k).faceCentroid(sh->shape, f);
        if (kernel::geometry(c.k).faceSurface(sh->shape, f).kind == kernel::SurfaceInfo::Kind::Plane)
            b.bases.push_back(std::abs((q - A).dot(n)) < std::abs((q - B).dot(n)) ? "s0" : "s1");
        else
            b.bases.push_back(dist[size_t(f)] <= inner + 1e-9 ? p.faceA : p.faceB);
    }
    return b;
}

Result<Built> rolledRoll(const Ctx& c, const Model& m, const Piece& p, const Transform3& F, const std::vector<ExtraCut>& extra) {
    kernel::DevelopedSpec spec;
    spec.map = foldedMap(p.roll, F);
    spec.inner = -m.params.kFactor * c.T, spec.outer = (1 - m.params.kFactor) * c.T;
    const Plane frame;
    std::map<std::string, std::string> labels;
    spec.region = developedProfile(p.region, frame, labels);
    const auto box = regionBox(p.region);
    std::vector<const Region*> regions;
    for (const auto& cut : m.cuts) regions.push_back(&cut.region);
    for (const auto& op : p.ops)
        if (op.kind == PieceOp::Kind::Subtract) regions.push_back(&op.region);
    for (const auto& x : extra) regions.push_back(x.region);
    for (const Region* r : regions)
        if (box.intersects(regionBox(*r))) spec.minus.push_back(developedProfile(*r, frame, labels));
    if (p.roll.kind == kernel::DevelopMap::Kind::Plane) {
        auto res = kernel::develop(c.k).developedSolid(spec, c.cancel);
        if (!res) return res.error();
        return Built{res->shape, generatedBases(*res, labels, p.faceA, p.faceB), 0};
    }
    const double big = box.diagonal().norm() + 10;
    const Point2 lo = box.min(), hi = box.max();
    auto loop = [&](const std::vector<Point2>& pts) {
        Region r;
        for (size_t i = 0; i < pts.size(); ++i) r.outer.push_back(detail::lineSeg(pts[i], pts[(i + 1) % pts.size()], p.faceA));
        return r;
    };
    std::vector<std::vector<Region>> others(2);
    std::vector<double> turn(2, 0.0);
    if (p.roll.kind == kernel::DevelopMap::Kind::Cylinder) {
        const double am = (lo.x() + hi.x()) / 2, y0 = lo.y() - big, y1 = hi.y() + big;
        others[0].push_back(loop({{am, y0}, {hi.x() + big, y0}, {hi.x() + big, y1}, {am, y1}}));
        others[1].push_back(loop({{lo.x() - big, y0}, {am, y0}, {am, y1}, {lo.x() - big, y1}}));
    } else {
        const double rho0 = p.roll.radius / std::sin(p.roll.halfAngle);
        const Point2 A(0, -rho0);
        std::vector<Point2> pts;
        for (const auto& sg : p.region.outer) {
            pts.push_back(sg.a), pts.push_back(sg.b);
            for (const auto& q : sg.curve.poles) pts.push_back(q);
            if (sg.kind == Seg::Kind::Arc) {
                const double t0 = std::atan2((sg.a - sg.c).y(), (sg.a - sg.c).x());
                double sp = std::atan2((sg.b - sg.c).y(), (sg.b - sg.c).x()) - t0;
                while (sp <= 0) sp += 2 * PI;
                for (int k = 1; k < 16; ++k) pts.push_back(sg.c + sg.r * Vec2(std::cos(t0 + sp * k / 16), std::sin(t0 + sp * k / 16)));
            }
        }
        std::vector<double> dirs;
        for (const auto& q : pts) dirs.push_back(std::atan2((q - A).x(), (q - A).y()));
        std::sort(dirs.begin(), dirs.end());
        size_t gapAt = dirs.size() - 1;
        double gap = dirs.front() + 2 * PI - dirs.back();
        for (size_t i = 0; i + 1 < dirs.size(); ++i)
            if (dirs[i + 1] - dirs[i] > gap) gap = dirs[i + 1] - dirs[i], gapAt = i;
        const double ref = dirs[(gapAt + 1) % dirs.size()], fMin = 0, fMax = 2 * PI - gap;
        double rhoMax = 0;
        for (const auto& q : pts) rhoMax = std::max(rhoMax, (q - A).norm());
        const double fm = ref + (fMin + fMax) / 2, R = 2 * rhoMax + 10;
        auto dir = [](double f) { return Vec2(std::sin(f), std::cos(f)); };
        auto outside = [&](double f0, double f1) {
            std::vector<Point2> q = {A, A + R * dir(f1)};
            const int n = 16;
            for (int i = 1; i < n; ++i) q.push_back(A + R * dir(f1 + (2 * PI - (f1 - f0)) * i / n));
            q.push_back(A + R * dir(f0 + 2 * PI));
            std::reverse(q.begin() + 1, q.end());
            return loop(q);
        };
        const double f0 = ref + fMin - 0.01, f1 = ref + fMax + 0.01;
        bool exact = true;
        for (const auto& sg : p.region.outer) exact = exact && sg.kind != Seg::Kind::Spline;
        const double wedge = exact ? SHEET_ROLL_WEDGE_EXACT : SHEET_ROLL_WEDGE;
        const int parts = std::max(2, int(std::ceil((f1 - f0) / wedge)));
        others.assign(size_t(parts), {});
        turn.assign(size_t(parts), 0.0);
        for (int i = 0; i < parts; ++i) {
            others[size_t(i)].push_back(outside(f0 + (f1 - f0) * i / parts, f0 + (f1 - f0) * (i + 1) / parts));
            turn[size_t(i)] = f0 + (f1 - f0) * (i + 0.5) / parts;
        }
        (void)fm;
    }
    std::vector<kernel::DevelopedSpec> halves;
    for (size_t w = 0; w < others.size(); ++w) {
        kernel::DevelopedSpec half = spec;
        for (const auto& r : others[w]) half.minus.push_back(developedProfile(r, frame, labels));
        if (turn[w] != 0) {
            const double f = turn[w], sa = std::sin(spec.map.halfAngle), rho0 = spec.map.radius / sa;
            Plane pl = spec.region.plane;
            const Vec3 X = pl.x, Y = pl.y;
            const Point3 apex = pl.origin - rho0 * Y;
            pl.x = std::cos(f) * X - std::sin(f) * Y;
            pl.y = std::sin(f) * X + std::cos(f) * Y;
            pl.origin = apex + rho0 * pl.y;
            half.region.plane = pl;
            for (auto& mp : half.minus) mp.plane = pl;
            const double g = f / sa;
            half.map.xRef = (std::cos(g) * spec.map.xRef + std::sin(g) * spec.map.axis.cross(spec.map.xRef)).normalized();
        }
        halves.push_back(std::move(half));
    }
    std::vector<std::future<Result<kernel::OpResult>>> built;
    for (const auto& h : halves)
        built.push_back(std::async(std::launch::async, [&c, &h] { return kernel::develop(c.k).developedSolid(h, c.cancel); }));
    std::vector<Result<kernel::OpResult>> results;
    for (auto& f : built) results.push_back(f.get());
    std::optional<Built> cur;
    for (auto& res : results) {
        if (!res) return res.error();
        Built b{res->shape, generatedBases(*res, labels, p.faceA, p.faceB), 0};
        if (!cur) cur = std::move(b);
        else if (auto st = applyBoolean(c, *cur, kernel::BoolKind::Union, b); !st) return st.error();
    }
    return *cur;
}

Status applyCorners(const Ctx& c, const Model& m, int index, const Transform3& F, Built& cur, std::vector<int>* missed) {
    const Vec3 nz = (F.linear() * Vec3::UnitZ()).normalized();
    const Transform3 inv = F.inverse();
    auto xy2 = [](const Vec3& v) { return Point2(v.x(), v.y()); };
    for (size_t i = 0; i < m.corners.size();) {
        if (m.corners[i].piece != index) {
            ++i;
            continue;
        }
        size_t j = i;
        std::vector<size_t> run;
        while (j < m.corners.size() && (m.corners[j].piece != index ||
                                        (m.corners[j].feature == m.corners[i].feature && m.corners[j].kind == m.corners[i].kind))) {
            if (m.corners[j].piece == index) run.push_back(j);
            ++j;
        }
        const kernel::CanonicalTopology topo = kernel::canonicalTopology(c.k, cur.shape);
        std::vector<kernel::EdgeRef> refs;
        std::map<int, std::string> labelOf;
        for (size_t ci : run) {
            const Corner& cr = m.corners[ci];
            bool found = false;
            for (size_t le = 0; le < topo.logicalEdges.size(); ++le) {
                const auto cv = kernel::geometry(c.k).edgeCurve(cur.shape, int(le));
                if (cv.kind != kernel::CurveInfo::Kind::Line || (cv.p2 - cv.p1).norm() < SHEET_MIN_LENGTH) continue;
                if (1 - std::abs((cv.p2 - cv.p1).normalized().dot(nz)) > SHEET_PARALLEL_TOL) continue;
                if ((xy2(inv * cv.p1) - cr.at).norm() > SHEET_MATCH_TOL || (xy2(inv * cv.p2) - cr.at).norm() > SHEET_MATCH_TOL) continue;
                kernel::EdgeRef r;
                r.edge = int(le);
                r.label = cr.label;
                r.size = cr.size;
                r.size2 = cr.size2;
                r.angle = cr.angle;
                r.flip = cr.flip;
                if (cr.kind == Corner::Kind::Chamfer && (cr.size2 > 0 || cr.angle > 0)) {
                    const Point3 mid = (cv.p1 + cv.p2) / 2;
                    const Vec3 n = inv.linear() * kernel::geometry(c.k).faceNormalAt(cur.shape, topo.logicalEdges[le].faces.first, mid);
                    if (Vec2(n.x(), n.y()).dot(cr.ref) < 0) r.flip = !r.flip;
                }
                refs.push_back(r);
                labelOf[int(le)] = cr.label;
                found = true;
            }
            if (!found && missed) missed->push_back(int(ci));
        }
        i = j;
        if (refs.empty()) continue;
        const bool fillet = m.corners[run.front()].kind == Corner::Kind::Fillet;
        auto res = fillet ? kernel::booleans(c.k).fillet(cur.shape, refs, refs.front().size, c.cancel) : kernel::booleans(c.k).chamfer(cur.shape, refs, refs.front().size, c.cancel);
        if (!res) return res.error();
        std::vector<std::string> bases;
        for (const auto& origins : res->history.faceOrigins) {
            std::string b = cur.bases.empty() ? std::string() : cur.bases.front();
            for (const auto& o : origins) {
                if (o.kind == kernel::Origin::Kind::FromEdge && !o.edges.empty() && labelOf.count(o.edges.front())) {
                    b = labelOf.at(o.edges.front());
                    break;
                }
                if (o.kind == kernel::Origin::Kind::FromFace && o.input.face >= 0 && o.input.face < int(cur.bases.size())) {
                    b = cur.bases[size_t(o.input.face)];
                    break;
                }
            }
            bases.push_back(b);
        }
        cur.shape = res->shape;
        cur.bases = std::move(bases);
    }
    return okStatus();
}

Status applyHoleForms(const Ctx& c, const Model& m, int index, const Transform3& F, Built& cur) {
    const double T = c.T, mg = SHEET_TOOL_MARGIN;
    for (const auto& h : m.holeForms) {
        if (h.wall != index) continue;
        const double ze = h.fromB ? T : 0, sg = h.fromB ? -1.0 : 1.0;
        std::vector<std::pair<Point2, std::string>> poly;
        poly.push_back({Point2(0, ze - sg * mg), "s6"});
        if (h.kind == HoleForm::Kind::Counterbore) {
            poly.push_back({Point2(h.rTop, ze - sg * mg), "s3"});
            poly.push_back({Point2(h.rTop, ze + sg * h.depth), "s4"});
        } else {
            poly.push_back({Point2(h.rTop + mg, ze - sg * mg), "s5"});
            poly.push_back({Point2(h.rHole, ze + sg * h.depth), "s6"});
        }
        poly.push_back({Point2(0, ze + sg * h.depth), "s6"});
        const Point3 o = F * Vec3(h.at.x(), h.at.y(), 0);
        kernel::Profile p;
        p.plane.origin = o;
        p.plane.x = F.linear() * Vec3::UnitX();
        p.plane.y = F.linear() * Vec3::UnitZ();
        p.plane.normal = p.plane.x.cross(p.plane.y);
        std::map<std::string, std::string> labels;
        for (size_t i = 0; i < poly.size(); ++i) {
            kernel::Segment3 g;
            g.id = "s" + std::to_string(i + 1);
            const std::string& tag = poly[i].second;
            labels[g.id] = tag == "s3" || tag == "s5" ? h.side : tag == "s4" ? h.bottom : h.inner;
            g.kind = kernel::Segment3::Kind::Line;
            g.p1 = p.plane.toWorld(poly[i].first);
            g.p2 = p.plane.toWorld(poly[(i + 1) % poly.size()].first);
            p.outer.segments.push_back(g);
        }
        auto res = kernel::build(c.k).revolve(p, kernel::Axis{o, F.linear() * Vec3::UnitZ()}, kernel::RevolveExtent{kernel::RevolveExtent::Kind::Full, 0});
        if (!res) return res.error();
        Built tool{res->shape, generatedBases(*res, labels, h.inner, h.inner), 0};
        if (auto st = applyBoolean(c, cur, kernel::BoolKind::Subtract, tool); !st) return st.error();
    }
    return okStatus();
}

Status applyForms(const Ctx& c, const Model& m, int index, const Transform3& F, Built& cur) {
    for (const auto& f : m.forms) {
        if (f.wall != index) continue;
        auto fb = formBody(c.k, f, c.T, F);
        if (!fb) return fb.error();
        auto all = [&](const kernel::Shape& s) { return std::vector<std::string>(size_t(kernel::topology(c.k).counts(s).faces), f.label); };
        Built tool{fb->body, all(fb->body), 0};
        if (!fb->shell) {
            if (auto st = applyBoolean(c, cur, kernel::BoolKind::Union, tool); !st) return st.error();
            continue;
        }
        auto sh = kernel::build(c.k).shell(fb->body, fb->remove, c.T, false, c.cancel);
        if (!sh) return sh.error();
        if (auto st = applyBoolean(c, cur, kernel::BoolKind::Subtract, tool); !st) return st.error();
        Built cap{sh->shape, all(sh->shape), 0};
        if (auto st = applyBoolean(c, cur, kernel::BoolKind::Union, cap); !st) return st.error();
    }
    return okStatus();
}

}

namespace {

Point3 mapPoint(const kernel::DevelopMap& m, double a, double b) {
    const Vec3 yRef = m.axis.cross(m.xRef);
    switch (m.kind) {
        case kernel::DevelopMap::Kind::Plane: return m.origin + a * m.xRef + b * yRef;
        case kernel::DevelopMap::Kind::Cylinder: {
            const double psi = a / m.radius;
            return m.origin + m.radius * (std::cos(psi) * m.xRef + std::sin(psi) * yRef) + b * m.axis;
        }
        case kernel::DevelopMap::Kind::Cone: {
            const double sa = std::sin(m.halfAngle), ca = std::cos(m.halfAngle);
            const Point3 A = m.origin - (m.radius / std::tan(m.halfAngle)) * m.axis;
            const double rho0 = m.radius / sa, rho = std::hypot(a, b + rho0), psi = std::atan2(a, b + rho0) / sa;
            return A + rho * (sa * (std::cos(psi) * m.xRef + std::sin(psi) * yRef) + ca * m.axis);
        }
    }
    return m.origin;
}

Point2 curvePointAt(const kernel::Curve2& c, double u) {
    switch (c.kind) {
        case kernel::Curve2::Kind::Line: return c.p1 + u * (c.p2 - c.p1);
        case kernel::Curve2::Kind::Arc: {
            const double a0 = std::atan2(c.start.y() - c.center.y(), c.start.x() - c.center.x());
            double a1 = std::atan2(c.end.y() - c.center.y(), c.end.x() - c.center.x());
            if (a1 <= a0) a1 += 2 * PI;
            const double t = a0 + u * (a1 - a0);
            return c.center + c.radius * Vec2(std::cos(t), std::sin(t));
        }
        case kernel::Curve2::Kind::Circle: return c.center + c.radius * Vec2(std::cos(2 * PI * u), std::sin(2 * PI * u));
        case kernel::Curve2::Kind::Spline: {
            const spline::Flat f = spline::expand(c.spline);
            return spline::eval(f, f.a + u * (f.b - f.a));
        }
        default: return c.p;
    }
}

Point2 curveMiddle(const kernel::Curve2& c) {
    switch (c.kind) {
        case kernel::Curve2::Kind::Line: return (c.p1 + c.p2) / 2;
        case kernel::Curve2::Kind::Arc: {
            const double a0 = std::atan2(c.start.y() - c.center.y(), c.start.x() - c.center.x());
            double a1 = std::atan2(c.end.y() - c.center.y(), c.end.x() - c.center.x());
            if (a1 <= a0) a1 += 2 * PI;
            const double t = (a0 + a1) / 2;
            return c.center + c.radius * Vec2(std::cos(t), std::sin(t));
        }
        case kernel::Curve2::Kind::Circle: return c.center + Vec2(c.radius, 0);
        case kernel::Curve2::Kind::Spline: {
            const spline::Flat f = spline::expand(c.spline);
            return spline::eval(f, (f.a + f.b) / 2);
        }
        default: return c.p;
    }
}

void splitClosedSplines(Loop& l) {
    Loop out;
    for (const auto& s : l) {
        if (s.kind != Seg::Kind::Spline || (s.a - s.b).norm() > SHEET_JOIN_TOL || s.curve.poles.size() < 4) {
            out.push_back(s);
            continue;
        }
        const spline::Flat f = spline::expand(s.curve);
        const double t[4] = {f.a, f.a + (f.b - f.a) / 3, f.a + 2 * (f.b - f.a) / 3, f.b};
        std::vector<Seg> parts;
        for (int i = 0; i < 3; ++i) {
            Seg h = s;
            h.curve = spline::compress(spline::segment(f, t[i], t[i + 1]));
            h.a = i == 0 ? s.a : spline::eval(f, t[i]);
            h.b = i == 2 ? s.a : spline::eval(f, t[i + 1]);
            h.curve.poles.front() = h.a, h.curve.poles.back() = h.b;
            parts.push_back(std::move(h));
        }
        if (s.rev) std::reverse(parts.begin(), parts.end());
        out.insert(out.end(), parts.begin(), parts.end());
    }
    l = std::move(out);
}

}

Result<std::vector<SectionCut>> sectionCuts(const kernel::Kernel& k, const Model& m, const kernel::Shape& tool,
                                            const std::function<std::string(const Point3&)>& label, const Cancel* cancel,
                                            const std::optional<Vec3>& dir) {
    const double T = m.params.thickness;
    std::vector<SectionCut> out;
    auto shiftAt = [&](const kernel::DevelopMap& map, double a, double b) {
        if (!dir) return 0.0;
        constexpr double h = 1e-4;
        const Vec3 da = mapPoint(map, a + h, b) - mapPoint(map, a - h, b);
        const Vec3 db = mapPoint(map, a, b + h) - mapPoint(map, a, b - h);
        const Vec3 n = da.cross(db);
        if (n.norm() <= 0) return 0.0;
        const double c = std::min(1.0, std::abs(n.normalized().dot(dir->normalized())));
        return c <= 1e-12 ? T * 1e12 : T * std::sqrt(std::max(0.0, 1 - c * c)) / c;
    };
    for (size_t i = 0; i < m.pieces.size(); ++i) {
        const Piece& pc = m.pieces[i];
        if (pc.region.outer.empty() || pc.kind == Piece::Kind::Ruled) continue;
        const Transform3 F = fold(m, int(i));
        kernel::DevelopMap map;
        Plane frame;
        int wall = int(i);
        if (pc.kind == Piece::Kind::Roll) {
            map = foldedMap(pc.roll, F);
        } else if (pc.kind == Piece::Kind::Wall) {
            map.kind = kernel::DevelopMap::Kind::Plane;
            map.origin = F * Vec3(0, 0, T / 2);
            map.axis = (F.linear() * Vec3::UnitZ()).normalized();
            map.xRef = (F.linear() * Vec3::UnitX()).normalized();
        } else {
            if (pc.ba < kernel::KERNEL_MIN_DIMENSION) continue;
            if (pieceMap(pc) == PieceMap::Cone ? std::min(pc.radius, pc.radius2) < kernel::KERNEL_MIN_DIMENSION
                                               : pc.radius + m.params.kFactor * T < kernel::KERNEL_MIN_DIMENSION)
                continue;
            auto zd = zoneDevelop(pc, T, m.params.kFactor);
            if (!zd) return zd.error();
            map = zd->map;
            map.origin = F * map.origin;
            map.axis = (F.linear() * map.axis).normalized();
            map.xRef = (F.linear() * map.xRef).normalized();
            frame = zd->frame;
            wall = pc.parent;
        }
        std::map<std::string, std::string> unused;
        const kernel::Profile region = developedProfile(pc.region, frame, unused);
        auto parts = kernel::develop(k).sectionCurvesOnFace(tool, map, region, cancel);
        if (!parts) return parts.error();
        for (const auto& part : *parts) {
            kernel::Profile p;
            p.plane = frame;
            std::map<std::string, std::string> labels;
            double slope = 0;
            auto loop = [&](const std::vector<kernel::DevelopedCurve>& curves, kernel::Loop3& l) {
                for (const auto& dc : curves) {
                    const kernel::Curve2& c = dc.curve;
                    kernel::Segment3 g;
                    g.id = "k" + std::to_string(labels.size() + 1);
                    const Point2 mid = curveMiddle(c);
                    labels[g.id] = label(mapPoint(map, mid.x(), mid.y()));
                    if (dir)
                        for (int si = 0; si < SHEET_CUT_SLOPE_SAMPLES; ++si) {
                            const Point2 q = curvePointAt(c, (si + 0.5) / SHEET_CUT_SLOPE_SAMPLES);
                            slope = std::max(slope, shiftAt(map, q.x(), q.y()));
                        }
                    g.reversed = dc.reversed;
                    switch (c.kind) {
                        case kernel::Curve2::Kind::Line:
                            g.kind = kernel::Segment3::Kind::Line;
                            g.p1 = frame.toWorld(c.p1), g.p2 = frame.toWorld(c.p2);
                            break;
                        case kernel::Curve2::Kind::Arc:
                            g.kind = kernel::Segment3::Kind::Arc;
                            g.center = frame.toWorld(c.center), g.radius = c.radius;
                            g.start = frame.toWorld(c.start), g.end = frame.toWorld(c.end);
                            break;
                        case kernel::Curve2::Kind::Circle:
                            g.kind = kernel::Segment3::Kind::Circle;
                            g.center = frame.toWorld(c.center), g.radius = c.radius;
                            break;
                        case kernel::Curve2::Kind::Spline:
                            g.kind = kernel::Segment3::Kind::Spline;
                            for (const auto& q : c.spline.poles) g.poles.push_back(frame.toWorld(q));
                            g.weights = c.spline.weights, g.knots = c.spline.knots, g.mults = c.spline.mults;
                            g.degree = c.spline.degree;
                            break;
                        default: return false;
                    }
                    l.segments.push_back(g);
                }
                return true;
            };
            if (!loop(part.outer, p.outer)) return Error("KERNEL_OPERATION_FAILED").with("name", std::string("sectionCurvesOnFace"));
            for (const auto& h : part.holes) {
                p.holes.emplace_back();
                if (!loop(h, p.holes.back())) return Error("KERNEL_OPERATION_FAILED").with("name", std::string("sectionCurvesOnFace"));
            }
            auto rg = regionFromProfile(p, Transform3::Identity(), [&](const std::string& id) { return labels[id]; });
            if (!rg) return Error("KERNEL_OPERATION_FAILED").with("name", std::string("sectionCurvesOnFace"));
            splitClosedSplines(rg->outer);
            for (auto& h : rg->holes) splitClosedSplines(h);
            out.push_back({std::move(*rg), wall, slope});
        }
    }
    return out;
}

Result<std::vector<Built>> buildPieces(const kernel::Kernel& k, const Model& m0, bool flat, const BooleanBases& boolBases,
                                       const Cancel* cancel, std::vector<int>* missedCorners, bool perforation) {
    std::optional<Model> noTool;
    if (!flat && std::any_of(m0.cuts.begin(), m0.cuts.end(), [](const Cut& cut) { return cut.byTool; })) {
        noTool = m0;
        auto& cs = noTool->cuts;
        cs.erase(std::remove_if(cs.begin(), cs.end(), [](const Cut& cut) { return cut.byTool; }), cs.end());
    }
    const Model& m = noTool ? *noTool : m0;
    const Ctx c{k, boolBases, cancel, m.params.thickness};
    const PerfLayout perf = perforate(m);
    auto perfReaches = [&](const PerfCut& pc, int piece) {
        if (pc.slot && !perforation) return false;
        if (pc.bend == piece) return true;
        if (pc.only) return false;
        if (pc.slot) return false;
        const int bp = m.pieces[size_t(pc.bend)].parent;
        return (piece == bp && pc.wall) || m.pieces[size_t(piece)].parent == pc.bend;
    };
    const std::vector<EndCut> ends = endReliefs(m);
    auto extraFor = [&](int piece) {
        std::vector<ExtraCut> x;
        for (const auto& pc : perf.cuts)
            if (perfReaches(pc, piece)) x.push_back({&pc.region, featureOf(firstLabel(pc.region))});
        for (const auto& ec : ends)
            if (std::find(ec.pieces.begin(), ec.pieces.end(), piece) != ec.pieces.end())
                x.push_back({&ec.region, featureOf(firstLabel(ec.region))});
        return x;
    };
    std::vector<Built> out;
    for (size_t i = 0; i < m.pieces.size(); ++i) {
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        const Piece& p = m.pieces[i];
        Result<Built> b = Error("KERNEL_INTERNAL");
        if (p.kind == Piece::Kind::Ruled) {
            b = flat ? prism(c, m, p.region, p.ops, m.root, p.faceA, p.faceB, extraFor(int(i))) : ruledBody(c, p, fold(m, int(i)));
        } else if (p.kind == Piece::Kind::Roll) {
            b = flat ? prism(c, m, p.region, p.ops, m.root, p.faceA, p.faceB, extraFor(int(i))) : rolledRoll(c, m, p, fold(m, int(i)), extraFor(int(i)));
        } else if (p.kind == Piece::Kind::Wall) {
            const Transform3 F = flat ? m.root : fold(m, int(i));
            b = prism(c, m, p.region, p.ops, F, p.faceA, p.faceB, extraFor(int(i)), !flat);
            if (b && !m.corners.empty())
                if (auto st = applyCorners(c, m, int(i), F, *b, flat ? nullptr : missedCorners); !st) return st.error();
            if (b && !flat && !m.holeForms.empty())
                if (auto st = applyHoleForms(c, m, int(i), F, *b); !st) return st.error();
            if (b && !flat && !m.forms.empty())
                if (auto st = applyForms(c, m, int(i), F, *b); !st) return st.error();
        } else if (flat) {
            if (p.ba < kernel::KERNEL_MIN_DIMENSION) continue;
            b = prism(c, m, p.region, {}, m.root, p.up ? p.faceOut : p.faceIn, p.up ? p.faceIn : p.faceOut, extraFor(int(i)));
        } else {
            b = rolled(c, m, p, fold(m, int(i)), extraFor(int(i)));
            if (!b && b.error().code == "KERNEL_OPERATION_FAILED" && b.error().stringParam("detail") &&
                *b.error().stringParam("detail") == "empty")
                continue;
        }
        if (!b) return b.error();
        const bool one = m.pieces.size() == 1 && (p.kind == Piece::Kind::Roll || p.kind == Piece::Kind::Ruled);
        b->volume = one ? regionArea(p.region) * c.T : kernel::mass(k).volume(b->shape);
        b->piece = int(i);
        out.push_back(std::move(*b));
    }
    return out;
}

std::vector<OverlapPlace> overlapPlaces(const kernel::Kernel& k, const std::vector<Built>& pieces, double minVolume, const Cancel* cancel) {
    std::vector<BBox3> boxes;
    boxes.reserve(pieces.size());
    for (const auto& p : pieces) boxes.push_back(kernel::measure(k).bbox(p.shape));
    std::vector<OverlapPlace> out;
    for (size_t i = 0; i < pieces.size(); ++i)
        for (size_t j = i + 1; j < pieces.size(); ++j) {
            if (cancelled(cancel)) return out;
            if (!boxes[i].intersects(boxes[j])) continue;
            auto r = kernel::booleans(k).boolean(kernel::BoolKind::Intersect, pieces[i].shape, pieces[j].shape);
            if (!r || r->shape.null()) continue;
            const double v = kernel::mass(k).volume(r->shape);
            if (!(v > minVolume)) continue;
            const bool swap = pieces[j].piece < pieces[i].piece;
            out.push_back({swap ? pieces[j].piece : pieces[i].piece, swap ? pieces[i].piece : pieces[j].piece, r->shape, v});
        }
    return out;
}

std::optional<PieceClash> pieceClash(const kernel::Kernel& k, const Model& m, const std::vector<Built>& folded, size_t firstNew,
                                     const std::string& feature, double minVolume, const Cancel* cancel) {
    int zone = 0;
    for (const auto& bi : folded) {
        const size_t i = size_t(bi.piece);
        const Piece& pi = m.pieces[i];
        if (i < firstNew || pi.feature != feature) continue;
        if (pi.kind == Piece::Kind::Bend) ++zone;
        const BBox3 bbi = kernel::measure(k).bbox(bi.shape);
        for (const auto& bj : folded) {
            if (cancelled(cancel)) return std::nullopt;
            if (bj.piece == bi.piece) continue;
            if (!bbi.intersects(kernel::measure(k).bbox(bj.shape))) continue;
            auto inter = kernel::booleans(k).boolean(kernel::BoolKind::Intersect, bi.shape, bj.shape);
            if (!inter || inter->shape.null() || kernel::mass(k).massProperties(inter->shape).volume <= minVolume) continue;
            return PieceClash{bi.piece, bj.piece, zone};
        }
    }
    return std::nullopt;
}

std::string helpfulRelief(const kernel::Kernel& k, const Model& m, bool flat, double before, const BooleanBases& boolBases,
                          const Cancel* cancel) {
    const double tol = SHEET_OVERLAP_TOL * m.params.thickness;
    auto helps = [&](const Model& with) {
        auto pieces = buildPieces(k, with, flat, boolBases, cancel);
        if (!pieces) return false;
        double total = 0;
        for (const auto& p : overlapPlaces(k, *pieces, tol, cancel)) total += p.volume;
        return !(total > tol && total > std::max(before, 0.0) + tol);
    };
    if (!neighbourTrims(m).needed.empty()) {
        Model with = m;
        with.params.trim.on = true;
        for (auto& p : with.pieces)
            if (p.trim) p.trim->on = true;
        if (helps(with)) return "trim";
    }
    if (!m.params.edge.on) {
        Model with = m;
        with.params.edge.on = true;
        if (helps(with)) return "relief";
    }
    return {};
}

Result<FlatPattern> flatPattern(const kernel::Kernel& k, const Model& m, const kernel::Shape& flatBody) {
    const double T = m.params.thickness;
    Plane pl;
    pl.origin = m.root * Vec3(0, 0, T / 2);
    pl.x = m.root.linear() * Vec3::UnitX();
    pl.y = m.root.linear() * Vec3::UnitY();
    pl.normal = m.root.linear() * Vec3::UnitZ();
    auto curves = kernel::projection(k).planeSection(flatBody, pl, true);
    if (!curves) return curves.error();
    FlatPattern fp;
    fp.curves = std::move(*curves);
    fp.bends = bendLines(m);
    fp.area = T > 0 ? kernel::mass(k).volume(flatBody) / T : 0;
    for (const auto& f : m.forms) {
        auto c = formFootprint(k, f, T);
        if (!c) return c.error();
        fp.marks.push_back({std::move(*c), f.at, formKindName(f.tool.kind), f.feature});
    }
    return fp;
}

}
