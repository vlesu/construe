// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "sheet/sheet.h"

#include "base_geom/constants.h"
#include "base_geom/geom2.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace construe::sheet {

namespace {

using geom2::perp;

std::string tag(const std::string& feature, const std::string& t) { return feature + ".sheet(" + t + ")"; }

Seg lineSeg(const Point2& a, const Point2& b, const std::string& lab) {
    Seg s;
    s.kind = Seg::Kind::Line;
    s.a = a;
    s.b = b;
    s.label = lab;
    return s;
}

Region polygon(const std::vector<Point2>& pts, const std::function<std::string(int)>& lab) {
    Region r;
    for (size_t i = 0; i < pts.size(); ++i) {
        const Point2& a = pts[i];
        const Point2& b = pts[(i + 1) % pts.size()];
        if ((b - a).norm() <= SHEET_MIN_LENGTH) continue;
        r.outer.push_back(lineSeg(a, b, lab(int(i) + 1)));
    }
    return r;
}

bool segLabelIs(const Region& r, const std::string& base) {
    for (const auto& s : r.outer)
        if (s.label == base) return true;
    for (const auto& h : r.holes)
        for (const auto& s : h)
            if (s.label == base) return true;
    return false;
}

struct FlangeAt {
    int wall = -1, zone = -1;
    const FlangeRec* rec = nullptr;
    EdgeOnWall edge;
    double d = 0;
};

std::optional<FlangeAt> flangeOf(const Model& m, int wall, bool& hem) {
    hem = false;
    if (wall < 0 || size_t(wall) >= m.pieces.size()) return std::nullopt;
    const Piece& w = m.pieces[size_t(wall)];
    if (w.kind != Piece::Kind::Wall || w.parent < 0) return std::nullopt;
    const Piece& z = m.pieces[size_t(w.parent)];
    if (z.kind != Piece::Kind::Bend) return std::nullopt;
    const bool cone = pieceMap(z) == PieceMap::Cone;
    const double T = m.params.thickness;
    for (const auto& rec : m.flanges) {
        if (rec.feature != z.feature) continue;
        const bool isHem = rec.spec.hem != Hem::None;
        const double d = isHem ? hemSetback(rec.spec.position, rec.spec.angle, rec.spec.radius, T)
                               : setback(rec.spec.position, rec.spec.angle, rec.spec.radius, T);
        for (const auto& e : rec.edges) {
            if (e.piece != z.parent) continue;
            if (cone) {
                if (std::abs((z.origin - e.q1).dot(e.out) + d) > SHEET_MATCH_TOL) continue;
            } else {
                if ((e.out - z.out).norm() > 1e-9) continue;
                if ((Point2(e.q1 - d * e.out) - z.origin).norm() > SHEET_MATCH_TOL) continue;
            }
            if (isHem || rec.spec.angle >= PI - SHEET_ANGLE_TOL) {
                hem = true;
                return std::nullopt;
            }
            FlangeAt f;
            f.wall = wall;
            f.zone = w.parent;
            f.rec = &rec;
            f.edge = e;
            f.d = d;
            return f;
        }
    }
    return std::nullopt;
}

std::pair<double, double> extent(const Region& r, const Point2& o, const Vec2& dir) {
    double lo = std::numeric_limits<double>::infinity(), hi = -lo;
    auto take = [&](const Point2& p) {
        const double t = (p - o).dot(dir);
        lo = std::min(lo, t), hi = std::max(hi, t);
    };
    for (const auto& s : r.outer) {
        if (s.kind == Seg::Kind::Line) take(s.a), take(s.b);
        else if (s.kind == Seg::Kind::Spline) for (const auto& q : s.curve.poles) take(q);
        else take(Point2(s.c + s.r * dir)), take(Point2(s.c - s.r * dir));
    }
    return {lo, hi};
}

struct WallFrame {
    Point2 origin;
    Vec2 axis, out;
};
WallFrame wallFrame(const Model& m, int zone) {
    const Piece& z = m.pieces[size_t(zone)];
    const ZoneFrame f = zoneFrame(m, zone);
    if (!f.cone) return {z.origin, z.axis, z.out};
    const Vec2 axis = (f.at(1, z.ba) - f.at(0, z.ba)).normalized();
    const Vec2 out = (f.at(0, z.ba + 1) - f.at(0, z.ba)).normalized();
    return {Point2(f.at(0, z.ba) - z.ba * out), axis, out};
}

std::pair<Point2, Vec2> zoneLine(const Model& m, int zone, double s) {
    const Piece& z = m.pieces[size_t(zone)];
    const ZoneFrame f = zoneFrame(m, zone);
    if (!f.cone) return {Point2(z.origin + s * z.out), z.axis};
    return {f.cone->apex, (f.at(z.w1, s) - f.at(z.w0, s)).normalized()};
}

Status reshapeCone(Model& m, int zone, double w0, double w1) {
    Piece& z = m.pieces[size_t(zone)];
    const double r0 = z.radius, r1 = z.radius2, a = z.w0, b = z.w1;
    auto r = [&](double w) { return r0 + (r1 - r0) * (w - a) / (b - a); };
    z.radius = r(w0), z.radius2 = r(w1), z.w0 = w0, z.w1 = w1;
    auto cz = coneZone(z, m.params.thickness, m.params.kFactor);
    if (!cz) return cz.error();
    z.ba = cz->phi * cz->l0;
    z.region = coneSectorRegion(*cz, coneSector(*cz), z.faceS, z.faceR, z.faceE, z.faceL);
    return okStatus();
}

}

std::optional<int> flangeWallOfBase(const Model& m, const std::string& base) {
    for (size_t i = 0; i < m.pieces.size(); ++i) {
        const Piece& p = m.pieces[i];
        if (p.kind == Piece::Kind::Wall) {
            bool hit = p.faceA == base || p.faceB == base || segLabelIs(p.region, base);
            for (const auto& op : p.ops)
                if (!hit && op.kind == PieceOp::Kind::Add) hit = segLabelIs(op.region, base);
            if (hit) return int(i);
        } else if (p.faceIn == base || p.faceOut == base || p.faceL == base || p.faceR == base || p.faceS == base ||
                   p.faceE == base) {
            for (size_t j = 0; j < m.pieces.size(); ++j)
                if (m.pieces[j].kind == Piece::Kind::Wall && m.pieces[j].parent == int(i)) return int(j);
            return std::nullopt;
        }
    }
    return std::nullopt;
}

Status closeCorner(Model& m, int w1, int w2, const CornerSpec& spec, const std::string& F, const std::vector<std::string>& names) {
    const double T = m.params.thickness;
    const std::vector<std::string> ids = names;
    FlangeAt fl[2];
    for (int i = 0; i < 2; ++i) {
        bool hem = false;
        auto f = flangeOf(m, i == 0 ? w1 : w2, hem);
        if (!f) {
            Error e = Error("SHEET_CORNER_FLANGE").with("name", names.at(size_t(i))).with("ids", std::vector<std::string>{names.at(size_t(i))});
            if (hem) e = e.with("detail", std::string("hem"));
            return e;
        }
        fl[i] = *f;
    }
    const Error notAdjacent = Error("SHEET_CORNER_NOT_ADJACENT").with("ids", ids);
    const EdgeOnWall &e1 = fl[0].edge, &e2 = fl[1].edge;
    const Piece &z1 = m.pieces[size_t(fl[0].zone)], &z2 = m.pieces[size_t(fl[1].zone)];
    if (fl[0].zone == fl[1].zone || e1.piece != e2.piece || e1.onB != e2.onB || z1.up != z2.up) return notAdjacent;
    if (std::abs(geom2::cross2(perp(e1.out), perp(e2.out))) < 1e-6) return notAdjacent;
    const Vec2 a1 = perp(e1.out), a2 = perp(e2.out);
    Eigen::Matrix2d A;
    A.col(0) = a1, A.col(1) = -a2;
    const Eigen::Vector2d tt = A.inverse() * Eigen::Vector2d(e2.q1 - e1.q1);
    const Point2 C = e1.q1 + tt(0) * a1;
    int sgn[2] = {0, 0};
    double wC[2] = {0, 0};
    for (int i = 0; i < 2; ++i) {
        const EdgeOnWall& e = fl[i].edge;
        const Vec2 ax = perp(e.out);
        const double len = (e.q2 - e.q1).norm();
        wC[i] = (C - e.q1).dot(ax);
        const double reach = fl[1 - i].d + SHEET_MATCH_TOL;
        if (wC[i] >= len - SHEET_MATCH_TOL && wC[i] <= len + reach) sgn[i] = 1;
        else if (wC[i] <= SHEET_MATCH_TOL && wC[i] >= -reach) sgn[i] = -1;
        else return notAdjacent;
    }
    const double g = spec.gap;
    struct Plan {
        double uEnd = 0, uLo = 0, uHi = 0, sLo = 0, sHi = 0;
        double zInner = 0;
        Vec3 n = Vec3::UnitZ();
        double cIn = 0, cOut = 0;
        double na = 0;
        Vec3 m = Vec3::UnitZ();
        double c = 0, u0Lo = 0, u0Hi = 0, uTLo = 0, uTHi = 0;
    } plan[2];
    for (int i = 0; i < 2; ++i) {
        const int j = 1 - i;
        const Piece& wi = m.pieces[size_t(fl[i].wall)];
        const WallFrame zi = wallFrame(m, fl[i].zone);
        const Vec2 axis = zi.axis, out = zi.out;
        const double dl = sgn[i];
        const auto [wLo, wHi] = extent(wi.region, zi.origin, axis);
        const auto [sLo, sHi] = extent(wi.region, zi.origin, out);
        plan[i].uEnd = dl > 0 ? wHi : -wLo;
        plan[i].sLo = sLo, plan[i].sHi = sHi;
        const Transform3 G = fold(m, fl[i].wall).inverse() * fold(m, fl[j].wall);
        const Vec3 n = G.linear() * Vec3::UnitZ();
        const double na = n.dot(Vec3(axis.x(), axis.y(), 0));
        if (std::abs(na) < 1e-6) return notAdjacent;
        auto u = [&](double z0, double s, double z) {
            const Vec3 p0 = G * Vec3(0, 0, z0);
            const Point2 o = zi.origin + s * out;
            const Vec3 x0(o.x(), o.y(), z);
            return dl * n.dot(p0 - x0) / na;
        };
        const double sMid = (sLo + sHi) / 2;
        const double ua = u(0, sMid, T / 2), ub = u(T, sMid, T / 2);
        const double zInner = ua <= ub ? 0 : T, zOuter = ua <= ub ? T : 0;
        plan[i].zInner = zInner, plan[i].n = n, plan[i].na = na;
        plan[i].cIn = n.dot(G * Vec3(0, 0, zInner)), plan[i].cOut = n.dot(G * Vec3(0, 0, zOuter));
        const bool upper = spec.over == i;
        const bool toOuter = spec.kind == CornerKind::Overlap ? upper : !upper;
        const double z0 = toOuter ? zInner + spec.overlap * (zOuter - zInner) : zInner;
        const double shift = toOuter ? 0 : g / std::abs(na);
        auto target = [&](double s) { return std::min(u(z0, s, 0), u(z0, s, T)) - shift; };
        plan[i].uLo = target(sLo), plan[i].uHi = target(sHi);
    }
    if (spec.kind == CornerKind::Miter) {
        for (int i = 0; i < 2; ++i) {
            Plan& p = plan[i];
            const WallFrame zi = wallFrame(m, fl[i].zone);
            const double dl = sgn[i];
            const double zIn = plan[1 - i].zInner, zOut = T - zIn;
            const Vec3& n = p.n;
            const Vec2 nxy(n.x(), n.y());
            if (nxy.squaredNorm() < 1e-12) return notAdjacent;
            auto onLine = [&](double z0, double c) {
                const Vec2 q = (c - n.z() * z0) / nxy.squaredNorm() * nxy;
                return Vec3(q.x(), q.y(), z0);
            };
            const Vec3 pIn = onLine(zIn, p.cIn), pOut = onLine(zOut, p.cOut);
            const Vec3 dir = Vec3::UnitZ().cross(n);
            Vec3 mm = dir.cross(pOut - pIn);
            if (mm.norm() < 1e-12) return notAdjacent;
            mm.normalize();
            const Vec3 ax3(zi.axis.x(), zi.axis.y(), 0);
            if (mm.dot(dl * ax3) < 0) mm = -mm;
            const double ma = mm.dot(dl * ax3);
            if (std::abs(ma) < 1e-6) return notAdjacent;
            p.m = mm, p.c = mm.dot(pIn) - g / 2;
            auto u = [&](double sv, double z) {
                const Point2 o = zi.origin + sv * zi.out;
                return (p.c - mm.dot(Vec3(o.x(), o.y(), z))) / ma;
            };
            p.u0Lo = u(p.sLo, 0), p.u0Hi = u(p.sHi, 0), p.uTLo = u(p.sLo, T), p.uTHi = u(p.sHi, T);
            p.uLo = std::max(p.u0Lo, p.uTLo), p.uHi = std::max(p.u0Hi, p.uTHi);
        }
    }
    const WallFrame frames[2] = {wallFrame(m, fl[0].zone), wallFrame(m, fl[1].zone)};
    for (int i = 0; i < 2; ++i) {
        Piece& z = m.pieces[size_t(fl[i].zone)];
        const double c = fl[1 - i].d + g / 2;
        if (pieceMap(z) == PieceMap::Cone) {
            const Vec2 ea = perp(fl[i].edge.out);
            auto wAt = [&](double t) { return (t - (z.origin - fl[i].edge.q1).dot(ea)) / z.axis.dot(ea); };
            double w0 = z.w0, w1 = z.w1;
            if (sgn[i] > 0) w1 = std::min(w1, wAt(wC[i] - c));
            else w0 = std::max(w0, wAt(wC[i] + c));
            if (w1 - w0 <= SHEET_MIN_LENGTH) return Error("SHEET_FLANGE_TOO_SHORT").with("name", names.at(size_t(i)));
            if (auto st = reshapeCone(m, fl[i].zone, w0, w1); !st) return st.error();
            continue;
        }
        if (sgn[i] > 0) z.w1 = std::min(z.w1, wC[i] - c);
        else z.w0 = std::max(z.w0, wC[i] + c);
        if (z.w1 - z.w0 <= SHEET_MIN_LENGTH) return Error("SHEET_FLANGE_TOO_SHORT").with("name", names.at(size_t(i)));
        z.region = bendRect(z.origin, z.axis, z.out, z.w0, z.w1, 0, z.ba, z.faceS, z.faceE, z.faceL, z.faceR);
    }
    const double M = SHEET_TOOL_MARGIN, tol = SHEET_MATCH_TOL;
    for (int i = 0; i < 2; ++i) {
        const Plan& p = plan[i];
        Piece& w = m.pieces[size_t(fl[i].wall)];
        const WallFrame& z = frames[i];
        const double dl = sgn[i];
        auto P = [&](double u, double s) { return Point2(z.origin + (dl * u) * z.axis + s * z.out); };
        const std::string n = std::to_string(i + 1);
        if (p.uLo > p.uEnd + tol || p.uHi > p.uEnd + tol)
            w.ops.push_back({PieceOp::Kind::Add,
                             polygon({P(p.uEnd, p.sLo), P(std::max(p.uLo, p.uEnd), p.sLo), P(std::max(p.uHi, p.uEnd), p.sHi), P(p.uEnd, p.sHi)},
                                     [&](int k) { return tag(F, "x" + n + "_" + std::to_string(k)); }),
                             {}});
        if (p.uLo < p.uEnd - tol || p.uHi < p.uEnd - tol) {
            const double sA = p.sLo - M, sB = p.sHi + M;
            const double k = (p.uHi - p.uLo) / std::max(p.sHi - p.sLo, SHEET_MIN_LENGTH);
            const double uA = p.uLo + k * (sA - p.sLo), uB = p.uLo + k * (sB - p.sLo);
            const double uFar = std::max({p.uEnd, uA, uB}) + M;
            w.ops.push_back({PieceOp::Kind::Subtract, polygon({P(uA, sA), P(uFar, sA), P(uFar, sB), P(uB, sB)},
                                                              [&](int k2) { return tag(F, "t" + n + "_" + std::to_string(k2)); }),
                                    {}});
        }
        if (spec.kind == CornerKind::Miter) {
            const double sA = p.sLo - M, sB = p.sHi + M;
            auto at = [&](double uLo, double uHi, double sv) { return uLo + (uHi - uLo) * (sv - p.sLo) / std::max(p.sHi - p.sLo, SHEET_MIN_LENGTH); };
            const double a0 = at(p.u0Lo, p.u0Hi, sA), b0 = at(p.u0Lo, p.u0Hi, sB), aT = at(p.uTLo, p.uTHi, sA), bT = at(p.uTLo, p.uTHi, sB);
            const double uFar = std::max({a0, b0, aT, bT, p.uEnd}) + M;
            auto lab = [&](int) { return tag(F, "m" + n); };
            Region bottom = polygon({P(b0, sB), P(a0, sA), P(uFar, sA), P(uFar, sB)}, lab);
            Region top = polygon({P(bT, sB), P(aT, sA), P(uFar, sA), P(uFar, sB)}, lab);
            w.ops.push_back({PieceOp::Kind::Bevel, std::move(bottom), {std::move(top)}});
        }
    }
    if (spec.relief != CornerRelief::None) {
        const Piece &a = m.pieces[size_t(fl[0].zone)], &b = m.pieces[size_t(fl[1].zone)];
        auto cross = [&](double s1, double s2) {
            const auto [p1, d1] = zoneLine(m, fl[0].zone, s1);
            const auto [p2, d2] = zoneLine(m, fl[1].zone, s2);
            Eigen::Matrix2d A;
            A.col(0) = d1, A.col(1) = -d2;
            const Eigen::Vector2d t = A.inverse() * Eigen::Vector2d(p2 - p1);
            return Point2(p1 + t(0) * d1);
        };
        const Point2 C = cross(a.ba / 2, b.ba / 2);
        const double size = spec.size > 0 ? spec.size : 2 * (std::max(a.radius, b.radius) + T);
        auto lab = [&](int k) { return tag(F, "cr_" + std::to_string(k)); };
        Region rg;
        if (spec.relief == CornerRelief::Round) {
            Seg s;
            s.kind = Seg::Kind::Circle;
            s.c = C;
            s.r = size / 2;
            s.label = lab(1);
            rg.outer.push_back(s);
        } else if (spec.relief == CornerRelief::Square) {
            const Vec2 u = a.axis * (size / 2), v = a.out * (size / 2);
            rg = polygon({Point2(C - u - v), Point2(C + u - v), Point2(C + u + v), Point2(C - u + v)}, lab);
        } else {
            rg = polygon({cross(0, 0), cross(a.ba, 0), cross(a.ba, b.ba), cross(0, b.ba)}, lab);
        }
        if (rg.outer.size() >= 1 && (spec.relief == CornerRelief::Round || rg.outer.size() >= 3)) addCut(m, std::move(rg), F, fl[0].edge.piece);
    }
    return okStatus();
}

}
