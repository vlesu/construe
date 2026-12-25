// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "sheet/sheet.h"
#include "sheet/topo_internal.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace construe::sheet {

using namespace detail;

namespace {

struct Placed {
    const TabSlotWall* w = nullptr;
    Transform3 F = Transform3::Identity();
    double T = 0;
    Vec3 n = Vec3::UnitZ();
    Point3 o = Point3::Zero();
};

std::vector<Point2> contourPoints(const Piece& p) {
    std::vector<Point2> out;
    auto addLoop = [&](const Loop& l) {
        for (const Seg& s : l) {
            out.push_back(s.a);
            out.push_back(s.b);
            if (s.kind == Seg::Kind::Line) continue;
            if (s.kind == Seg::Kind::Spline) {
                for (const Point2& q : s.curve.poles) out.push_back(q);
                continue;
            }
            const double f0 = s.kind == Seg::Kind::Circle ? 0 : std::atan2((s.a - s.c).y(), (s.a - s.c).x());
            double f1 = s.kind == Seg::Kind::Circle ? 2 * std::numbers::pi : std::atan2((s.b - s.c).y(), (s.b - s.c).x());
            while (f1 <= f0) f1 += 2 * std::numbers::pi;
            const int n = 4 * SHEET_TAB_PROBE;
            for (int k = 0; k <= n; ++k) {
                const double phi = f0 + (f1 - f0) * k / n;
                out.push_back(s.c + s.r * Vec2(std::cos(phi), std::sin(phi)));
            }
        }
    };
    auto addRegion = [&](const Region& r) {
        addLoop(r.outer);
        for (const Loop& h : r.holes) addLoop(h);
    };
    addRegion(p.region);
    for (const PieceOp& op : p.ops)
        if (op.kind == PieceOp::Kind::Add) addRegion(op.region);
    return out;
}

struct Linear {
    double c = 0;
    Vec2 g = Vec2::Zero();
    double at(const Point2& x) const { return c + g.dot(x); }
};
Linear slabOf(const Placed& w, const Placed& other) {
    Linear l;
    l.c = (w.F * Vec3(0, 0, w.T / 2) - other.o).dot(other.n);
    const Vec3 gx = w.F.linear() * Vec3::UnitX(), gy = w.F.linear() * Vec3::UnitY();
    l.g = Vec2(gx.dot(other.n), gy.dot(other.n));
    return l;
}
Linear alongOf(const Placed& w, const Point3& O, const Vec3& D) {
    Linear l;
    l.c = (w.F * Vec3(0, 0, w.T / 2) - O).dot(D);
    const Vec3 gx = w.F.linear() * Vec3::UnitX(), gy = w.F.linear() * Vec3::UnitY();
    l.g = Vec2(gx.dot(D), gy.dot(D));
    return l;
}
Vec2 inverseOf(const Vec2& g) { return g / g.squaredNorm(); }
Point2 flatAt(const Linear& along, const Linear& slab, double u, double s) {
    return Point2((u - along.c) * inverseOf(along.g) + (s - slab.c) * inverseOf(slab.g));
}

struct Entry {
    int sigma = 0;
    double sNear = 0, sFar = 0;
};
std::optional<Entry> entryOf(const Placed& P, const Placed& N) {
    const Linear s = slabOf(P, N);
    double lo = 1e300, hi = -1e300;
    for (const Point2& x : contourPoints(P.w->piece)) lo = std::min(lo, s.at(x)), hi = std::max(hi, s.at(x));
    const double T = N.T, tol = SHEET_REC_TOL;
    if (hi > T + tol && lo >= -T && lo <= T + tol) return Entry{+1, T, 0};
    if (lo < -tol && hi >= -tol && hi <= 2 * T) return Entry{-1, 0, T};
    return std::nullopt;
}

Region rectUS(const Linear& along, const Linear& slab, double u0, double u1, double s0, double s1, const std::string& ls0,
              const std::string& ls1, const std::string& lu0, const std::string& lu1) {
    const Point2 o = flatAt(along, slab, 0, 0);
    Region r = rect(o, inverseOf(along.g), inverseOf(slab.g), u0, u1, s0, s1, ls0, ls1, lu0, lu1);
    if (along.g.x() * slab.g.y() - along.g.y() * slab.g.x() < 0) {
        std::reverse(r.outer.begin(), r.outer.end());
        for (Seg& g : r.outer) std::swap(g.a, g.b);
    }
    return r;
}

}

std::vector<TabSlotWall> modelWalls(const Model& m) {
    std::vector<TabSlotWall> out;
    for (size_t i = 0; i < m.pieces.size(); ++i) {
        if (m.pieces[i].kind != Piece::Kind::Wall) continue;
        TabSlotWall w;
        w.piece = m.pieces[i];
        w.fold = fold(m, int(i));
        w.thickness = m.params.thickness;
        w.index = int(i);
        out.push_back(std::move(w));
    }
    return out;
}

std::vector<TabSlotZone> tabSlotJoints(const Model& A, const Transform3& MA, const Model& B, const Transform3& MB,
                                       const TabSlotSpec& spec, const std::string& label) {
    return tabSlotJointsOf(modelWalls(A), MA, modelWalls(B), MB, spec, label);
}

std::vector<TabSlotZone> tabSlotJointsOf(const std::vector<TabSlotWall>& A, const Transform3& MA, const std::vector<TabSlotWall>& B,
                                         const Transform3& MB, const TabSlotSpec& spec, const std::string& label) {
    std::vector<TabSlotZone> out;
    auto place = [](const TabSlotWall& w, const Transform3& M) {
        Placed p;
        p.w = &w;
        p.F = M * w.fold;
        p.T = w.thickness;
        p.n = (p.F.linear() * Vec3::UnitZ()).normalized();
        p.o = p.F * Vec3::Zero();
        return p;
    };
    const TabSpec& ts = spec.tab;
    const double a = ts.length, c = ts.clearance, e = ts.offset < 0 ? a : ts.offset, h = ts.height, g = spec.gap;
    const double ct = spec.thicknessClearance < 0 ? c : spec.thicknessClearance;
    const double eps = SHEET_REC_TOL * 10;
    int zoneNo = 0;
    for (size_t ia = 0; ia < A.size(); ++ia) {
        for (size_t ib = 0; ib < B.size(); ++ib) {
            const Placed pa = place(A[ia], MA), pb = place(B[ib], MB);
            if (pa.n.cross(pb.n).norm() <= SHEET_REC_ANGLE) continue;
            int tabPart = 0;
            auto en = entryOf(pa, pb);
            if (!en) {
                en = entryOf(pb, pa);
                tabPart = 1;
            }
            if (!en) continue;
            const Placed& P = tabPart == 0 ? pa : pb;
            const Placed& N = tabPart == 0 ? pb : pa;
            const Vec3 D = P.n.cross(N.n).normalized();
            const Linear sP = slabOf(P, N);
            const Point2 x0 = Point2((en->sNear - sP.c) * sP.g);
            const Point3 O = P.F * Vec3(x0.x(), x0.y(), P.T / 2);
            const Linear uP = alongOf(P, O, D), uN = alongOf(N, O, D), rN = slabOf(N, P);
            const Piece& PP = P.w->piece;
            const Piece& NP = N.w->piece;
            const double sIn = en->sNear + en->sigma * eps;
            const auto ivP = insideIntervals(PP, flatAt(uP, sP, 0, sIn), uP.g);
            const auto ivN = insideIntervals(NP, flatAt(uN, rN, 0, P.T / 2), uN.g);
            for (const auto& ip : ivP)
                for (const auto& in : ivN) {
                    const double u0 = std::max(ip.first, in.first), u1 = std::min(ip.second, in.second);
                    if (u1 - u0 <= SHEET_MIN_LENGTH) continue;
                    TabSlotZone z;
                    z.tabPart = tabPart;
                    z.tabPiece = P.w->index;
                    z.slotPiece = N.w->index;
                    z.origin = O;
                    z.dir = D;
                    z.u0 = u0;
                    z.u1 = u1;
                    const std::string zl = label + (zoneNo == 0 ? std::string() : "z" + std::to_string(zoneNo + 1));
                    ++zoneNo;
                    const double L = u1 - u0;
                    std::vector<double> starts;
                    if (L < a + 2 * e) {
                        if (L >= a + 2 * c) starts.push_back(u0 + (L - a) / 2);
                    } else {
                        int n = ts.count > 0 ? ts.count : std::max(1, int(std::floor((L - 2 * e - a) / ts.pitch + 1e-9)) + 1);
                        while (n > 1 && (L - 2 * e - a) / (n - 1) < a + 3 * c + SHEET_MIN_LENGTH) --n;
                        if (n == 1) starts.push_back(u0 + (L - a) / 2);
                        else
                            for (int i = 0; i < n; ++i) starts.push_back(u0 + e + i * (L - 2 * e - a) / (n - 1));
                    }
                    if (starts.empty()) {
                        z.warnings.push_back(Error("SHEET_TAB_SHORT").with("name", zl).with("actual", L));
                        out.push_back(std::move(z));
                        continue;
                    }
                    const int sg = en->sigma;
                    const double cs = std::abs(P.n.dot(N.n)), wP = cs * P.T / 2, wN = cs * N.T / 2;
                    const double shoulder = en->sNear + sg * (g + wP);
                    PieceOp strip;
                    strip.kind = PieceOp::Kind::Subtract;
                    strip.region = rectUS(uP, sP, u0, u1, shoulder, en->sFar - sg * (N.T + h + wP + 1), zl + "j", zl + "j", zl + "j", zl + "j");
                    z.tabOps.push_back(std::move(strip));
                    bool skipped = false;
                    const double d = ts.reliefDiameter > 0 ? ts.reliefDiameter : N.T / 2;
                    for (size_t i = 0; i < starts.size(); ++i) {
                        const double t = starts[i];
                        bool ok = true;
                        for (double u : {t, t + a / 2, t + a}) ok = ok && insidePiece(PP, flatAt(uP, sP, u, sIn), -SHEET_MATCH_TOL);
                        for (double u : {t - c, t + a / 2, t + a + c}) ok = ok && insidePiece(NP, flatAt(uN, rN, u, P.T / 2), -SHEET_MATCH_TOL);
                        if (!ok) {
                            skipped = true;
                            continue;
                        }
                        const std::string no = std::to_string(i + 1), tl = zl + "t", ul = zl + "u";
                        PieceOp tab;
                        tab.kind = PieceOp::Kind::Add;
                        tab.region = rectUS(uP, sP, t, t + a, shoulder, en->sFar - sg * (h + wP), tl + "s" + no, tl + "e" + no, tl + "l" + no, tl + "r" + no);
                        z.tabOps.push_back(std::move(tab));
                        const double r0 = -ct / 2 - wN, r1 = P.T + ct / 2 + wN;
                        PieceOp slot;
                        slot.kind = PieceOp::Kind::Subtract;
                        slot.region = rectUS(uN, rN, t - c, t + a + c, r0, r1, ul + "s" + no, ul + "e" + no, ul + "l" + no, ul + "r" + no);
                        if (ts.relief == SlotRelief::Dogbone) {
                            const Point2 ctr = flatAt(uN, rN, t + a / 2, (r0 + r1) / 2);
                            int k = 0;
                            for (double u : {t - c, t + a + c})
                                for (double r : {r0, r1}) {
                                    const Point2 corner = flatAt(uN, rN, u, r);
                                    ++k;
                                    if (!insidePiece(NP, corner, -SHEET_MATCH_TOL)) continue;
                                    PieceOp rel;
                                    rel.kind = PieceOp::Kind::Subtract;
                                    rel.region = circleRegion(corner + (d / 2 - SHEET_TOOL_MARGIN) * (corner - ctr).normalized(), d / 2,
                                                              ul + "d" + no + "_" + std::to_string(k));
                                    z.slotOps.push_back(std::move(rel));
                                }
                        }
                        z.slotOps.push_back(std::move(slot));
                        ++z.tabs;
                    }
                    if (skipped) z.warnings.push_back(Error("SHEET_TAB_SKIPPED").with("name", zl));
                    out.push_back(std::move(z));
                }
        }
    }
    return out;
}

}
