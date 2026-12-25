// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen_assembly/mate_detail.h"
#include "kernel/operation_params.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/types.h"

#include <Eigen/Geometry>

#include <algorithm>

namespace construe::regen::mate_detail {

void selectBranches(MateSystem& S) {
    auto& unk = S.unk;
    auto& rms = S.rms;
    auto& sys = S.sys;
    auto& claims = S.claims;
    auto bboxCenter = [&](const std::string& top) { return S.bboxCenter(top); };
    const bool noBranches = S.check || S.opts.translationOnly;
    for (int pass = 0; pass < (noBranches ? 0 : 2); ++pass)
        for (auto& r : rms) {
            const auto& m = *r.m;
            if (r.general) continue;
            const bool planes = r.a.prim.kind == Prim::Kind::Plane && r.b.prim.kind == Prim::Kind::Plane;
            const bool axes = (r.a.prim.kind == Prim::Kind::Axis || r.a.prim.kind == Prim::Kind::Line) &&
                              (r.b.prim.kind == Prim::Kind::Axis || r.b.prim.kind == Prim::Kind::Line);
            const bool directed = r.a.prim.kind != Prim::Kind::Point && r.b.prim.kind != Prim::Kind::Point;
            const bool skew = m.type() == "distance" && m.nonParallel() &&
                              distancePair(m.type(), r.a.prim, m.refModes()[0], r.b.prim, m.refModes()[1], distOptions(m)).skew;
            const bool oriented = ((m.type() == "coincident" || m.type() == "distance" || m.type() == "concentric") && (planes || axes) && !skew) ||
                                  (m.type() == "angle" && r.angleParallel && directed);
            const bool parallelType = oriented || (m.type() == "parallel" && directed);
            if (!parallelType || planes != (pass == 0)) continue;
            const double s = m.type() == "angle" ? (r.theta < PI / 2 ? 1.0 : -1.0) : r.side;
            auto wOf = [&](const Ref& rf, int ui) { return ui < 0 ? rf.prim.w : Vec3(unk[size_t(ui)].base.R * rf.prim.w); };
            auto freeUnk = [&](int ui) { return ui >= 0 && unk[size_t(ui)].free; };
            if (std::abs(wOf(r.a, r.ia).normalized().dot(wOf(r.b, r.ib).normalized())) < MATE_PARALLEL_START_COS) {
                auto quarterAxis = [&](int ui, const Vec3& w, const Vec3& other) -> std::optional<Vec3> {
                    const Vec3 kk = w.normalized().cross(s * other.normalized());
                    if (kk.norm() < 0.5) return std::nullopt;
                    const auto it = claims.find(ui);
                    if (it != claims.end())
                        for (const Vec3& c : it->second)
                            if (c.normalized().cross(kk.normalized()).norm() > 1e-9) return std::nullopt;
                    return kk.normalized();
                };
                const Vec3 wa0 = wOf(r.a, r.ia), wb0 = wOf(r.b, r.ib);
                int target = -1;
                std::optional<Vec3> axis;
                if (freeUnk(r.ib) && (axis = quarterAxis(r.ib, wb0, wa0))) target = r.ib;
                else if (freeUnk(r.ia) && r.ia != r.ib && (axis = quarterAxis(r.ia, wa0, wb0))) target = r.ia;
                if (target >= 0) {
                    Unknown& u = unk[size_t(target)];
                    const Vec3 c = bboxCenter(u.path);
                    const Eigen::Matrix3d Rq = Eigen::AngleAxisd(PI / 2, *axis).toRotationMatrix();
                    u.base = Motion3{Rq, c - Rq * c} * u.base;
                    if (u.first >= 0)
                        for (int i = 0; i < 3; ++i) sys.x0[size_t(u.first + i)] = u.base.t[i];
                    for (auto& cl : claims[target]) cl = Rq * cl;
                }
            }
            const Vec3 wa = wOf(r.a, r.ia), wb = wOf(r.b, r.ib);
            if (oriented && s * wa.dot(wb) < 0) {
                auto axisFor = [&](int ui, const Vec3& w) -> std::optional<Vec3> {
                    const auto it = claims.find(ui);
                    if (it == claims.end() || it->second.empty()) return orthoPair(wa).first;
                    const Vec3 c0 = it->second.front();
                    for (const Vec3& c : it->second)
                        if (c.cross(c0).norm() > 1e-9) return std::nullopt;
                    if (std::abs(c0.dot(w)) > 1e-9) return std::nullopt;
                    return c0.normalized();
                };
                int target = -1;
                std::optional<Vec3> axis;
                if (freeUnk(r.ib) && (axis = axisFor(r.ib, wb))) target = r.ib;
                else if (freeUnk(r.ia) && r.ia != r.ib && (axis = axisFor(r.ia, wa))) target = r.ia;
                if (target >= 0) {
                    Unknown& u = unk[size_t(target)];
                    const Vec3 c = bboxCenter(u.path);
                    const Eigen::Matrix3d Rf = Eigen::AngleAxisd(PI, *axis).toRotationMatrix();
                    u.base = Motion3{Rf, c - Rf * c} * u.base;
                    if (u.first >= 0)
                        for (int i = 0; i < 3; ++i) sys.x0[size_t(u.first + i)] = u.base.t[i];
                    for (auto& cl : claims[target]) cl = Rf * cl;
                }
            }
            if (!oriented) continue;
            if (freeUnk(r.ia)) claims[r.ia].push_back(wOf(r.a, r.ia));
            if (freeUnk(r.ib)) claims[r.ib].push_back(wOf(r.b, r.ib));
        }
}

void shiftCoaxialStart(MateSystem& S) {
    auto& unk = S.unk;
    auto& sys = S.sys;
    const double L = S.L;
    for (auto& r : S.rms) {
        if (S.check) break;
        const auto& m = *r.m;
        const bool axA = r.a.prim.kind == Prim::Kind::Axis || r.a.prim.kind == Prim::Kind::Line;
        const bool axB = r.b.prim.kind == Prim::Kind::Axis || r.b.prim.kind == Prim::Kind::Line;
        const bool cyl = m.type() == "gear" && axA && axB && r.a.prim.r != 0 && r.b.prim.r != 0;
        const double dist = std::abs(r.a.prim.r + r.b.prim.r);
        if (!cyl || dist < 1e-12) continue;
        auto wp = [&](const Ref& rf, int ui) { return ui < 0 ? rf.prim.p : Vec3(unk[size_t(ui)].base.apply(rf.prim.p)); };
        auto ww = [&](const Ref& rf, int ui) { return ui < 0 ? rf.prim.w : Vec3(unk[size_t(ui)].base.R * rf.prim.w); };
        const Vec3 wa = ww(r.a, r.ia).normalized();
        if ((wp(r.b, r.ib) - wp(r.a, r.ia)).cross(wa).norm() > 1e-9 * L) continue;
        const bool bFree = r.ib >= 0 && unk[size_t(r.ib)].free;
        const int target = bFree ? r.ib : (r.ia >= 0 && unk[size_t(r.ia)].free ? r.ia : -1);
        if (target < 0) continue;
        Unknown& u = unk[size_t(target)];
        const Vec3 shift = orthoPair(wa).first * (bFree ? dist : -dist);
        u.base = Motion3{Eigen::Matrix3d::Identity(), shift} * u.base;
        if (u.first >= 0)
            for (int i = 0; i < 3; ++i) sys.x0[size_t(u.first + i)] = u.base.t[i];
    }
}

void startAngular(MateSystem& S) {
    auto& unk = S.unk;
    auto& rms = S.rms;
    auto& sys = S.sys;
    const auto& claims = S.claims;
    const bool noBranches = S.check || S.opts.translationOnly;
    auto bboxCenter = [&](const std::string& top) { return S.bboxCenter(top); };
    {
        auto wOf = [&](const Ref& rf, int ui) { return ui < 0 ? rf.prim.w : Vec3(unk[size_t(ui)].base.R * rf.prim.w); };
        std::map<int, std::vector<Vec3>> locked = claims;
        for (const auto& r : rms) {
            if (noBranches || r.m->type() != "parallel") continue;
            if (r.ia >= 0 && unk[size_t(r.ia)].free) locked[r.ia].push_back(wOf(r.a, r.ia));
            if (r.ib >= 0 && unk[size_t(r.ib)].free) locked[r.ib].push_back(wOf(r.b, r.ib));
        }
        for (const auto& r : rms) {
            if (noBranches) break;
            const auto& m = *r.m;
            const bool angular = m.type() == "perpendicular" || (m.type() == "angle" && !r.angleParallel);
            if (!angular || r.a.prim.kind == Prim::Kind::Point || r.b.prim.kind == Prim::Kind::Point) continue;
            const Vec3 wa = wOf(r.a, r.ia).normalized(), wb = wOf(r.b, r.ib).normalized();
            if (wa.cross(wb).norm() >= MATE_ANGLE_START_SIN) continue;
            const double target = m.type() == "perpendicular" ? PI / 2 : r.theta;
            const double alpha = wa.dot(wb) > 0 ? target : PI - target;
            auto axisFor = [&](int ui, const Vec3& w) -> std::optional<Vec3> {
                const auto it = locked.find(ui);
                if (it == locked.end() || it->second.empty()) return orthoPair(wa).first;
                for (const Vec3& c : it->second) {
                    if (std::abs(c.normalized().dot(w)) > 1e-9) continue;
                    bool allParallel = true;
                    for (const Vec3& c2 : it->second) allParallel = allParallel && c2.cross(c).norm() <= 1e-9 * c.norm() * c2.norm();
                    if (allParallel) return c.normalized();
                    return std::nullopt;
                }
                return std::nullopt;
            };
            int target_ = -1;
            std::optional<Vec3> axis;
            if (r.ib >= 0 && unk[size_t(r.ib)].free && (axis = axisFor(r.ib, wb))) target_ = r.ib;
            else if (r.ia >= 0 && unk[size_t(r.ia)].free && r.ia != r.ib && (axis = axisFor(r.ia, wa))) target_ = r.ia;
            if (target_ < 0) continue;
            Unknown& u = unk[size_t(target_)];
            const Vec3 c = bboxCenter(u.path);
            const Eigen::Matrix3d Rf = Eigen::AngleAxisd(alpha, *axis).toRotationMatrix();
            u.base = Motion3{Rf, c - Rf * c} * u.base;
            if (u.first >= 0)
                for (int i = 0; i < 3; ++i) sys.x0[size_t(u.first + i)] = u.base.t[i];
            for (auto& cl : locked[target_]) cl = Rf * cl;
        }
    }
}

void startCsys(MateSystem& S) {
    if (S.check || S.opts.translationOnly) return;
    for (const auto& r : S.rms) {
        if (r.m->type() != "csys" || !r.a.prim.frame || !r.b.prim.frame) continue;
        const bool moveB = S.freeUnknown(r.ib);
        if (!moveB && (!S.freeUnknown(r.ia) || r.ia == r.ib)) continue;
        const Ref& mv = moveB ? r.b : r.a;
        const Ref& to = moveB ? r.a : r.b;
        const int um = moveB ? r.ib : r.ia, ut = moveB ? r.ia : r.ib;
        auto frameAt = [&](const Ref& rf, int ui) {
            Ref xr = rf;
            xr.prim.w = rf.prim.x;
            const Vec3 z = S.startDir(rf, ui).normalized(), x = S.startDir(xr, ui).normalized();
            Eigen::Matrix3d F;
            F.col(0) = x, F.col(1) = z.cross(x), F.col(2) = z;
            return std::pair{F, S.startPoint(rf, ui)};
        };
        const auto [Fm, om] = frameAt(mv, um);
        const auto [Ft, ot] = frameAt(to, ut);
        const Eigen::Matrix3d R = Ft * Fm.transpose();
        S.moveStart(um, Motion3{R, ot - R * om});
    }
}

}
