// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "sheet/sheet.h"
#include "sheet/topo_internal.h"
#include "base_geom/spline.h"
#include "kernel/kernel_boolean.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_mass.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_projection.h"
#include "kernel/kernel_topology.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <limits>
#include <map>
#include <numbers>
#include <set>

namespace construe::sheet {

namespace {

using SK = kernel::SurfaceInfo::Kind;
using namespace detail;

Error recError(const std::string& detail, int face = -1) {
    Error e("SHEET_RECOGNIZE");
    e.with("detail", detail);
    if (face >= 0) e.with("face", double(face));
    return e;
}

std::vector<Seg> flatCurve(const std::vector<Point2>& p, const std::string& label) {
    Seg s;
    s.label = label;
    const Point2 a = p.front(), b = p.back();
    const bool closed = (a - b).norm() <= SHEET_REC_TOL && p.size() > 3;
    auto offLine = [&] {
        double m = 0;
        for (const auto& q : p) m = std::max(m, geom2::distToSegment(q, a, b));
        return m;
    };
    if (!closed && (b - a).norm() > SHEET_REC_TOL && offLine() <= SHEET_REC_TOL) {
        s.kind = Seg::Kind::Line, s.a = a, s.b = b;
        return {s};
    }
    if (p.size() >= 3) {
        const Point2 m1 = p[p.size() / 3], m2 = p[2 * p.size() / 3];
        const Point2 q0 = closed ? m1 : a, q1 = closed ? m2 : p[p.size() / 2], q2 = closed ? p[p.size() / 6] : b;
        const double d = 2 * (q0.x() * (q1.y() - q2.y()) + q1.x() * (q2.y() - q0.y()) + q2.x() * (q0.y() - q1.y()));
        if (std::abs(d) > 1e-12) {
            auto sq = [](const Point2& v) { return v.squaredNorm(); };
            const Point2 c((sq(q0) * (q1.y() - q2.y()) + sq(q1) * (q2.y() - q0.y()) + sq(q2) * (q0.y() - q1.y())) / d,
                           (sq(q0) * (q2.x() - q1.x()) + sq(q1) * (q0.x() - q2.x()) + sq(q2) * (q1.x() - q0.x())) / d);
            const double r = (q0 - c).norm();
            bool on = true;
            for (const auto& q : p) on = on && std::abs((q - c).norm() - r) <= SHEET_REC_TOL;
            if (on) {
                if (closed) {
                    s.kind = Seg::Kind::Circle, s.c = c, s.r = r;
                    return {s};
                }
                s.kind = Seg::Kind::Arc, s.c = c, s.r = r;
                const bool ccw = geom2::cross2(p[p.size() / 2] - a, b - a) > 0;
                s.a = ccw ? a : b, s.b = ccw ? b : a;
                return {s};
            }
        }
    }
    std::vector<Point2> pts{p.front()};
    for (size_t i = 1; i < p.size(); ++i)
        if ((p[i] - pts.back()).norm() > SHEET_REC_TOL) pts.push_back(p[i]);
    auto spl = [&](const std::vector<Point2>& q) {
        Seg g = s;
        g.kind = Seg::Kind::Spline;
        g.curve = spline::interpolate(q);
        g.a = g.curve.poles.front(), g.b = g.curve.poles.back();
        return g;
    };
    if (closed) {
        if ((pts.back() - pts.front()).norm() <= SHEET_REC_TOL) pts.back() = pts.front();
        else pts.push_back(pts.front());
        if (pts.size() < 5) return {};
        const size_t h = pts.size() / 2;
        return {spl(std::vector<Point2>(pts.begin(), pts.begin() + long(h) + 1)), spl(std::vector<Point2>(pts.begin() + long(h), pts.end()))};
    }
    if (pts.size() < 2) return {};
    return {spl(pts)};
}

}

Result<Model> recognize(const kernel::Kernel& k, const kernel::Shape& S, const std::vector<std::string>& bases, const Params& base,
                        std::optional<double> thicknessField, std::optional<double> radiusField, const std::string& feature) {
    Topo t(k, S);
    const int nf = t.faces();
    auto baseOf = [&](int f) { return size_t(f) < bases.size() ? bases[size_t(f)] : feature + ".face(" + std::to_string(f + 1) + ")"; };
    std::vector<double> area(size_t(nf), 0);
    auto point = std::vector<Point3>(size_t(nf));
    for (int f = 0; f < nf; ++f) {
        area[size_t(f)] = kernel::measure(k).faceArea(S, f);
        point[size_t(f)] = kernel::geometry(k).closestPointOnFace(S, f, kernel::measure(k).faceCentroid(S, f));
    }
    auto isPlane = [&](int f) { return t.surf[size_t(f)].kind == SK::Plane; };
    auto normal = [&](int f) { return Vec3(t.surf[size_t(f)].dir.normalized()); };
    std::vector<int> partner(size_t(nf), -1);
    std::vector<double> thick(size_t(nf), 0);
    for (int P = 0; P < nf; ++P) {
        if (!isPlane(P)) continue;
        const Vec3 n = normal(P);
        double best = std::numeric_limits<double>::infinity();
        for (int Q = 0; Q < nf; ++Q) {
            if (Q == P || !isPlane(Q) || normal(Q).dot(n) > -1 + SHEET_REC_ANGLE) continue;
            const double d = n.dot(point[size_t(P)] - t.surf[size_t(Q)].point);
            if (d <= SHEET_REC_TOL || d >= best) continue;
            if (kernel::geometry(k).distanceToFace(S, Q, point[size_t(P)] - d * n) <= SHEET_REC_TOL) best = d, partner[size_t(P)] = Q;
        }
        if (partner[size_t(P)] >= 0) thick[size_t(P)] = best;
    }
    int big = -1, bigAny = -1;
    for (int f = 0; f < nf; ++f) {
        if (!isPlane(f)) continue;
        if (bigAny < 0 || area[size_t(f)] > area[size_t(bigAny)]) bigAny = f;
        if (partner[size_t(f)] >= 0 && (big < 0 || area[size_t(f)] > area[size_t(big)])) big = f;
    }
    if (big < 0) return recError("thickness", bigAny);
    const double T = thick[size_t(big)];
    if (thicknessField && std::abs(*thicknessField - T) > SHEET_REC_TOL) {
        Error e = recError("thickness", big);
        e.with("actual", T);
        return e;
    }
    std::vector<int> wallOf(size_t(nf), -1);
    std::vector<std::pair<int, int>> walls;
    for (int f = 0; f < nf; ++f) {
        const int q = partner[size_t(f)];
        if (q < 0 || q < f || partner[size_t(q)] != f || std::abs(thick[size_t(f)] - T) > SHEET_REC_TOL ||
            std::abs(thick[size_t(q)] - T) > SHEET_REC_TOL)
            continue;
        wallOf[size_t(f)] = wallOf[size_t(q)] = int(walls.size());
        walls.push_back({f, q});
    }
    auto isSide = [&](int f) { return wallOf[size_t(f)] >= 0; };
    struct Bend {
        int in = -1, out = -1, w1 = -1, w2 = -1;
        bool cone = false;
        std::vector<int> more;
    };
    std::vector<Bend> bends;
    std::vector<int> bendOf(size_t(nf), -1);
    auto endCylinder = [&](int f) {
        for (int g : t.neighbours[size_t(f)])
            if (isSide(g) && parallelDirs(t.surf[size_t(f)].dir, normal(g))) return true;
        return false;
    };
    auto isCone = [&](int f) { return t.surf[size_t(f)].kind == SK::Cone; };
    auto isCylinder = [&](int f) { return t.surf[size_t(f)].kind == SK::Cylinder; };
    std::vector<int> stray;
    for (int f = 0; f < nf; ++f) {
        if (!isCylinder(f) || bendOf[size_t(f)] >= 0 || endCylinder(f)) continue;
        const auto& a = t.surf[size_t(f)];
        int mate = -1;
        for (int g = 0; g < nf && mate < 0; ++g) {
            if (g == f || !isCylinder(g) || bendOf[size_t(g)] >= 0) continue;
            const auto& b = t.surf[size_t(g)];
            if (!parallelDirs(a.dir, b.dir)) continue;
            const Vec3 d = b.point - a.point;
            if ((d - d.dot(a.dir.normalized()) * a.dir.normalized()).norm() > SHEET_REC_TOL) continue;
            if (std::abs(std::abs(a.radius - b.radius) - T) <= SHEET_REC_TOL) mate = g;
        }
        if (mate < 0) {
            stray.push_back(f);
            continue;
        }
        Bend b;
        b.in = t.surf[size_t(f)].radius < t.surf[size_t(mate)].radius ? f : mate;
        b.out = b.in == f ? mate : f;
        std::set<int> ws;
        for (int g : t.neighbours[size_t(b.in)])
            if (isSide(g)) {
                if (!perpendicularDirs(normal(g), t.surf[size_t(f)].dir)) return recError("bend", b.in);
                ws.insert(wallOf[size_t(g)]);
            }
        if (ws.size() != 2) return recError("bend", b.in);
        b.w1 = *ws.begin(), b.w2 = *ws.rbegin();
        int same = -1;
        for (size_t e = 0; e < bends.size() && same < 0; ++e) {
            const Bend& o = bends[e];
            if (o.cone || o.w1 != b.w1 || o.w2 != b.w2) continue;
            const auto& p = t.surf[size_t(o.in)];
            const auto& q = t.surf[size_t(b.in)];
            const Vec3 d = q.point - p.point;
            if (parallelDirs(p.dir, q.dir) && (d - d.dot(p.dir.normalized()) * p.dir.normalized()).norm() <= SHEET_REC_TOL &&
                std::abs(p.radius - q.radius) <= SHEET_REC_TOL)
                same = int(e);
        }
        if (same >= 0) {
            bends[size_t(same)].more.push_back(b.in);
            bends[size_t(same)].more.push_back(b.out);
            bendOf[size_t(f)] = bendOf[size_t(mate)] = same;
            continue;
        }
        bendOf[size_t(f)] = bendOf[size_t(mate)] = int(bends.size());
        bends.push_back(b);
    }
    auto touchesSide = [&](int f) {
        for (int g : t.neighbours[size_t(f)])
            if (isSide(g)) return true;
        return false;
    };
    auto opening = [&](int f) {
        const auto& a = t.surf[size_t(f)];
        const Vec3 e = a.dir.normalized();
        return (point[size_t(f)] - a.point).dot(e) >= 0 ? e : Vec3(-e);
    };
    auto coaxial = [&](int f, int g) {
        const auto& a = t.surf[size_t(f)];
        const auto& b = t.surf[size_t(g)];
        if (!parallelDirs(a.dir, b.dir)) return false;
        const Vec3 e = a.dir.normalized(), d = b.point - a.point;
        return (d - d.dot(e) * e).norm() <= SHEET_REC_TOL;
    };
    for (int f = 0; f < nf; ++f) {
        if (!isCone(f) || bendOf[size_t(f)] >= 0 || !touchesSide(f)) continue;
        const auto& a = t.surf[size_t(f)];
        const Vec3 e = opening(f);
        int mate = -1;
        for (int g = 0; g < nf && mate < 0; ++g) {
            if (g == f || !isCone(g) || bendOf[size_t(g)] >= 0 || !touchesSide(g) || !coaxial(f, g)) continue;
            const auto& b = t.surf[size_t(g)];
            if (std::abs(a.halfAngle - b.halfAngle) > SHEET_REC_ANGLE || opening(g).dot(e) <= 0) continue;
            if (std::abs(std::abs((b.point - a.point).dot(e)) * std::sin(a.halfAngle) - T) <= SHEET_REC_TOL) mate = g;
        }
        if (mate < 0) continue;
        Bend b;
        b.cone = true;
        b.in = (t.surf[size_t(mate)].point - a.point).dot(e) > 0 ? mate : f;
        b.out = b.in == f ? mate : f;
        std::set<int> ws;
        for (int le : t.faceLE[size_t(b.in)]) {
            const int g = t.other(le, b.in);
            if (g < 0 || !isSide(g)) continue;
            if (kernel::geometry(k).edgeCurve(S, le).kind != kernel::CurveInfo::Kind::Line) return recError("bend", b.in);
            ws.insert(wallOf[size_t(g)]);
        }
        if (ws.size() != 2) return recError("bend", b.in);
        b.w1 = *ws.begin(), b.w2 = *ws.rbegin();
        bendOf[size_t(f)] = bendOf[size_t(mate)] = int(bends.size());
        bends.push_back(b);
    }
    auto cutWall = [&](int f) {
        for (int g : t.neighbours[size_t(f)])
            if (bendOf[size_t(g)] >= 0 && !bends[size_t(bendOf[size_t(g)])].cone) return true;
        return false;
    };
    for (int f : stray)
        if (!cutWall(f)) return recError("bend", f);
    auto wallEnd = [&](int f) {
        int w = -1;
        for (int g : t.neighbours[size_t(f)]) {
            if (!isSide(g)) continue;
            if (w >= 0 && wallOf[size_t(g)] != w) return false;
            w = wallOf[size_t(g)];
        }
        if (w < 0) return false;
        const Vec3 n = normal(walls[size_t(w)].first);
        std::vector<Point3> ps = t.vertices(f);
        ps.push_back(point[size_t(f)]);
        for (const Point3& p : ps)
            if (!perpendicularDirs(kernel::geometry(k).faceNormalAt(S, f, p), n)) return false;
        return true;
    };
    for (int f = 0; f < nf; ++f) {
        const auto kind = t.surf[size_t(f)].kind;
        if (kind == SK::Plane || kind == SK::Cylinder || bendOf[size_t(f)] >= 0) continue;
        bool end = false;
        for (int g : t.neighbours[size_t(f)])
            if (bendOf[size_t(g)] >= 0 && bends[size_t(bendOf[size_t(g)])].cone) end = true;
        if (!end && !cutWall(f) && !wallEnd(f)) return recError("surface", f);
    }
    for (int f = 0; f < nf; ++f) {
        if (!isPlane(f) || isSide(f)) continue;
        bool end = true, step = false;
        for (int g : t.neighbours[size_t(f)]) {
            if (isSide(g) && !perpendicularDirs(normal(f), normal(g))) end = false;
            if (isSide(g) && parallelDirs(normal(f), normal(g)) && partner[size_t(f)] >= 0) step = true;
            if (bendOf[size_t(g)] >= 0 && !parallelDirs(normal(f), t.surf[size_t(g)].dir)) end = false;
        }
        if (!end && !step && cutWall(f)) continue;
        if (!end) return recError(step ? "thickness" : "face", f);
    }
    for (const auto& le : t.ct.logicalEdges) {
        const auto [a, b] = le.faces;
        if (a != b && isSide(a) && isSide(b) && wallOf[size_t(a)] != wallOf[size_t(b)]) return recError("corner", std::min(a, b));
    }
    if (walls.empty()) return recError("thickness", big);
    int root = 0;
    auto wallArea = [&](int w) { return std::max(area[size_t(walls[size_t(w)].first)], area[size_t(walls[size_t(w)].second)]); };
    for (int w = 1; w < int(walls.size()); ++w)
        if (wallArea(w) > wallArea(root)) root = w;
    const int rootA = walls[size_t(root)].first;
    const Vec3 z = -normal(rootA);
    Point3 org = Point3::Zero();
    {
        auto vs = t.vertices(rootA);
        std::sort(vs.begin(), vs.end(), [](const Point3& a, const Point3& b) {
            if (a.x() != b.x()) return a.x() < b.x();
            if (a.y() != b.y()) return a.y() < b.y();
            return a.z() < b.z();
        });
        if (!vs.empty()) org = vs.front();
    }
    Vec3 x = Vec3::Zero();
    double longest = 0;
    for (int le : t.faceLE[size_t(rootA)]) {
        const auto c = kernel::geometry(k).edgeCurve(S, le);
        if (c.kind != kernel::CurveInfo::Kind::Line) continue;
        const double len = (c.p2 - c.p1).norm();
        if (len > longest) longest = len, x = (c.p2 - c.p1) / len;
    }
    if (longest == 0) {
        double least = 2;
        for (const Vec3& a : {Vec3::UnitX(), Vec3::UnitY(), Vec3::UnitZ()})
            if (std::abs(a.dot(z)) < least) least = std::abs(a.dot(z)), x = a;
    }
    x = (x - x.dot(z) * z).normalized();
    Model m;
    m.params = base;
    m.params.thickness = T;
    m.root = Transform3::Identity();
    m.root.linear().col(0) = x;
    m.root.linear().col(1) = z.cross(x);
    m.root.linear().col(2) = z;
    m.root.translation() = org;
    auto contour = [&](int A, const Transform3& F) -> Result<Region> {
        const Plane P = planeOf(F);
        std::vector<Seg> segs;
        for (int le : t.faceLE[size_t(A)]) {
            auto c = kernel::projection(k).projectEdge(S, le, P, true);
            if (!c) return recError("contour", A);
            const int o = t.other(le, A);
            Seg s;
            s.label = baseOf(o);
            switch (c->kind) {
                case kernel::Curve2::Kind::Line:
                    s.kind = Seg::Kind::Line, s.a = c->p1, s.b = c->p2;
                    break;
                case kernel::Curve2::Kind::Arc:
                    s.kind = Seg::Kind::Arc, s.a = c->start, s.b = c->end, s.c = c->center, s.r = c->radius;
                    break;
                case kernel::Curve2::Kind::Circle:
                    s.kind = Seg::Kind::Circle, s.c = c->center, s.r = c->radius;
                    break;
                case kernel::Curve2::Kind::Spline:
                    s.kind = Seg::Kind::Spline, s.curve = c->spline, s.a = c->spline.poles.front(), s.b = c->spline.poles.back();
                    break;
                case kernel::Curve2::Kind::Ellipse:
                case kernel::Curve2::Kind::EllipseArc: {
                    kernel::Segment3 e;
                    const bool full = c->kind == kernel::Curve2::Kind::Ellipse;
                    e.center = Point3(c->center.x(), c->center.y(), 0);
                    e.radius = c->radius, e.minorRadius = c->minor;
                    e.xDir = Vec3(std::cos(c->angle), std::sin(c->angle), 0);
                    e.start = Point3(c->start.x(), c->start.y(), 0), e.end = Point3(c->end.x(), c->end.y(), 0);
                    s.kind = Seg::Kind::Spline;
                    s.curve = ellipseNurbs(e, Vec3::UnitZ(), full, Transform3::Identity());
                    s.a = s.curve.poles.front(), s.b = s.curve.poles.back();
                    break;
                }
                default:
                    return recError("contour", A);
            }
            segs.push_back(s);
        }
        auto loops = chainLoops(segs);
        if (!loops || loops->empty()) return recError("contour", A);
        size_t outer = 0;
        for (size_t i = 1; i < loops->size(); ++i)
            if (loopArea((*loops)[i]) > loopArea((*loops)[outer])) outer = i;
        Region r;
        r.outer = (*loops)[outer];
        for (size_t i = 0; i < loops->size(); ++i)
            if (i != outer) r.holes.push_back((*loops)[i]);
        return r;
    };
    auto wallPiece = [&](int A, int B, int parent) {
        Piece p;
        p.kind = Piece::Kind::Wall;
        p.feature = feature;
        p.parent = parent;
        p.faceA = baseOf(A);
        p.faceB = baseOf(B);
        return p;
    };
    std::vector<int> wallPieceOf(walls.size(), -1), sideA(walls.size(), -1);
    m.pieces.push_back(wallPiece(rootA, walls[size_t(root)].second, -1));
    {
        auto r = contour(rootA, m.root);
        if (!r) return r.error();
        m.pieces[0].region = std::move(*r);
    }
    wallPieceOf[size_t(root)] = 0, sideA[size_t(root)] = rootA;
    std::vector<bool> bendUsed(bends.size(), false);
    std::optional<double> firstRadius;
    auto addChild = [&](int bpi, int C, int in) -> Result<int> {
        m.pieces.push_back(wallPiece(walls[size_t(C)].first, walls[size_t(C)].second, bpi));
        const int cp = int(m.pieces.size()) - 1;
        const Transform3 FC = fold(m, cp), FCi = FC.inverse();
        auto onLevel = [&](int f, double level) {
            for (const Point3& v : t.vertices(f))
                if (std::abs((FCi * v).z() - level) > SHEET_REC_TOL) return false;
            return true;
        };
        int A = walls[size_t(C)].first, B = walls[size_t(C)].second;
        if (!(onLevel(A, 0) && onLevel(B, T))) std::swap(A, B);
        if (!(onLevel(A, 0) && onLevel(B, T))) return recError("bend", in);
        m.pieces[size_t(cp)].faceA = baseOf(A), m.pieces[size_t(cp)].faceB = baseOf(B);
        auto rg = contour(A, FC);
        if (!rg) return rg.error();
        m.pieces[size_t(cp)].region = std::move(*rg);
        wallPieceOf[size_t(C)] = cp, sideA[size_t(C)] = A;
        return cp;
    };
    auto coneBend = [&](int in, int outFace, int W, int C) -> Result<int> {
        const int wp = wallPieceOf[size_t(W)];
        const Transform3 Fi = fold(m, wp).inverse();
        int sW = -1, sC = -1, l0 = -1;
        for (int le : t.faceLE[size_t(in)]) {
            const int g = t.other(le, in);
            if (g >= 0 && wallOf[size_t(g)] == W) sW = g, l0 = le;
            if (g >= 0 && wallOf[size_t(g)] == C) sC = g;
        }
        if (sW < 0 || sC < 0) return recError("bend", in);
        const auto line = kernel::geometry(k).edgeCurve(S, l0);
        Point3 p = line.p1, q = line.p2;
        Vec3 a = Fi * p, b = Fi * q;
        bool up;
        if (std::abs(a.z() - T) <= SHEET_REC_TOL && std::abs(b.z() - T) <= SHEET_REC_TOL) up = true;
        else if (std::abs(a.z()) <= SHEET_REC_TOL && std::abs(b.z()) <= SHEET_REC_TOL) up = false;
        else return recError("bend", in);
        Vec2 axis = Vec2(b.x() - a.x(), b.y() - a.y());
        const double len = axis.norm();
        if (len <= SHEET_REC_TOL) return recError("bend", in);
        axis /= len;
        Vec2 out(axis.y(), -axis.x());
        const Vec3 gc = Fi * kernel::measure(k).faceCentroid(S, sideA[size_t(W)]);
        if ((Vec2(gc.x(), gc.y()) - Vec2(a.x(), a.y())).dot(out) > 0) {
            std::swap(p, q), std::swap(a, b);
            axis = -axis, out = -out;
        }
        const auto& cone = t.surf[size_t(in)];
        const Vec3 e = cone.dir.normalized();
        auto radiusAt = [&](const Point3& x) {
            const Vec3 d = x - cone.point;
            return (d - d.dot(e) * e).norm();
        };
        const double theta = std::acos(std::clamp(normal(sW).dot(normal(sC)), -1.0, 1.0));
        if (theta <= SHEET_ANGLE_TOL) return recError("bend", in);
        {
            int lines = 0;
            for (int le : t.faceLE[size_t(in)]) lines += kernel::geometry(k).edgeCurve(S, le).kind == kernel::CurveInfo::Kind::Line;
            if (lines != 2 || t.faceLE[size_t(in)].size() != 4) return recError("bend", in);
        }
        Piece bp;
        bp.kind = Piece::Kind::Bend;
        bp.feature = feature;
        bp.parent = wp;
        bp.origin = Point2(a.x(), a.y()), bp.axis = axis, bp.out = out;
        bp.w0 = 0, bp.w1 = len;
        bp.angle = theta, bp.radius = radiusAt(p), bp.radius2 = radiusAt(q), bp.up = up;
        bp.faceIn = baseOf(in), bp.faceOut = baseOf(outFace);
        bp.faceL = bp.faceR = bp.faceS = bp.faceE = baseOf(in);
        for (int g2 : t.neighbours[size_t(in)]) {
            if (isSide(g2) || bendOf[size_t(g2)] >= 0) continue;
            const Vec3 c = Fi * kernel::measure(k).faceCentroid(S, g2);
            const double w = (Vec2(c.x(), c.y()) - bp.origin).dot(axis);
            (std::abs(w - bp.w0) <= std::abs(w - bp.w1) ? bp.faceL : bp.faceR) = baseOf(g2);
        }
        auto z = coneZone(bp, T, m.params.kFactor);
        if (!z) return recError("bend", in);
        const ConeSector cs = coneSector(*z);
        bp.ba = z->phi * z->l0;
        bp.region = coneSectorRegion(*z, cs, bp.faceS, bp.faceR, bp.faceE, bp.faceL);
        m.pieces.push_back(bp);
        return addChild(int(m.pieces.size()) - 1, C, in);
    };
    struct CutBend {
        int piece = -1, parent = -1;
        Transform3 Fi;
        Point2 origin;
        Vec2 axis, out;
        Vec3 c, u;
        bool up = true;
        double r = 0, theta = 0, ba = 0;
    };
    std::vector<CutBend> cutBends;
    std::deque<int> queue = {root};
    while (!queue.empty()) {
        const int W = queue.front();
        queue.pop_front();
        const int wp = wallPieceOf[size_t(W)];
        const Transform3 FW = fold(m, wp), Fi = FW.inverse();
        std::vector<int> order;
        for (size_t b = 0; b < bends.size(); ++b)
            if (!bendUsed[b] && (bends[b].w1 == W || bends[b].w2 == W)) order.push_back(int(b));
        std::sort(order.begin(), order.end(), [&](int a, int b) { return bends[size_t(a)].in < bends[size_t(b)].in; });
        for (int bi : order) {
            const Bend& b = bends[size_t(bi)];
            bendUsed[size_t(bi)] = true;
            const int C = b.w1 == W ? b.w2 : b.w1;
            if (wallPieceOf[size_t(C)] >= 0) return recError("closed", b.in);
            if (b.cone) {
                auto cp = coneBend(b.in, b.out, W, C);
                if (!cp) return cp.error();
                if (!firstRadius) firstRadius = m.pieces[size_t(*cp) - 1].radius;
                queue.push_back(C);
                continue;
            }
            const auto& cyl = t.surf[size_t(b.in)];
            const double r = cyl.radius;
            const Vec3 c = Fi * cyl.point, u = (Fi.linear() * cyl.dir).normalized();
            if (std::abs(u.z()) > SHEET_REC_ANGLE) return recError("bend", b.in);
            bool up;
            if (std::abs(c.z() - (T + r)) <= SHEET_REC_TOL) up = true;
            else if (std::abs(c.z() + r) <= SHEET_REC_TOL) up = false;
            else return recError("bend", b.in);
            const Point2 origin(c.x(), c.y());
            const Vec2 dir = Vec2(u.x(), u.y()).normalized();
            Vec2 out(dir.y(), -dir.x());
            const Vec3 g = Fi * kernel::measure(k).faceCentroid(S, sideA[size_t(W)]);
            if ((Vec2(g.x(), g.y()) - origin).dot(out) > 0) out = -out;
            const Vec2 axis(-out.y(), out.x());
            double w0 = std::numeric_limits<double>::infinity(), w1 = -w0;
            std::vector<int> zoneFaces{b.in, b.out};
            zoneFaces.insert(zoneFaces.end(), b.more.begin(), b.more.end());
            for (int face : zoneFaces)
                for (const Point3& v : t.vertices(face)) {
                    const Vec3 q = Fi * v;
                    const double w = (Vec2(q.x(), q.y()) - origin).dot(axis);
                    w0 = std::min(w0, w), w1 = std::max(w1, w);
                }
            int sW = -1, sC = -1;
            for (int g2 : t.neighbours[size_t(b.in)]) {
                if (wallOf[size_t(g2)] == W) sW = g2;
                if (wallOf[size_t(g2)] == C) sC = g2;
            }
            if (sW < 0 || sC < 0) return recError("bend", b.in);
            const double theta = std::acos(std::clamp(normal(sW).dot(normal(sC)), -1.0, 1.0));
            if (theta <= SHEET_ANGLE_TOL) return recError("bend", b.in);
            bool cutZone = !b.more.empty();
            for (int face : {b.in, b.out}) {
                int lines = 0, arcs = 0;
                for (int le : t.faceLE[size_t(face)]) {
                    const auto ci = kernel::geometry(k).edgeCurve(S, le);
                    if (ci.kind == kernel::CurveInfo::Kind::Line) ++lines;
                    else if (ci.kind == kernel::CurveInfo::Kind::Circle) ++arcs;
                }
                cutZone = cutZone || lines != 2 || arcs != 2 || t.faceLE[size_t(face)].size() != 4;
            }
            if (!firstRadius) firstRadius = r;
            Piece bp;
            bp.kind = Piece::Kind::Bend;
            bp.feature = feature;
            bp.parent = wp;
            bp.origin = origin, bp.axis = axis, bp.out = out;
            bp.w0 = w0, bp.w1 = w1;
            bp.angle = theta, bp.radius = r, bp.up = up;
            bp.ba = bendAllowance(theta, r, m.params);
            bp.faceIn = baseOf(b.in), bp.faceOut = baseOf(b.out);
            bp.faceL = bp.faceR = bp.faceS = bp.faceE = baseOf(b.in);
            for (int g2 : t.neighbours[size_t(b.in)]) {
                if (!isPlane(g2) || isSide(g2) || !parallelDirs(normal(g2), cyl.dir)) continue;
                const Vec3 q = Fi * kernel::measure(k).faceCentroid(S, g2);
                const double w = (Vec2(q.x(), q.y()) - origin).dot(axis);
                (std::abs(w - w0) <= std::abs(w - w1) ? bp.faceL : bp.faceR) = baseOf(g2);
            }
            bp.region = bendRect(origin, axis, out, w0, w1, 0, bp.ba, bp.faceS, bp.faceE, bp.faceL, bp.faceR);
            m.pieces.push_back(bp);
            if (cutZone) {
                cutBends.push_back({int(m.pieces.size()) - 1, wp, Fi, origin, axis, out, c, u, up, r, theta, bp.ba});
            }
            if (auto cp = addChild(int(m.pieces.size()) - 1, C, b.in); !cp) return cp.error();
            queue.push_back(C);
        }
    }
    for (size_t w = 0; w < wallPieceOf.size(); ++w)
        if (wallPieceOf[w] < 0) return recError("closed", walls[w].first);
    m.params.radius = radiusField ? *radiusField : firstRadius ? *firstRadius : T;
    if (!cutBends.empty()) {
        const BooleanBases noBases = [&](const kernel::OpResult& res, const std::vector<std::vector<std::string>>&) {
            return std::vector<std::string>(size_t(kernel::topology(k).counts(res.shape).faces), std::string());
        };
        auto built = buildPieces(k, m, false, noBases, nullptr);
        if (!built) return recError("bend", bends.empty() ? -1 : bends.front().in);
        for (const CutBend& cb : cutBends) {
            const Built* zone = nullptr;
            for (const auto& bt : *built)
                if (bt.piece == cb.piece) zone = &bt;
            if (!zone) continue;
            auto toolRes = kernel::booleans(k).boolean(kernel::BoolKind::Subtract, zone->shape, S);
            if (!toolRes || toolRes->shape.null()) continue;
            const kernel::Shape tool = toolRes->shape;
            if (kernel::mass(k).volume(tool) <= SHEET_REC_TOL * T * T) continue;
            Topo tt(k, tool);
            std::vector<std::string> tb;
            for (int f = 0; f < tt.faces(); ++f) {
                const Point3 p = kernel::geometry(k).closestPointOnFace(tool, f, kernel::measure(k).faceCentroid(tool, f));
                int best = 0;
                double bd = std::numeric_limits<double>::infinity();
                for (int g = 0; g < nf; ++g)
                    if (const double d = kernel::geometry(k).distanceToFace(S, g, p); d < bd) bd = d, best = g;
                tb.push_back(baseOf(best));
            }
            m.toolCuts.push_back({tool, tb, feature});
            auto toFlat = [&](const Point3& X) {
                const Vec3 q = cb.Fi * X;
                const Vec3 rel = q - cb.c;
                const Vec3 rho = rel - rel.dot(cb.u) * cb.u;
                const Vec3 start = cb.up ? Vec3(0, 0, -1) : Vec3(0, 0, 1);
                const double phi = std::atan2(rho.dot(Vec3(cb.out.x(), cb.out.y(), 0)), rho.dot(start));
                const double w = (Vec2(q.x(), q.y()) - cb.origin).dot(cb.axis);
                return Point2(cb.origin + w * cb.axis + std::clamp(phi / cb.theta, 0.0, 1.0) * cb.ba * cb.out);
            };
            for (int f = 0; f < tt.faces(); ++f) {
                const auto& sf = tt.surf[size_t(f)];
                if (sf.kind != SK::Cylinder || std::abs(sf.radius - cb.r) > SHEET_REC_TOL) continue;
                std::vector<Seg> segs;
                for (int le : tt.faceLE[size_t(f)]) {
                    kernel::CurveSet q;
                    q.edge = le;
                    auto pts = kernel::geometry(k).curvePoints(tool, q, 1e-4 * T);
                    if (!pts) return recError("bend", bends.front().in);
                    for (const auto& run : *pts) {
                        std::vector<Point2> p2;
                        for (const auto& X : run) p2.push_back(toFlat(X));
                        if (p2.size() < 2) continue;
                        for (auto& sg : flatCurve(p2, baseOf(bends.front().in))) segs.push_back(std::move(sg));
                    }
                }
                auto loops = chainLoops(segs);
                if (!loops || loops->empty()) return recError("bend", bends.front().in);
                for (auto& l : *loops) {
                    Cut cut;
                    cut.region.outer = std::move(l);
                    cut.feature = feature;
                    cut.wall = cb.parent;
                    cut.byTool = true;
                    m.cuts.push_back(std::move(cut));
                }
            }
        }
    }
    return m;
}

namespace detail {

Topo::Topo(const kernel::Kernel& kk, const kernel::Shape& ss) : k(kk), s(ss), ct(kernel::canonicalTopology(kk, ss)) {
    const int n = ct.counts.faces > 0 ? ct.counts.faces : kernel::topology(k).counts(s).faces;
    surf.resize(size_t(n));
    faceLE.resize(size_t(n));
    neighbours.resize(size_t(n));
    for (int f = 0; f < n; ++f) surf[size_t(f)] = kernel::geometry(k).faceSurface(s, f);
    for (size_t le = 0; le < ct.logicalEdges.size(); ++le) {
        const auto [a, b] = ct.logicalEdges[le].faces;
        faceLE[size_t(a)].push_back(int(le));
        if (b != a) faceLE[size_t(b)].push_back(int(le));
        if (a != b) neighbours[size_t(a)].insert(b), neighbours[size_t(b)].insert(a);
    }
}

std::vector<Point3> Topo::vertices(int f) const {
    std::set<int> vs;
    for (int e : kernel::topology(k).faceEdges(s, f)) {
        const auto [v1, v2] = kernel::topology(k).edgeVertices(s, e);
        vs.insert(v1), vs.insert(v2);
    }
    std::vector<Point3> out;
    for (int v : vs) out.push_back(kernel::measure(k).vertexPoint(s, v));
    return out;
}

}

}
