// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "sheet/sheet.h"

#include "base_geom/geom2.h"
#include "base_ids/ids.h"
#include "kernel/kernel_boolean.h"
#include "kernel/kernel_build.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_mass.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_topology.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

namespace construe::sheet {

namespace {

using geom2::angleOf;
using geom2::cross2;
using geom2::perp;
Point2 xy(const Vec3& p) { return {p.x(), p.y()}; }
Vec3 lift(const Point2& p, double z) { return {p.x(), p.y(), z}; }

std::string label(const std::string& feature, const std::string& tag) { return feature + ".sheet(" + tag + ")"; }
std::string labelK(const std::string& feature, const std::string& tag, int k) { return label(feature, tag + std::to_string(k)); }

double ccwSweep(const Point2& c, const Point2& a, const Point2& b) {
    return geom2::ccwSweepPositive(angleOf(a - c), angleOf(b - c));
}
bool onArc(const Seg& s, const Point2& q) {
    if (s.kind == Seg::Kind::Circle) return true;
    const double sweep = ccwSweep(s.c, s.a, s.b);
    const double d = geom2::ccwSweep(angleOf(s.a - s.c), angleOf(q - s.c));
    return d < sweep;
}

double distToLine(const Point2& a, const Point2& b, const Point2& p) { return geom2::distToSegment(p, a, b); }

std::vector<Point2> splinePolyline(const Seg& s) {
    const spline::Flat f = spline::expand(s.curve);
    std::vector<Point2> out;
    for (double t : spline::flattenParams(f, SHEET_SPLINE_FLAT_TOL)) out.push_back(spline::eval(f, t));
    return out;
}

double distToSeg(const Seg& s, const Point2& p) {
    if (s.kind == Seg::Kind::Line) return distToLine(s.a, s.b, p);
    if (s.kind == Seg::Kind::Spline) {
        const auto pts = splinePolyline(s);
        double d = std::numeric_limits<double>::infinity();
        for (size_t i = 0; i + 1 < pts.size(); ++i) d = std::min(d, distToLine(pts[i], pts[i + 1], p));
        return d;
    }
    const double r = (p - s.c).norm();
    if (s.kind == Seg::Kind::Circle) return std::abs(r - s.r);
    if (r > 0 && onArc(s, s.c + (p - s.c) * (s.r / r))) return std::abs(r - s.r);
    return std::min((p - s.a).norm(), (p - s.b).norm());
}

template <class Fn>
void forEachSeg(const Region& r, Fn fn) {
    for (const auto& s : r.outer) fn(s);
    for (const auto& h : r.holes)
        for (const auto& s : h) fn(s);
}

Eigen::AlignedBox2d regionBox(const Region& r) {
    Eigen::AlignedBox2d b;
    forEachSeg(r, [&](const Seg& s) {
        if (s.kind == Seg::Kind::Line) {
            b.extend(s.a), b.extend(s.b);
        } else if (s.kind == Seg::Kind::Spline) {
            for (const auto& q : s.curve.poles) b.extend(q);
        } else {
            b.extend(Point2(s.c - Vec2(s.r, s.r))), b.extend(Point2(s.c + Vec2(s.r, s.r)));
        }
    });
    return b;
}

Seg arcThrough(const Point2& c, double r, const Point2& a, const Point2& b, const Point2& m, const std::string& lab) {
    Seg s;
    s.kind = Seg::Kind::Arc;
    s.c = c;
    s.r = r;
    if (cross2(m - a, b - a) > 0) s.a = a, s.b = b;
    else s.a = b, s.b = a, s.rev = true;
    s.label = lab;
    return s;
}

Seg line(const Point2& a, const Point2& b, const std::string& lab) {
    Seg s;
    s.kind = Seg::Kind::Line;
    s.a = a;
    s.b = b;
    s.label = lab;
    return s;
}

spline::Curve ellipseCurve(const kernel::Segment3& s, const Vec3& normal, bool full, const Transform3& toFlat) {
    const Vec3 xd = s.xDir.normalized();
    const Vec3 u = s.radius * xd, v = s.minorRadius * normal.normalized().cross(xd);
    auto paramOf = [&](const Point3& q) {
        const Vec3 d = q - s.center;
        return std::atan2(d.dot(v) / v.squaredNorm(), d.dot(u) / u.squaredNorm());
    };
    const double t0 = full ? 0.0 : paramOf(s.start);
    const double sweep = full ? 2 * PI : geom2::ccwSweepPositive(t0, paramOf(s.end));
    const int k = std::max(1, int(std::ceil(sweep / (PI / 2) - 1e-9)));
    const double phi = sweep / k, w = std::cos(phi / 2);
    auto at = [&](double t, double scale) { return xy(toFlat * Point3(s.center + scale * (u * std::cos(t) + v * std::sin(t)))); };
    spline::Curve c;
    c.degree = 2;
    for (int j = 0; j < k; ++j) {
        const double tj = t0 + j * phi;
        if (j == 0) c.poles.push_back(at(tj, 1)), c.weights.push_back(1);
        c.poles.push_back(at(tj + phi / 2, 1 / w)), c.weights.push_back(w);
        c.poles.push_back(at(tj + phi, 1)), c.weights.push_back(1);
    }
    if (full) c.poles.back() = c.poles.front();
    for (int j = 0; j <= k; ++j) c.knots.push_back(j), c.mults.push_back(j == 0 || j == k ? 3 : 2);
    return c;
}

Error profileError(const char* detail) { return Error("SHEET_PROFILE_INVALID").with("detail", std::string(detail)); }

}

namespace detail {
spline::Curve ellipseNurbs(const kernel::Segment3& s, const Vec3& normal, bool full, const Transform3& toFlat) {
    return ellipseCurve(s, normal, full, toFlat);
}
}

double bendAllowance(double angle, double radius, const Params& p) { return angle * (radius + p.kFactor * p.thickness); }

double setback(Position pos, double angle, double radius, double thickness) {
    switch (pos) {
        case Position::Inside: return (radius + thickness) * std::tan(angle / 2);
        case Position::Outside: return radius * std::tan(angle / 2);
        case Position::Edge: return 0;
    }
    return 0;
}

double hemSetback(Position pos, double angle, double radius, double thickness) {
    if (pos == Position::Edge) return 0;
    const double rho = pos == Position::Inside ? radius + thickness : radius;
    return angle >= PI / 2 ? rho : rho * std::sin(angle);
}

double jogMinHeight(double angle, double radius, double thickness) { return (2 * radius + thickness) * (1 - std::cos(angle)); }

Plane flatSketchPlane(const Model& m) {
    Plane p;
    p.origin = m.root * Vec3(0, 0, m.params.thickness);
    p.x = m.root.linear().col(0).normalized();
    p.y = m.root.linear().col(1).normalized();
    p.normal = m.root.linear().col(2).normalized();
    return p;
}

PieceMap pieceMap(const Piece& p) {
    if (p.kind == Piece::Kind::Wall) return PieceMap::Plane;
    if (p.kind == Piece::Kind::Roll) return PieceMap::Roll;
    return p.radius2 >= 0 && std::abs(p.radius2 - p.radius) > SHEET_CONE_TOL ? PieceMap::Cone : PieceMap::Cylinder;
}

Result<ConeZone> coneZone(const Piece& b, double T, double K) {
    ConeZone z;
    const double width = b.w1 - b.w0, dr = b.radius2 - b.radius;
    if (!(std::abs(dr) < width * (1 - 1e-9))) return Error("SHEET_CONE_STEEP").withObject(b.feature);
    z.alpha = std::asin(std::abs(dr) / width);
    const double sa = std::sin(z.alpha), ca = std::cos(z.alpha);
    const double n0 = b.radius + K * T * ca, n1 = b.radius2 + K * T * ca;
    z.l0 = n0 / sa, z.l1 = n1 / sa;
    z.e0 = dr > 0 ? b.axis : Vec2(-b.axis);
    z.apex = b.origin + b.w0 * b.axis - z.l0 * z.e0;
    const double c = (std::cos(b.angle) - sa * sa) / (ca * ca);
    if (c < -1 + 1e-12) return Error("SHEET_CONE_ANGLE").withObject(b.feature).with("actual", b.angle).with("expected", PI - 2 * z.alpha);
    z.psi = std::acos(std::min(1.0, c));
    z.phi = z.psi * sa;
    z.sgn = geom2::cross2(z.e0, b.out) > 0 ? 1.0 : -1.0;
    return z;
}

ConeSector coneSector(const ConeZone& z) {
    ConeSector c;
    const double a = z.sgn * z.phi;
    c.e1 = Vec2(std::cos(a) * z.e0.x() - std::sin(a) * z.e0.y(), std::sin(a) * z.e0.x() + std::cos(a) * z.e0.y());
    c.P0 = z.apex + z.l0 * z.e0, c.P1 = z.apex + z.l1 * z.e0;
    c.Q0 = z.apex + z.l0 * c.e1, c.Q1 = z.apex + z.l1 * c.e1;
    return c;
}

Region coneSectorRegion(const ConeZone& z, const ConeSector& c, const std::string& atL0, const std::string& atW1, const std::string& atL1,
                        const std::string& atW0) {
    auto arc = [](const Point2& ctr, double rad, const Point2& a, const Point2& b, bool rev, const std::string& lab) {
        Seg s;
        s.kind = Seg::Kind::Arc;
        s.c = ctr, s.r = rad, s.a = a, s.b = b, s.rev = rev, s.label = lab;
        return s;
    };
    const bool ccw = z.sgn > 0;
    Region r;
    r.outer = {line(c.P0, c.P1, atL0), ccw ? arc(z.apex, z.l1, c.P1, c.Q1, false, atW1) : arc(z.apex, z.l1, c.Q1, c.P1, true, atW1),
               line(c.Q1, c.Q0, atL1), ccw ? arc(z.apex, z.l0, c.P0, c.Q0, true, atW0) : arc(z.apex, z.l0, c.Q0, c.P0, false, atW0)};
    return r;
}

namespace {

Vec3 lift3(const Vec2& v) { return {v.x(), v.y(), 0}; }

struct ConeAxis {
    Point3 A;
    Vec3 g, d;
};
ConeAxis coneAxis(const Piece& b, const ConeZone& z, double T, double K) {
    const double sg = b.up ? 1.0 : -1.0, zn = b.up ? T - K * T : K * T;
    ConeAxis c;
    c.A = Point3(z.apex.x(), z.apex.y(), zn);
    c.g = std::cos(z.alpha) * lift3(z.e0) + std::sin(z.alpha) * sg * Vec3::UnitZ();
    const Vec3 u = Vec3(b.out.x(), b.out.y(), 0).cross(Vec3::UnitZ());
    c.d = c.g.dot(sg * u) >= 0 ? c.g : Vec3(-c.g);
    return c;
}

}

Result<ConeTurn> coneTurn(const Piece& b, double T, double K) {
    auto z = coneZone(b, T, K);
    if (!z) return z.error();
    const ConeAxis c = coneAxis(b, *z, T, K);
    return ConeTurn{c.A, c.d, z->psi};
}

Transform3 bendMotion(const Piece& b, double T, double K) {
    const Vec3 out3(b.out.x(), b.out.y(), 0);
    if (pieceMap(b) == PieceMap::Cone) {
        if (auto z = coneZone(b, T, K)) {
            const ConeAxis c = coneAxis(b, *z, T, K);
            Transform3 M = Transform3::Identity();
            M.translate(c.A);
            M.rotate(Eigen::AngleAxisd(z->psi, c.d));
            M.rotate(Eigen::AngleAxisd(-z->sgn * z->phi, Vec3::UnitZ()));
            M.translate(-c.A);
            return M;
        }
    }
    const Vec3 u = out3.cross(Vec3::UnitZ());
    const Vec3 q(b.origin.x(), b.origin.y(), b.up ? T + b.radius : -b.radius);
    Transform3 M = Transform3::Identity();
    M.translate(q);
    M.rotate(Eigen::AngleAxisd((b.up ? 1.0 : -1.0) * b.angle, u));
    M.translate(-q);
    M.translate(-b.ba * out3);
    return M;
}

Result<ZoneDevelop> zoneDevelop(const Piece& b, double T, double K) {
    ZoneDevelop d;
    d.inner = -K * T, d.outer = (1 - K) * T;
    const double sg = b.up ? 1.0 : -1.0;
    const Vec3 out3 = lift3(b.out), axis3 = lift3(b.axis);
    if (pieceMap(b) == PieceMap::Cone) {
        auto z = coneZone(b, T, K);
        if (!z) return z.error();
        const ConeAxis c = coneAxis(b, *z, T, K);
        const double sa = std::sin(z->alpha), ca = std::cos(z->alpha);
        d.map.kind = kernel::DevelopMap::Kind::Cone;
        d.map.halfAngle = z->alpha;
        d.map.axis = c.g;
        const bool atW1 = z->l1 > z->l0;
        const double l = atW1 ? z->l1 : z->l0;
        d.map.origin = c.A + l * ca * c.g;
        d.map.radius = l * sa;
        const Point2 p0 = b.origin + (atW1 ? b.w1 : b.w0) * b.axis;
        const Point3 P0(p0.x(), p0.y(), c.A.z());
        d.map.xRef = (P0 - d.map.origin).normalized();
        d.frame.origin = Point3(p0.x(), p0.y(), 0);
        d.frame.x = c.d.dot(c.g) > 0 ? out3 : Vec3(-out3);
        d.frame.y = lift3(z->e0);
    } else {
        d.map.kind = kernel::DevelopMap::Kind::Cylinder;
        d.map.origin = Point3(b.origin.x(), b.origin.y(), b.up ? T + b.radius : -b.radius);
        d.map.axis = sg * out3.cross(Vec3::UnitZ());
        d.map.xRef = Vec3(0, 0, -sg);
        d.map.radius = b.radius + K * T;
        d.frame.origin = Point3(b.origin.x(), b.origin.y(), 0);
        d.frame.x = out3;
        d.frame.y = -sg * axis3;
    }
    d.frame.normal = d.frame.x.cross(d.frame.y);
    return d;
}

Transform3 fold(const Model& m, int piece) {
    std::vector<int> chain;
    int p = m.pieces.at(size_t(piece)).kind == Piece::Kind::Bend ? m.pieces[size_t(piece)].parent : piece;
    while (p >= 0) {
        if (m.pieces[size_t(p)].kind == Piece::Kind::Bend) chain.push_back(p);
        p = m.pieces[size_t(p)].parent;
    }
    Transform3 F = m.root;
    for (auto it = chain.rbegin(); it != chain.rend(); ++it) F = F * bendMotion(m.pieces[size_t(*it)], m.params.thickness, m.params.kFactor);
    return F;
}

BendReliefResolved resolveBendRelief(const BendRelief& r, double T) {
    BendReliefResolved o;
    o.on = r.on;
    o.width = r.width > 0 ? r.width : SHEET_RELIEF_WIDTH_FACTOR * T;
    o.bottomRadius = r.bottom ? std::min(r.bottomRadius > 0 ? r.bottomRadius : o.width / 2, o.width / 2) : 0.0;
    o.depth = !r.straight ? 0.0 : r.depth >= 0 ? r.depth : std::max(0.0, SHEET_RELIEF_DEPTH_FACTOR * T - o.bottomRadius);
    o.edgeRadius = r.edge ? (r.edgeRadius > 0 ? r.edgeRadius : SHEET_RELIEF_EDGE_RADIUS_FACTOR * T) : 0.0;
    return o;
}

EdgeReliefResolved resolveEdgeRelief(const EdgeRelief& r, double T) {
    EdgeReliefResolved o;
    o.on = r.on;
    o.width = r.width > 0 ? r.width : std::max(SHEET_PERF_RELIEF_FACTOR * T, SHEET_PERF_MIN_CUT);
    o.gap = !r.overrun ? 0.0 : r.gap >= 0 ? r.gap : SHEET_PERF_GAP_FACTOR * T;
    o.innerRadius = r.inner ? std::min(r.innerRadius > 0 ? r.innerRadius : o.width / 2, o.width) : 0.0;
    o.edgeRadius = r.edge ? std::min(r.edgeRadius > 0 ? r.edgeRadius : SHEET_RELIEF_EDGE_RADIUS_FACTOR * T, std::max(0.0, o.width - o.innerRadius)) : 0.0;
    return o;
}

double trimGap(const NeighbourTrim& t) { return t.gap >= 0 ? t.gap : SHEET_DEFAULT_GAP / 2; }

Region bendRect(const Point2& origin, const Vec2& axis, const Vec2& out, double w0, double w1, double s0, double s1,
                const std::string& atS0, const std::string& atS1, const std::string& atW0, const std::string& atW1) {
    auto P = [&](double w, double s) { return Point2(origin + w * axis + s * out); };
    Region r;
    r.outer = {line(P(w0, s0), P(w1, s0), atS0), line(P(w1, s0), P(w1, s1), atW1), line(P(w1, s1), P(w0, s1), atS1),
               line(P(w0, s1), P(w0, s0), atW0)};
    return r;
}

std::optional<Region> regionFromProfile(const kernel::Profile& p, const Transform3& toFlat,
                                        const std::function<std::string(const std::string&)>& lab) {
    const bool flip = (toFlat.linear() * p.plane.normal).z() < 0;
    auto loopOf = [&](const kernel::Loop3& l, Loop& out) {
        for (const auto& s : l.segments) {
            Seg g;
            g.label = lab(s.id);
            switch (s.kind) {
                case kernel::Segment3::Kind::Line:
                    g.kind = Seg::Kind::Line;
                    g.a = xy(toFlat * (s.reversed ? s.p2 : s.p1));
                    g.b = xy(toFlat * (s.reversed ? s.p1 : s.p2));
                    break;
                case kernel::Segment3::Kind::Arc:
                    g.kind = Seg::Kind::Arc;
                    g.c = xy(toFlat * s.center);
                    g.r = s.radius;
                    g.a = xy(toFlat * (flip ? s.end : s.start));
                    g.b = xy(toFlat * (flip ? s.start : s.end));
                    g.rev = s.reversed != flip;
                    break;
                case kernel::Segment3::Kind::Circle:
                    g.kind = Seg::Kind::Circle;
                    g.c = xy(toFlat * s.center);
                    g.r = s.radius;
                    break;
                case kernel::Segment3::Kind::Spline:
                    g.kind = Seg::Kind::Spline;
                    for (const auto& q : s.poles) g.curve.poles.push_back(xy(toFlat * q));
                    g.curve.weights = s.weights, g.curve.knots = s.knots, g.curve.mults = s.mults, g.curve.degree = s.degree;
                    g.a = g.curve.poles.front(), g.b = g.curve.poles.back();
                    g.rev = s.reversed;
                    break;
                case kernel::Segment3::Kind::Ellipse:
                case kernel::Segment3::Kind::EllipseArc: {
                    const bool full = s.kind == kernel::Segment3::Kind::Ellipse;
                    g.kind = Seg::Kind::Spline;
                    g.curve = ellipseCurve(s, p.plane.normal, full, toFlat);
                    g.a = g.curve.poles.front(), g.b = g.curve.poles.back();
                    g.rev = s.reversed;
                    break;
                }
                default: return false;
            }
            out.push_back(g);
        }
        return true;
    };
    Region r;
    if (!loopOf(p.outer, r.outer)) return std::nullopt;
    for (const auto& h : p.holes) {
        r.holes.emplace_back();
        if (!loopOf(h, r.holes.back())) return std::nullopt;
    }
    return r;
}

std::vector<double> lineCrossings(const Region& r, const Point2& o, const Vec2& dir) {
    std::vector<double> out;
    const Vec2 n = perp(dir);
    auto chord = [&](const Point2& a, const Point2& b) {
        const double da = (a - o).dot(n), db = (b - o).dot(n);
        if ((da > 0) == (db > 0) || da == db) return;
        const double t = da / (da - db);
        out.push_back((a + t * (b - a) - o).dot(dir));
    };
    forEachSeg(r, [&](const Seg& s) {
        if (s.kind == Seg::Kind::Line) return chord(s.a, s.b);
        if (s.kind == Seg::Kind::Spline) {
            const auto pts = splinePolyline(s);
            for (size_t i = 0; i + 1 < pts.size(); ++i) chord(pts[i], pts[i + 1]);
            return;
        }
        const double h = (s.c - o).dot(n);
        if (std::abs(h) >= s.r) return;
        const double w = (s.c - o).dot(dir), dw = std::sqrt(s.r * s.r - h * h);
        for (double x : {w - dw, w + dw}) {
            const Point2 q = o + x * dir;
            if (onArc(s, q)) out.push_back(x);
        }
    });
    std::sort(out.begin(), out.end());
    return out;
}

std::string nearestLabel(const Region& r, const Point2& p) {
    std::string best;
    double d = std::numeric_limits<double>::infinity();
    forEachSeg(r, [&](const Seg& s) {
        const double x = distToSeg(s, p);
        if (x < d - SHEET_MATCH_TOL) d = x, best = s.label;
    });
    return best;
}

bool insideRegion(const Region& r, const Point2& p, double tol) {
    bool onBoundary = false;
    forEachSeg(r, [&](const Seg& s) { onBoundary = onBoundary || distToSeg(s, p) <= tol; });
    if (onBoundary) return true;
    int n = 0;
    for (double w : lineCrossings(r, p, Vec2::UnitX()))
        if (w > 0) ++n;
    return n % 2 == 1;
}

bool insidePiece(const Piece& piece, const Point2& p, double tol) {
    bool in = insideRegion(piece.region, p, tol);
    for (const auto& op : piece.ops) {
        switch (op.kind) {
            case PieceOp::Kind::Subtract: in = in && !insideRegion(op.region, p, -1); break;
            case PieceOp::Kind::Intersect: in = in && insideRegion(op.region, p, tol); break;
            case PieceOp::Kind::Add:
                if (!in && insideRegion(op.region, p, tol)) {
                    in = true;
                    for (const auto& m : op.minus) in = in && !insideRegion(m, p, -1);
                }
                break;
            case PieceOp::Kind::Bevel: break;
        }
    }
    return in;
}

Status addPlate(Model& m, const kernel::Profile& profile, const Plane& frame, bool reverse, const std::string& F) {
    Transform3 root = Transform3::Identity();
    root.linear().col(0) = frame.x;
    root.linear().col(1) = reverse ? Vec3(-frame.y) : frame.y;
    root.linear().col(2) = reverse ? Vec3(-frame.normal) : frame.normal;
    root.translation() = frame.origin;
    auto region = regionFromProfile(profile, root.inverse(), [&](const std::string& id) { return F + ".side(" + id + ")"; });
    if (!region) return profileError("ellipse");
    m.root = root;
    Piece w;
    w.kind = Piece::Kind::Wall;
    w.feature = F;
    w.region = std::move(*region);
    w.faceA = F + ".cap(start)";
    w.faceB = F + ".cap(end)";
    m.pieces.push_back(std::move(w));
    return okStatus();
}

Result<std::vector<ChainElem>> orderChain(const std::vector<ChainCurve>& curves) {
    if (curves.empty()) return profileError("empty");
    const size_t n = curves.size();
    auto endPt = [&](size_t e) { return e % 2 == 0 ? curves[e / 2].a : curves[e / 2].b; };
    std::vector<int> cluster(2 * n, -1);
    std::vector<std::vector<size_t>> members;
    for (size_t e = 0; e < 2 * n; ++e) {
        for (size_t c = 0; c < members.size() && cluster[e] < 0; ++c)
            if ((endPt(members[c][0]) - endPt(e)).norm() <= SHEET_JOIN_TOL) cluster[e] = int(c), members[c].push_back(e);
        if (cluster[e] < 0) cluster[e] = int(members.size()), members.push_back({e});
    }
    std::vector<size_t> free;
    for (const auto& c : members) {
        if (c.size() > 2) return profileError("branch");
        if (c.size() == 1) free.push_back(c[0]);
    }
    if (free.empty()) return profileError("closed");
    if (free.size() != 2) return profileError("branch");
    size_t start = free[0];
    const size_t c0 = free[0] / 2, c1 = free[1] / 2;
    if (c0 == c1) start = std::min(free[0], free[1]);
    else if (compareIds(curves[c1].id, curves[c0].id) < 0) start = free[1];
    std::vector<ChainElem> out;
    std::vector<bool> used(n, false);
    size_t e = start;
    while (true) {
        const size_t ci = e / 2;
        used[ci] = true;
        const ChainCurve& cc = curves[ci];
        const bool fwd = e % 2 == 0;
        ChainElem el;
        el.id = cc.id;
        el.arc = cc.arc;
        el.a = fwd ? cc.a : cc.b;
        el.b = fwd ? cc.b : cc.a;
        el.c = cc.c;
        el.r = cc.r;
        if (cc.arc) el.sweep = (fwd ? 1.0 : -1.0) * ccwSweep(cc.c, cc.a, cc.b);
        out.push_back(el);
        const size_t other = fwd ? e + 1 : e - 1;
        const auto& cl = members[size_t(cluster[other])];
        if (cl.size() == 1) break;
        const size_t next = cl[0] == other ? cl[1] : cl[0];
        if (used[next / 2]) return profileError("branch");
        e = next;
    }
    if (out.size() != n) return profileError("branch");
    return out;
}

Status addOpenWall(Model& m, const std::vector<ChainElem>& chain, const Plane& frame, Side side, double width, bool reverse,
                   const std::string& F) {
    const Params& P = m.params;
    const double T = P.thickness;
    const size_t n = chain.size();
    if (n == 0) return profileError("empty");
    if (chain.front().arc || chain.back().arc) return profileError("arc");
    auto dirOf = [](const ChainElem& e) { return Vec2((e.b - e.a).normalized()); };
    auto tangent = [](const ChainElem& e, const Point2& p) {
        const Vec2 t = perp((p - e.c) / e.r);
        return e.sweep > 0 ? t : Vec2(-t);
    };
    auto angleBetween = [](const Vec2& a, const Vec2& b) { return std::atan2(cross2(a, b), a.dot(b)); };
    struct Bend {
        size_t at;
        bool corner;
        double phi;
    };
    std::vector<Bend> bends;
    for (size_t i = 0; i + 1 < n; ++i) {
        const ChainElem& e = chain[i];
        const ChainElem& nx = chain[i + 1];
        if (!e.arc && !nx.arc) {
            const double phi = angleBetween(dirOf(e), dirOf(nx));
            if (std::abs(phi) <= SHEET_ANGLE_TOL || std::abs(phi) >= PI - SHEET_ANGLE_TOL) return profileError("angle");
            bends.push_back({i, true, phi});
        } else if (nx.arc) {
            if (e.arc || i + 2 >= n || chain[i + 2].arc) return profileError("arc");
            const ChainElem& after = chain[i + 2];
            if (std::abs(angleBetween(dirOf(e), tangent(nx, nx.a))) > SHEET_TANGENT_TOL ||
                std::abs(angleBetween(tangent(nx, nx.b), dirOf(after))) > SHEET_TANGENT_TOL)
                return profileError("arc");
            if (std::abs(nx.sweep) >= PI - SHEET_ANGLE_TOL) return profileError("angle");
            bends.push_back({i + 1, false, nx.sweep});
        }
    }
    double sum = 0;
    for (const auto& b : bends) sum += b.phi;
    const bool left = side == Side::Inside ? sum >= 0 : side == Side::Outside ? sum < 0 : true;
    const double zs = side == Side::Mid ? T / 2 : 0;
    struct BendGeom {
        bool up;
        double r, sb, theta;
    };
    std::vector<BendGeom> geom;
    for (const auto& b : bends) {
        BendGeom g;
        g.up = (b.phi > 0) == left;
        g.theta = std::abs(b.phi);
        if (b.corner) {
            g.r = P.radius;
            const double rs = g.up ? g.r + (T - zs) : g.r + zs;
            g.sb = rs * std::tan(g.theta / 2);
        } else {
            const double rho = chain[b.at].r;
            g.r = g.up ? rho - (T - zs) : rho - zs;
            if (g.r < -1e-12) return profileError("radius");
            g.r = std::max(g.r, 0.0);
            g.sb = 0;
        }
        geom.push_back(g);
    }
    std::vector<double> length(n, 0);
    for (size_t i = 0; i < n; ++i) {
        if (chain[i].arc) continue;
        double L = (chain[i].b - chain[i].a).norm();
        for (size_t k = 0; k < bends.size(); ++k)
            if (bends[k].corner && (bends[k].at == i || bends[k].at + 1 == i)) L -= geom[k].sb;
        if (L < SHEET_MIN_LENGTH) return profileError("short");
        length[i] = L;
    }
    const Vec2 d0 = dirOf(chain[0]);
    const Vec3 X = frame.x * d0.x() + frame.y * d0.y();
    const Vec2 l2 = perp(d0);
    const Vec3 Lw = frame.x * l2.x() + frame.y * l2.y();
    const Vec3 Z = left ? Lw : Vec3(-Lw);
    const Vec3 Y = Z.cross(X);
    const Vec3 Wd = reverse ? Vec3(-frame.normal) : frame.normal;
    const double y0 = Y.dot(Wd) > 0 ? 0 : -width;
    Transform3 root = Transform3::Identity();
    root.linear().col(0) = X;
    root.linear().col(1) = Y;
    root.linear().col(2) = Z;
    root.translation() = frame.toWorld(chain[0].a) - zs * Z;
    m.root = root;
    const std::string capLo = F + (y0 == 0 ? ".cap(start)" : ".cap(end)"), capHi = F + (y0 == 0 ? ".cap(end)" : ".cap(start)");
    double x = 0;
    int prev = -1;
    size_t bi = 0;
    for (size_t i = 0; i < n; ++i) {
        const ChainElem& e = chain[i];
        if (!e.arc) {
            Piece w;
            w.kind = Piece::Kind::Wall;
            w.feature = F;
            w.parent = prev;
            const std::string sLab = label(F, "s," + (i == 0 ? e.id : e.id)), tLab = label(F, "t," + e.id);
            w.region = bendRect(Point2(x, 0), Vec2::UnitY(), Vec2::UnitX(), y0, y0 + width, 0, length[i], sLab, tLab, capLo, capHi);
            w.faceA = label(F, "a," + e.id);
            w.faceB = label(F, "b," + e.id);
            x += length[i];
            m.pieces.push_back(std::move(w));
            prev = int(m.pieces.size()) - 1;
        }
        if (bi < bends.size() && bends[bi].at == i) {
            const BendGeom& g = geom[bi];
            Piece b;
            b.kind = Piece::Kind::Bend;
            b.feature = F;
            b.parent = prev;
            b.origin = Point2(x, 0);
            b.axis = Vec2::UnitY();
            b.out = Vec2::UnitX();
            b.w0 = y0;
            b.w1 = y0 + width;
            b.angle = g.theta;
            b.radius = g.r;
            b.up = g.up;
            b.ba = bendAllowance(g.theta, g.r, P);
            b.faceIn = label(F, "bi," + e.id);
            b.faceOut = label(F, "bo," + e.id);
            b.faceL = capLo;
            b.faceR = capHi;
            b.faceS = label(F, "bs," + e.id);
            b.faceE = label(F, "be," + e.id);
            b.region = bendRect(b.origin, b.axis, b.out, b.w0, b.w1, 0, b.ba, b.faceS, b.faceE, b.faceL, b.faceR);
            x += b.ba;
            m.pieces.push_back(std::move(b));
            prev = int(m.pieces.size()) - 1;
            ++bi;
        }
    }
    return okStatus();
}

std::optional<EdgeOnWall> edgeOnWall(const Model& m, const std::string& baseA, const std::string& baseB, const Point3& p1,
                                     const Point3& p2, const Vec3& nA, const Vec3& nB) {
    const double T = m.params.thickness;
    for (int pass = 0; pass < 2; ++pass) {
        const std::string& big = pass == 0 ? baseA : baseB;
        const std::string& sideBase = pass == 0 ? baseB : baseA;
        const Vec3& sideN = pass == 0 ? nB : nA;
        for (size_t i = 0; i < m.pieces.size(); ++i) {
            const Piece& pc = m.pieces[i];
            if (pc.kind != Piece::Kind::Wall || (pc.faceA != big && pc.faceB != big)) continue;
            if (sideBase == pc.faceA || sideBase == pc.faceB) continue;
            const Transform3 inv = fold(m, int(i)).inverse();
            const Vec3 a = inv * p1, b = inv * p2, mid = (a + b) / 2;
            const bool onB = pc.faceB == big;
            const double z = onB ? T : 0;
            if (std::abs(mid.z() - z) > SHEET_MATCH_TOL || std::abs(a.z() - z) > SHEET_MATCH_TOL || std::abs(b.z() - z) > SHEET_MATCH_TOL)
                continue;
            if (!insidePiece(pc, xy(mid), SHEET_MATCH_TOL)) continue;
            const Vec3 v = inv.linear() * sideN;
            Vec2 out(v.x(), v.y());
            if (out.norm() < 1e-9) return std::nullopt;
            out.normalize();
            EdgeOnWall e;
            e.piece = int(i);
            e.onB = onB;
            e.out = out;
            e.q1 = xy(a);
            e.q2 = xy(b);
            if ((e.q2 - e.q1).dot(perp(out)) < 0) std::swap(e.q1, e.q2);
            const Vec2 d = e.q2 - e.q1;
            if (d.norm() < SHEET_MIN_LENGTH || std::abs(d.normalized().dot(out)) > 1e-6) return std::nullopt;
            return e;
        }
    }
    return std::nullopt;
}

Status addFlanges(Model& m, const std::vector<EdgeOnWall>& edges, const FlangeSpec& spec, const std::string& F) {
    const Params& P = m.params;
    const double T = P.thickness, theta = spec.angle, r = spec.radius;
    const bool hem = spec.hem != Hem::None;
    if (!hem && spec.position != Position::Edge && theta >= PI - SHEET_ANGLE_TOL)
        return Error("SHEET_POSITION_ANGLE").with("actual", theta);
    const double d = hem ? hemSetback(spec.position, theta, r, T) : setback(spec.position, theta, r, T);
    const double ba = bendAllowance(theta, r, P);
    const bool cone = !hem && spec.radius2 >= 0 && std::abs(spec.radius2 - r) > SHEET_CONE_TOL;
    const double d2 = cone ? setback(spec.position, theta, spec.radius2, T) : d;
    const size_t n = edges.size();
    std::vector<double> cs(n, 0), ce(n, 0);
    std::vector<bool> sharedS(n, false), sharedE(n, false);
    for (size_t i = 0; i < n; ++i)
        for (size_t j = i + 1; j < n; ++j) {
            if (edges[i].piece != edges[j].piece || edges[i].onB != edges[j].onB) continue;
            for (int ei = 0; ei < 2; ++ei)
                for (int ej = 0; ej < 2; ++ej) {
                    const Point2& pi = ei == 0 ? edges[i].q1 : edges[i].q2;
                    const Point2& pj = ej == 0 ? edges[j].q1 : edges[j].q2;
                    if ((pi - pj).norm() > SHEET_MATCH_TOL) continue;
                    const double c = (ei == 0 ? d : d2) / 2 + (ej == 0 ? d : d2) / 2 + spec.gap / 2;
                    (ei == 0 ? cs[i] : ce[i]) += c;
                    (ej == 0 ? cs[j] : ce[j]) += c;
                    (ei == 0 ? sharedS : sharedE)[i] = true;
                    (ej == 0 ? sharedS : sharedE)[j] = true;
                }
        }
    const BendReliefResolved rel = resolveBendRelief(spec.relief, T);
    const double wr = rel.width, M = SHEET_TOOL_MARGIN;
    for (size_t i = 0; i < n; ++i) {
        const EdgeOnWall& e = edges[i];
        const int k = int(i) + 1;
        const Vec2 axis = perp(e.out);
        const double len = (e.q2 - e.q1).norm();
        const double w0 = spec.offsetStart + cs[i], w1 = len - spec.offsetEnd - ce[i];
        if (w1 - w0 <= SHEET_MIN_LENGTH) return Error("SHEET_FLANGE_TOO_SHORT").with("name", e.name);
        auto Pt = [&](double w, double s) { return Point2(e.q1 + w * axis + s * e.out); };
        Piece& parent = m.pieces[size_t(e.piece)];
        if (cone && (d > 0 || d2 > 0)) {
            Region tr;
            tr.outer = {line(Pt(w0, -d), Pt(w1, -d2), labelK(F, "tc", k)), line(Pt(w1, -d2), Pt(w1, M), labelK(F, "tr", k)),
                        line(Pt(w1, M), Pt(w0, M), labelK(F, "to", k)), line(Pt(w0, M), Pt(w0, -d), labelK(F, "tl", k))};
            parent.ops.push_back({PieceOp::Kind::Subtract, tr});
        } else if (d > 0) {
            parent.ops.push_back({PieceOp::Kind::Subtract, bendRect(e.q1, axis, e.out, w0, w1, -d, M, labelK(F, "tc", k), labelK(F, "to", k),
                                                  labelK(F, "tl", k), labelK(F, "tr", k))});
        }
        auto relief = [&](double wa, double wb, const std::string& tag, bool flareAtA, double dEnd) {
            if (!rel.on) return;
            auto lab = [&](int j) { return label(F, tag + std::to_string(k) + "_" + std::to_string(j)); };
            const double rd = rel.bottomRadius, sb = -dEnd - rel.depth;
            const double rk = rel.edgeRadius > 0 && rel.edgeRadius <= dEnd + rel.depth + 1e-12 ? rel.edgeRadius : 0.0;
            const double tol = SHEET_MATCH_TOL;
            const std::string top = rd > 0 ? lab(1) : lab(3), sideA = rd > 0 ? lab(2) : lab(4), bottom = rd > 0 ? lab(3) : lab(1),
                              sideB = rd > 0 ? lab(4) : lab(2), flare = lab(5);
            const double r2 = std::sqrt(0.5);
            Region rg;
            auto& o = rg.outer;
            auto add = [&](const Seg& sg) {
                if (sg.kind != Seg::Kind::Line || (sg.b - sg.a).norm() > tol) o.push_back(sg);
            };
            if (!flareAtA && rk > 0) {
                add(line(Pt(wb + rk, M), Pt(wb + rk, 0), flare));
                add(arcThrough(Pt(wb + rk, -rk), rk, Pt(wb + rk, 0), Pt(wb, -rk), Pt(wb + rk - rk * r2, -rk + rk * r2), flare));
                add(line(Pt(wb, -rk), Pt(wb, sb), sideB));
            } else {
                add(line(Pt(wb, M), Pt(wb, sb), sideB));
            }
            if (rd > 0) {
                add(arcThrough(Pt(wb - rd, sb), rd, Pt(wb, sb), Pt(wb - rd, sb - rd), Pt(wb - rd + rd * r2, sb - rd * r2), bottom));
                add(line(Pt(wb - rd, sb - rd), Pt(wa + rd, sb - rd), bottom));
                add(arcThrough(Pt(wa + rd, sb), rd, Pt(wa + rd, sb - rd), Pt(wa, sb), Pt(wa + rd - rd * r2, sb - rd * r2), bottom));
            } else {
                add(line(Pt(wb, sb), Pt(wa, sb), bottom));
            }
            if (flareAtA && rk > 0) {
                add(line(Pt(wa, sb), Pt(wa, -rk), sideA));
                add(arcThrough(Pt(wa - rk, -rk), rk, Pt(wa, -rk), Pt(wa - rk, 0), Pt(wa - rk + rk * r2, -rk + rk * r2), flare));
                add(line(Pt(wa - rk, 0), Pt(wa - rk, M), flare));
                add(line(Pt(wa - rk, M), Pt(wb, M), top));
            } else {
                add(line(Pt(wa, sb), Pt(wa, M), sideA));
                add(line(Pt(wa, M), Pt(!flareAtA && rk > 0 ? wb + rk : wb, M), top));
            }
            parent.ops.push_back({PieceOp::Kind::Subtract, rg});
        };
        if (!sharedS[i] && w0 > SHEET_MATCH_TOL) relief(w0 - wr, w0, "rl", true, d);
        if (!sharedE[i] && w1 < len - SHEET_MATCH_TOL) relief(w1, w1 + wr, "rr", false, d2);
        Piece b;
        b.kind = Piece::Kind::Bend;
        b.feature = F;
        b.parent = e.piece;
        b.origin = e.q1 - d * e.out;
        b.axis = axis;
        b.out = e.out;
        b.w0 = w0;
        b.w1 = w1;
        b.ba = ba;
        b.angle = theta;
        b.radius = r;
        b.up = e.onB != spec.reverse;
        b.faceIn = labelK(F, "bi", k);
        b.faceOut = labelK(F, "bo", k);
        b.faceL = labelK(F, "bl", k);
        b.faceR = labelK(F, "br", k);
        b.faceS = labelK(F, "bs", k);
        b.faceE = labelK(F, "be", k);
        b.region = bendRect(b.origin, axis, e.out, w0, w1, 0, ba, b.faceS, b.faceE, b.faceL, b.faceR);
        Piece w;
        w.kind = Piece::Kind::Wall;
        w.feature = F;
        w.parent = int(m.pieces.size());
        w.region = bendRect(b.origin, axis, e.out, w0, w1, ba, ba + spec.length, labelK(F, "n", k), labelK(F, "e", k),
                            labelK(F, "l", k), labelK(F, "r", k));
        if (cone) {
            const Point2 A0 = Pt(w0, -d), A1 = Pt(w1, -d2);
            b.origin = A0;
            b.axis = (A1 - A0).normalized();
            b.out = Vec2(b.axis.y(), -b.axis.x());
            b.w0 = 0, b.w1 = (A1 - A0).norm();
            b.radius2 = spec.radius2;
            auto z = coneZone(b, T, P.kFactor);
            if (!z) return z.error();
            const ConeSector cs2 = coneSector(*z);
            b.ba = z->phi * z->l0;
            b.region = coneSectorRegion(*z, cs2, b.faceS, b.faceR, b.faceE, b.faceL);
            const Vec2 nrm = z->sgn * perp(cs2.e1);
            w.region.outer = {line(cs2.Q0, cs2.Q1, labelK(F, "n", k)), line(cs2.Q1, Point2(cs2.Q1 + spec.length * nrm), labelK(F, "r", k)),
                              line(Point2(cs2.Q1 + spec.length * nrm), Point2(cs2.Q0 + spec.length * nrm), labelK(F, "e", k)),
                              line(Point2(cs2.Q0 + spec.length * nrm), cs2.Q0, labelK(F, "l", k))};
            w.region.holes.clear();
        }
        w.faceA = labelK(F, "a", k);
        w.faceB = labelK(F, "b", k);
        m.pieces.push_back(std::move(b));
        if (spec.hem != Hem::Rolled) m.pieces.push_back(std::move(w));
    }
    m.flanges.push_back({F, spec, edges});
    return okStatus();
}

namespace {
template <class Fn>
void forEachParallelWall(const Model& m, const Vec3& normal, Fn fn) {
    for (size_t i = 0; i < m.pieces.size(); ++i) {
        const Piece& pc = m.pieces[i];
        if (pc.kind != Piece::Kind::Wall) continue;
        const Transform3 F = fold(m, int(i));
        if (1 - std::abs((F.linear() * Vec3::UnitZ()).dot(normal)) > SHEET_PARALLEL_TOL) continue;
        if (fn(int(i), pc, F, F.inverse())) return;
    }
}
}

std::optional<int> wallOnPlane(const Model& m, const Plane& plane, const Point3& probe) {
    const double T = m.params.thickness;
    std::optional<int> out;
    forEachParallelWall(m, plane.normal, [&](int i, const Piece& pc, const Transform3&, const Transform3& inv) {
        const double z = (inv * plane.origin).z();
        if (std::abs(z) > SHEET_MATCH_TOL && std::abs(z - T) > SHEET_MATCH_TOL) return false;
        if (!insidePiece(pc, xy(inv * probe), SHEET_MATCH_TOL)) return false;
        out = i;
        return true;
    });
    return out;
}

std::optional<int> wallUnder(const Model& m, const Vec3& normal, const Point3& probe) {
    const double T = m.params.thickness;
    std::optional<int> best;
    double bestD = 0;
    forEachParallelWall(m, normal, [&](int i, const Piece& pc, const Transform3&, const Transform3& inv) {
        const Vec3 q = inv * probe;
        if (!insidePiece(pc, xy(q), SHEET_MATCH_TOL)) return false;
        const double dist = std::abs(q.z() - T / 2);
        if (!best || dist < bestD - SHEET_MATCH_TOL) best = i, bestD = dist;
        return false;
    });
    return best;
}

std::vector<int> wallsAlong(const Model& m, const Vec3& normal, const Point3& probe, double lo, double hi) {
    const double T = m.params.thickness;
    std::vector<int> out;
    forEachParallelWall(m, normal, [&](int i, const Piece& pc, const Transform3& F, const Transform3& inv) {
        const Vec3 q = inv * probe;
        if (!insidePiece(pc, xy(q), SHEET_MATCH_TOL)) return false;
        const double s = normal.dot(F * Vec3(q.x(), q.y(), T / 2) - probe);
        if (s >= lo - SHEET_MATCH_TOL && s <= hi + SHEET_MATCH_TOL) out.push_back(i);
        return false;
    });
    return out;
}

std::optional<int> wallOfRim(const Model& m, const Vec3& axis, const Point3& facePoint) {
    const double T = m.params.thickness;
    std::optional<int> out;
    forEachParallelWall(m, axis.normalized(), [&](int i, const Piece& pc, const Transform3&, const Transform3& inv) {
        const Vec3 q = inv * facePoint;
        if (q.z() < -SHEET_MATCH_TOL || q.z() > T + SHEET_MATCH_TOL) return false;
        if (!insidePiece(pc, xy(q), SHEET_MATCH_TOL)) return false;
        out = i;
        return true;
    });
    return out;
}

void addTab(Model& m, int wall, Region region, const std::string& feature) {
    Piece p;
    p.kind = Piece::Kind::Wall;
    p.feature = feature;
    p.parent = wall;
    p.region = std::move(region);
    p.faceA = m.pieces.at(size_t(wall)).faceA;
    p.faceB = m.pieces.at(size_t(wall)).faceB;
    m.pieces.push_back(std::move(p));
}

namespace {

std::optional<Point2> attachmentOf(const Model& m, int wall) {
    const int p = m.pieces.at(size_t(wall)).parent;
    if (p < 0) return std::nullopt;
    const Piece& z = m.pieces.at(size_t(p));
    if (z.kind == Piece::Kind::Bend) return Point2(z.origin + z.ba * z.out + 0.5 * (z.w0 + z.w1) * z.axis);
    return Point2(regionBox(z.region).center());
}

}

bool lineBendKeepsLeft(const Model& m, int wall, const Point2& q, const Vec2& a, bool fixedLeft) {
    const auto at = attachmentOf(m, wall);
    if (!at) return fixedLeft;
    const Vec2 toMoving = fixedLeft ? Vec2(-perp(a)) : perp(a);
    return (*at - q).dot(toMoving) > 0 ? !fixedLeft : fixedLeft;
}

Status addLineBend(const kernel::Kernel& k, Model& m, int wall, const Point2& q, const Vec2& a, bool fixedLeftAsked, bool up,
                   double angle, double radius, const std::string& F, int bendNo, double radius2) {
    const Params& P = m.params;
    const double T = P.thickness, K = P.kFactor;
    const bool cone = radius2 >= 0 && std::abs(radius2 - radius) > SHEET_CONE_TOL;
    const double ba = cone ? 0.0 : bendAllowance(angle, radius, P);
    const bool fixedLeft = lineBendKeepsLeft(m, wall, q, a, fixedLeftAsked);
    const Vec2 left = perp(a);
    const Vec2 out = fixedLeft ? Vec2(-left) : left;
    const Vec2 axis = perp(out);
    const Point2 origin = q - (ba / 2) * out;
    const Piece W = m.pieces.at(size_t(wall));
    double ext = 1;
    forEachSeg(W.region, [&](const Seg& s) {
        ext = std::max({ext, (s.a - origin).norm(), (s.b - origin).norm(), (s.c - origin).norm() + s.r});
    });
    const double BIG = 2 * ext + 1;
    Transform3 G = Transform3::Identity();
    G.linear().row(0) = Vec3(out.x(), out.y(), 0);
    G.linear().row(1) = Vec3(axis.x(), axis.y(), 0);
    G.linear().row(2) = Vec3::UnitZ();
    G.translation() = -(G.linear() * lift(origin, 0));
    const Transform3 toFlat = G.inverse();
    Piece probe = W;
    probe.parent = -1;
    Model mm;
    mm.params = P;
    mm.root = toFlat.inverse();
    mm.pieces = {probe};
    const double bandW = std::max(ba, 1e-3);
    auto solid = buildPieces(k, mm, true, [](const kernel::OpResult& r, const std::vector<std::vector<std::string>>&) {
        return std::vector<std::string>(r.history.faceOrigins.size());
    });
    if (!solid || solid->empty()) return Error("SHEET_BEND_NO_WALL");
    auto volumeIn = [&](std::vector<Point2> poly) -> Result<double> {
        double area2 = 0;
        for (size_t i = 0; i < poly.size(); ++i) area2 += geom2::cross2(poly[i], poly[(i + 1) % poly.size()]);
        if (area2 < 0) std::reverse(poly.begin(), poly.end());
        kernel::Profile band;
        band.plane.origin = Point3(0, 0, -SHEET_TOOL_MARGIN);
        for (size_t i = 0; i < poly.size(); ++i) {
            kernel::Segment3 s;
            s.id = "s" + std::to_string(i + 1);
            s.p1 = lift(poly[i], -SHEET_TOOL_MARGIN);
            s.p2 = lift(poly[(i + 1) % poly.size()], -SHEET_TOOL_MARGIN);
            band.outer.segments.push_back(s);
        }
        auto bandBody = kernel::build(k).extrude(band, kernel::Extent{kernel::Extent::Kind::Blind, T + 2 * SHEET_TOOL_MARGIN, {}}, false);
        if (!bandBody) return bandBody.error();
        auto inter = kernel::booleans(k).boolean(kernel::BoolKind::Intersect, solid->front().shape, bandBody->shape);
        if (!inter || inter->shape.null() || kernel::topology(k).counts(inter->shape).solids == 0) return 0.0;
        return kernel::mass(k).volume(inter->shape);
    };
    double w0 = 0, w1 = 0;
    {
        kernel::Profile band;
        band.plane.origin = Point3(0, 0, -SHEET_TOOL_MARGIN);
        auto addL = [&](Point2 p1, Point2 p2, const char* id) {
            kernel::Segment3 s;
            s.id = id;
            s.p1 = lift(p1, -SHEET_TOOL_MARGIN);
            s.p2 = lift(p2, -SHEET_TOOL_MARGIN);
            band.outer.segments.push_back(s);
        };
        addL({0, -BIG}, {bandW, -BIG}, "s1"), addL({bandW, -BIG}, {bandW, BIG}, "s2"), addL({bandW, BIG}, {0, BIG}, "s3"),
            addL({0, BIG}, {0, -BIG}, "s4");
        auto bandBody = kernel::build(k).extrude(band, kernel::Extent{kernel::Extent::Kind::Blind, T + 2 * SHEET_TOOL_MARGIN, {}}, false);
        if (!bandBody) return bandBody.error();
        auto inter = kernel::booleans(k).boolean(kernel::BoolKind::Intersect, solid->front().shape, bandBody->shape);
        if (!inter || inter->shape.null() || kernel::topology(k).counts(inter->shape).solids == 0) return Error("SHEET_BEND_NO_WALL");
        const double V = kernel::mass(k).volume(inter->shape);
        const BBox3 bb = kernel::measure(k).bbox(inter->shape);
        w0 = bb.min().y(), w1 = bb.max().y();
        const double rect = (w1 - w0) * bandW * T;
        if (!(V > 0) || std::abs(V - rect) > SHEET_AREA_REL_TOL * rect + 1e-9) return Error("SHEET_BEND_NOT_RECT");
    }
    Piece b;
    b.kind = Piece::Kind::Bend;
    b.feature = F;
    b.parent = wall;
    b.angle = angle;
    b.up = up;
    b.faceIn = labelK(F, "bi", bendNo);
    b.faceOut = labelK(F, "bo", bendNo);
    b.faceL = labelK(F, "bl", bendNo);
    b.faceR = labelK(F, "br", bendNo);
    b.faceS = labelK(F, "bs", bendNo);
    b.faceE = labelK(F, "be", bendNo);
    Point2 cutO0 = origin, cutO1 = origin + ba * out;
    Vec2 cutA0 = axis, cutA1 = axis, cutN0 = out, cutN1 = out;
    double BIGc = BIG;
    if (!cone) {
        b.origin = origin, b.axis = axis, b.out = out, b.w0 = w0, b.w1 = w1, b.ba = ba, b.radius = radius;
        b.region = bendRect(origin, axis, out, w0, w1, 0, ba, b.faceS, b.faceE, b.faceL, b.faceR);
    } else {
        const bool startAtW0 = axis.dot(a) > 0;
        const double rw0 = startAtW0 ? radius : radius2, rw1 = startAtW0 ? radius2 : radius;
        const double Wd = w1 - w0, dr = rw1 - rw0;
        if (!(std::abs(dr) < Wd * (1 - 1e-9))) return Error("SHEET_CONE_STEEP").withObject(F);
        const double alpha = std::asin(std::abs(dr) / Wd), sa = std::sin(alpha), ca = std::cos(alpha);
        const double m0 = (rw0 + K * T * ca) / sa, m1 = (rw1 + K * T * ca) / sa;
        const Vec2 e = dr > 0 ? axis : Vec2(-axis);
        const Point2 E0 = origin + w0 * axis;
        const Point2 apex = E0 - m0 * e;
        const double c = (std::cos(angle) - sa * sa) / (ca * ca);
        if (c < -1 + 1e-12) return Error("SHEET_CONE_ANGLE").withObject(F).with("actual", angle).with("expected", PI - 2 * alpha);
        const double psi = std::acos(std::min(1.0, c)), phi = psi * sa;
        const double sgnE = geom2::cross2(e, out) > 0 ? 1.0 : -1.0;
        auto rot = [](const Vec2& v, double t) {
            return Vec2(std::cos(t) * v.x() - std::sin(t) * v.y(), std::sin(t) * v.x() + std::cos(t) * v.y());
        };
        const Vec2 e0 = rot(e, -sgnE * phi / 2), e1 = rot(e, sgnE * phi / 2);
        const double cosH = std::cos(phi / 2), l0 = m0 / cosH, l1 = m1 / cosH;
        bool beyond = false;
        forEachSeg(W.region, [&](const Seg& s) {
            for (const Point2& p : {s.a, s.b}) beyond = beyond || (p - apex).dot(e) < SHEET_MATCH_TOL;
            if (s.kind == Seg::Kind::Arc) beyond = beyond || (s.c - apex).dot(e) - s.r < SHEET_MATCH_TOL;
        });
        if (beyond) return Error("SHEET_BEND_NOT_RECT").withObject(F).with("detail", std::string("apex"));
        const Point2 A0 = apex + l0 * e0, A1 = apex + l1 * e0, B1 = apex + l1 * e1, B0 = apex + l0 * e1;
        BIGc = ((apex - origin).norm() + BIG) / cosH + 1;
        auto toStrip = [&](const Point2& p) {
            const Vec3 v = G * lift(p, 0);
            return Point2(v.x(), v.y());
        };
        auto Vw = volumeIn({toStrip(apex), toStrip(Point2(apex + BIGc * e0)), toStrip(Point2(apex + BIGc * e1))});
        if (!Vw) return Vw.error();
        const double quad = 0.5 * std::sin(phi) * std::abs(l1 * l1 - l0 * l0) * T;
        if (!(*Vw > 0) || std::abs(*Vw - quad) > SHEET_AREA_REL_TOL * quad + 1e-9) return Error("SHEET_BEND_NOT_RECT");
        const Vec2 axisB = dr > 0 ? e0 : Vec2(-e0), axis1 = dr > 0 ? e1 : Vec2(-e1);
        auto rightOf = [](const Vec2& v) { return Vec2(v.y(), -v.x()); };
        b.origin = A0, b.axis = axisB, b.out = rightOf(axisB), b.w0 = 0, b.w1 = Wd / cosH;
        b.radius = l0 * sa - K * T * ca, b.radius2 = l1 * sa - K * T * ca;
        b.ba = phi * l0;
        Region r;
        if (geom2::cross2(A1 - A0, B1 - A0) > 0)
            r.outer = {line(A0, A1, b.faceS), line(A1, B1, b.faceR), line(B1, B0, b.faceE), line(B0, A0, b.faceL)};
        else
            r.outer = {line(A0, B0, b.faceL), line(B0, B1, b.faceE), line(B1, A1, b.faceR), line(A1, A0, b.faceS)};
        b.region = std::move(r);
        cutO0 = apex, cutO1 = apex, cutA0 = axisB, cutA1 = axis1, cutN0 = b.out, cutN1 = rightOf(axis1);
    }
    auto sideOf = [](const Point2& p, const Point2& o, const Vec2& n) { return (p - o).dot(n); };
    auto onMoving = [&](const Point2& p) { return sideOf(p, cutO1, cutN1) > SHEET_MATCH_TOL; };
    auto onFixed = [&](const Point2& p) { return sideOf(p, cutO0, cutN0) < -SHEET_MATCH_TOL; };
    const int bendIdx = int(m.pieces.size()), movingIdx = bendIdx + 1;
    std::vector<int> moving;
    for (size_t i = 0; i < m.pieces.size(); ++i) {
        const Piece& c = m.pieces[i];
        if (c.parent != wall || c.kind != Piece::Kind::Bend) continue;
        const Point2 p0 = c.origin + c.w0 * c.axis, p1 = c.origin + c.w1 * c.axis;
        if (onMoving(p0) && onMoving(p1)) moving.push_back(int(i));
        else if (!(onFixed(p0) && onFixed(p1))) return Error("SHEET_BEND_CROSSES");
    }
    for (int i : moving) m.pieces[size_t(i)].parent = movingIdx;
    for (size_t i = 0; i < m.pieces.size(); ++i) {
        Piece& c = m.pieces[i];
        if (c.parent == wall && c.kind == Piece::Kind::Wall && onMoving(Point2(regionBox(c.region).center()))) c.parent = movingIdx;
    }
    for (auto& c : m.corners)
        if (c.piece == wall && onMoving(c.at)) c.piece = movingIdx;
    for (auto& h : m.holeForms)
        if (h.wall == wall && onMoving(h.at)) h.wall = movingIdx;
    for (auto& f : m.forms)
        if (f.wall == wall && onMoving(f.at)) f.wall = movingIdx;
    auto lab = [&](const char* tag, int j) { return label(F, std::string(tag) + "_" + std::to_string(j)); };
    const std::string c1 = "c" + std::to_string(2 * bendNo - 1), c2 = "c" + std::to_string(2 * bendNo);
    Piece fixedPart = W;
    fixedPart.ops.push_back({PieceOp::Kind::Intersect, bendRect(cutO0, cutA0, cutN0, -BIGc, BIGc, -BIGc, 0, lab(c1.c_str(), 1),
                                                                lab(c1.c_str(), 3), lab(c1.c_str(), 4), lab(c1.c_str(), 2))});
    Piece movingPart = W;
    movingPart.parent = bendIdx;
    movingPart.ops.push_back({PieceOp::Kind::Intersect, bendRect(cutO1, cutA1, cutN1, -BIGc, BIGc, 0, BIGc, lab(c2.c_str(), 1),
                                                                 lab(c2.c_str(), 3), lab(c2.c_str(), 4), lab(c2.c_str(), 2))});
    m.pieces[size_t(wall)] = std::move(fixedPart);
    m.pieces.push_back(std::move(b));
    m.pieces.push_back(std::move(movingPart));
    return okStatus();
}

Status addJog(const kernel::Kernel& k, Model& m, int wall, const Point2& p1, const Point2& p2, bool fixedLeft, bool up,
              double angle, double radius, double height, std::optional<Position> position, const std::string& F) {
    const Params& P = m.params;
    const double T = P.thickness, ba = bendAllowance(angle, radius, P);
    const Piece& W = m.pieces.at(size_t(wall));
    auto strictlyInside = [&](const Point2& p) {
        const double e = 10 * SHEET_MATCH_TOL;
        for (const Vec2& v : {Vec2(0, 0), Vec2(e, 0), Vec2(-e, 0), Vec2(0, e), Vec2(0, -e)})
            if (!insidePiece(W, Point2(p + v), -1)) return false;
        return true;
    };
    if (strictlyInside(p1) || strictlyInside(p2)) return Error("SHEET_JOG_LINE");
    const double hmin = jogMinHeight(angle, radius, T);
    const double mid = (height - hmin) / std::sin(angle);
    if (mid < 0) return Error("SHEET_JOG_HEIGHT").with("actual", height).with("expected", hmin);
    const Vec2 a = (p2 - p1).normalized();
    const Vec2 out = fixedLeft ? Vec2(-perp(a)) : perp(a);
    const double s1 = position ? -setback(*position, angle, radius, T) : -ba / 2;
    const int movingIdx = int(m.pieces.size()) + 1;
    const Point2 c1(p1 + (s1 + ba / 2) * out), c2(p1 + (s1 + 1.5 * ba + mid) * out);
    if (lineBendKeepsLeft(m, wall, c1, a, fixedLeft) != fixedLeft) {
        if (auto st = addLineBend(k, m, wall, c2, a, !fixedLeft, !up, angle, radius, F, 2); !st) return st;
        return addLineBend(k, m, movingIdx, c1, a, !fixedLeft, up, angle, radius, F, 1);
    }
    if (auto st = addLineBend(k, m, wall, c1, a, fixedLeft, up, angle, radius, F, 1); !st) return st;
    return addLineBend(k, m, movingIdx, c2, a, fixedLeft, !up, angle, radius, F, 2);
}

void addCut(Model& m, Region region, const std::string& feature, int wall) { m.cuts.push_back({std::move(region), feature, wall}); }

std::optional<CornerAt> cornerOfEdge(const Model& m, const Point3& p1, const Point3& p2) {
    const double T = m.params.thickness;
    for (size_t i = 0; i < m.pieces.size(); ++i) {
        const Piece& pc = m.pieces[i];
        if (pc.kind != Piece::Kind::Wall) continue;
        const Transform3 inv = fold(m, int(i)).inverse();
        const Vec3 a = inv * p1, b = inv * p2;
        const Vec3 d = b - a;
        if (d.norm() < SHEET_MIN_LENGTH || 1 - std::abs(d.normalized().z()) > SHEET_PARALLEL_TOL) continue;
        const double lo = std::min(a.z(), b.z()), hi = std::max(a.z(), b.z());
        if (std::abs(lo) > SHEET_MATCH_TOL || std::abs(hi - T) > SHEET_MATCH_TOL) continue;
        const Point2 at = xy((a + b) / 2);
        if (insidePiece(pc, at, SHEET_MATCH_TOL)) return CornerAt{int(i), at};
    }
    return std::nullopt;
}

namespace {

Point2 mapXY(const Transform3& H, const Point2& p) { return xy(H * lift(p, 0)); }

Region mapRegion(const Region& r, const Transform3& H, const std::function<std::string(const std::string&)>& relabel) {
    const Eigen::Matrix2d L = H.linear().topLeftCorner<2, 2>();
    const bool reflect = L.determinant() < 0;
    auto loop = [&](const Loop& in) {
        Loop out;
        for (Seg g : in) {
            g.a = mapXY(H, g.a), g.b = mapXY(H, g.b), g.c = mapXY(H, g.c);
            for (auto& q : g.curve.poles) q = mapXY(H, q);
            if (reflect && g.kind == Seg::Kind::Arc) {
                std::swap(g.a, g.b);
                g.rev = !g.rev;
            }
            g.label = relabel(g.label);
            out.push_back(std::move(g));
        }
        return out;
    };
    Region o;
    o.outer = loop(r.outer);
    for (const auto& h : r.holes) o.holes.push_back(loop(h));
    return o;
}

Point2 anchorOf(const Region& r, const Piece& P) {
    std::vector<Point2> pts;
    for (const auto& g : r.outer) {
        if (g.kind == Seg::Kind::Circle) {
            pts.push_back(g.c + Vec2(g.r, 0));
            continue;
        }
        pts.push_back(g.a);
        if (g.kind == Seg::Kind::Line) pts.push_back((g.a + g.b) / 2);
        else if (g.kind == Seg::Kind::Arc) {
            const double a0 = angleOf(g.a - g.c), sw = ccwSweep(g.c, g.a, g.b);
            pts.push_back(g.c + g.r * Vec2(std::cos(a0 + sw / 2), std::sin(a0 + sw / 2)));
        } else pts.push_back((g.a + g.b) / 2);
    }
    for (const auto& q : pts)
        if (insidePiece(P, q, SHEET_MATCH_TOL)) return q;
    return pts.empty() ? Point2::Zero() : pts.front();
}

std::optional<std::pair<int, Transform3>> targetWall(const Model& m, const Transform3& G, const Point2& anchor) {
    const double T = m.params.thickness;
    for (size_t i = 0; i < m.pieces.size(); ++i) {
        const Piece& pc = m.pieces[i];
        if (pc.kind != Piece::Kind::Wall) continue;
        const Transform3 H = fold(m, int(i)).inverse() * G;
        if (1 - std::abs((H.linear() * Vec3::UnitZ()).z()) > SHEET_PARALLEL_TOL) continue;
        if (std::abs((H * Vec3(0, 0, T / 2)).z() - T / 2) > SHEET_MATCH_TOL) continue;
        if (insidePiece(pc, mapXY(H, anchor), SHEET_MATCH_TOL)) return std::make_pair(int(i), H);
    }
    return std::nullopt;
}

}

Status copyContribution(Model& m, const Model& m0, const std::string& src, const Transform3& X,
                        const std::function<std::string(const std::string&)>& relabel, const std::string& F,
                        const std::string& instance) {
    const double T = m0.params.thickness;
    auto noWall = [&] { return Error("SHEET_PATTERN_NO_WALL").with("id", src).with("name", instance); };
    bool any = false;
    std::vector<const FlangeRec*> recs;
    for (const auto& r : m0.flanges)
        if (r.feature == src) recs.push_back(&r);
    for (size_t i = 0; i < m0.pieces.size(); ++i) {
        const Piece& p = m0.pieces[i];
        if (p.feature != src) continue;
        any = true;
        const bool tab = p.kind == Piece::Kind::Wall && p.parent >= 0 && m0.pieces[size_t(p.parent)].kind == Piece::Kind::Wall;
        if (!tab && recs.empty()) return Error("SHEET_PATTERN_SOURCE").with("id", src);
    }
    for (const auto& c : m0.corners)
        if (c.feature == src) return Error("SHEET_PATTERN_SOURCE").with("id", src);
    for (const auto& p : m0.pieces)
        for (const auto& op : p.ops)
            if (op.kind == PieceOp::Kind::Add && !op.region.outer.empty() && op.region.outer.front().label.rfind(src + ".", 0) == 0)
                return Error("SHEET_PATTERN_SOURCE").with("id", src);
    for (const auto& c : m0.cuts) {
        if (c.feature != src) continue;
        any = true;
        int P = c.wall;
        if (P < 0 || P >= int(m0.pieces.size())) {
            P = -1;
            for (size_t i = 0; i < m0.pieces.size() && P < 0; ++i)
                if (m0.pieces[i].kind == Piece::Kind::Wall && insidePiece(m0.pieces[i], anchorOf(c.region, m0.pieces[i]), SHEET_MATCH_TOL))
                    P = int(i);
            if (P < 0) return noWall();
        }
        const Point2 anchor = anchorOf(c.region, m0.pieces[size_t(P)]);
        const auto t = targetWall(m, X * fold(m0, P), anchor);
        if (!t) return noWall();
        addCut(m, mapRegion(c.region, t->second, relabel), F, t->first);
        m.cuts.back().byTool = c.byTool;
    }
    for (const auto& h : m0.holeForms) {
        if (h.feature != src) continue;
        const auto t = targetWall(m, X * fold(m0, h.wall), h.at);
        if (!t) return noWall();
        HoleForm c = h;
        c.wall = t->first;
        c.at = mapXY(t->second, h.at);
        if ((t->second.linear() * Vec3::UnitZ()).z() < 0) c.fromB = !c.fromB;
        c.feature = F;
        c.side = relabel(h.side), c.bottom = relabel(h.bottom), c.inner = relabel(h.inner);
        m.holeForms.push_back(std::move(c));
    }
    for (size_t i = 0; i < m0.pieces.size(); ++i) {
        const Piece& p = m0.pieces[i];
        if (p.feature != src || p.kind != Piece::Kind::Wall || p.parent < 0 || m0.pieces[size_t(p.parent)].kind != Piece::Kind::Wall) continue;
        if (p.region.outer.empty()) continue;
        const auto t = targetWall(m, X * fold(m0, p.parent), p.region.outer.front().a);
        if (!t) return noWall();
        addTab(m, t->first, mapRegion(p.region, t->second, relabel), F);
    }
    for (const FlangeRec* rec : recs) {
        any = true;
        std::vector<EdgeOnWall> edges;
        for (const auto& e : rec->edges) {
            const Transform3 G = X * fold(m0, e.piece);
            const double z = e.onB ? T : 0;
            const Point3 p1 = G * lift(e.q1, z), p2 = G * lift(e.q2, z);
            const Vec3 o = G.linear() * lift(e.out, 0);
            std::optional<EdgeOnWall> found;
            for (size_t i = 0; i < m.pieces.size() && !found; ++i) {
                const Piece& pc = m.pieces[i];
                if (pc.kind != Piece::Kind::Wall) continue;
                const Transform3 inv = fold(m, int(i)).inverse();
                const Vec3 a = inv * p1, b = inv * p2, ol = inv.linear() * o;
                const bool onB = std::abs(a.z() - T) <= SHEET_MATCH_TOL && std::abs(b.z() - T) <= SHEET_MATCH_TOL;
                const bool onA = std::abs(a.z()) <= SHEET_MATCH_TOL && std::abs(b.z()) <= SHEET_MATCH_TOL;
                if ((!onA && !onB) || std::abs(ol.z()) > 1e-6) continue;
                const Vec2 out = xy(ol).normalized();
                const Point2 mid = xy((a + b) / 2);
                const double eps = std::min(T, 0.5);
                if (!insidePiece(pc, mid - eps * out, SHEET_MATCH_TOL) || insidePiece(pc, mid + eps * out, SHEET_MATCH_TOL)) continue;
                bool taken = false;
                for (const auto& r : m.flanges)
                    for (const auto& oe : r.edges) {
                        const bool same = (oe.q1 - xy(a)).norm() <= SHEET_MATCH_TOL ? (oe.q2 - xy(b)).norm() <= SHEET_MATCH_TOL
                                                                                    : (oe.q1 - xy(b)).norm() <= SHEET_MATCH_TOL && (oe.q2 - xy(a)).norm() <= SHEET_MATCH_TOL;
                        taken = taken || (oe.piece == int(i) && oe.onB == onB && same);
                    }
                if (taken) continue;
                EdgeOnWall w;
                w.piece = int(i);
                w.onB = onB;
                w.out = out;
                w.q1 = xy(a);
                w.q2 = xy(b);
                if ((w.q2 - w.q1).dot(perp(out)) < 0) std::swap(w.q1, w.q2);
                w.name = e.name;
                found = w;
            }
            if (!found) return noWall();
            edges.push_back(*found);
        }
        FlangeSpec spec = rec->spec;
        if (X.linear().determinant() < 0) std::swap(spec.offsetStart, spec.offsetEnd);
        const size_t piecesBefore = m.pieces.size();
        std::vector<size_t> opsBefore;
        for (const auto& p : m.pieces) opsBefore.push_back(p.ops.size());
        if (auto st = addFlanges(m, edges, spec, src); !st) return st;
        m.flanges.back().feature = F;
        std::vector<const Piece*> srcBends;
        std::vector<std::pair<std::string, std::string>> srcLabels;
        for (size_t i = 0; i < m0.pieces.size(); ++i)
            if (m0.pieces[i].kind == Piece::Kind::Bend && m0.pieces[i].feature == src)
                srcBends.push_back(&m0.pieces[i]), srcLabels.push_back(perfLabels(m0, int(i)));
        for (size_t i = piecesBefore, k = 0; i < m.pieces.size(); ++i) {
            Piece& p = m.pieces[i];
            if (p.kind != Piece::Kind::Bend || k >= srcBends.size()) continue;
            p.perf = srcBends[k]->perf, p.edge = srcBends[k]->edge, p.trim = srcBends[k]->trim;
            p.perfSlot = srcLabels[k].first, p.perfEdge = srcLabels[k].second;
            ++k;
        }
        auto relabelRegion = [&](Region& r) {
            for (auto& g : r.outer) g.label = relabel(g.label);
            for (auto& h : r.holes)
                for (auto& g : h) g.label = relabel(g.label);
        };
        for (size_t i = 0; i < m.pieces.size(); ++i) {
            Piece& p = m.pieces[i];
            const size_t from = i < piecesBefore ? opsBefore[i] : 0;
            for (size_t k = from; k < p.ops.size(); ++k) relabelRegion(p.ops[k].region);
            if (i < piecesBefore) continue;
            p.feature = F;
            relabelRegion(p.region);
            for (auto* l : {&p.faceA, &p.faceB, &p.faceIn, &p.faceOut, &p.faceL, &p.faceR, &p.faceS, &p.faceE, &p.perfSlot, &p.perfEdge})
                if (!l->empty()) *l = relabel(*l);
        }
    }
    if (!any) return Error("REGEN_INPUT_ERROR").with("id", src);
    return okStatus();
}

namespace {

std::vector<std::pair<BendLine, int>> wholeBendLines(const Model& m) {
    std::vector<std::pair<BendLine, int>> out;
    for (size_t zi = 0; zi < m.pieces.size(); ++zi) {
        const Piece& p = m.pieces[zi];
        if (p.kind != Piece::Kind::Bend) continue;
        const int n = std::max(1, p.steps);
        if (pieceMap(p) == PieceMap::Cone) {
            if (auto z = coneZone(p, m.params.thickness, m.params.kFactor)) {
                for (int i = 0; i < n; ++i) {
                    const double a = z->sgn * z->phi * (i + 0.5) / n;
                    const Vec2 e(std::cos(a) * z->e0.x() - std::sin(a) * z->e0.y(), std::sin(a) * z->e0.x() + std::cos(a) * z->e0.y());
                    out.push_back({{z->apex + z->l0 * e, z->apex + z->l1 * e, p.up, p.angle / n, p.radius, p.feature, n}, int(zi)});
                }
                continue;
            }
        }
        for (int i = 0; i < n; ++i) {
            const Point2 mid = p.origin + (p.ba * (i + 0.5) / n) * p.out;
            out.push_back({{mid + p.w0 * p.axis, mid + p.w1 * p.axis, p.up, p.angle / n, p.radius, p.feature, n}, int(zi)});
        }
    }
    return out;
}

std::pair<std::vector<BendLine>, std::vector<BendLineGroup>> clippedBendLines(const Model& m) {
    std::pair<std::vector<BendLine>, std::vector<BendLineGroup>> out;
    const auto whole = wholeBendLines(m);
    if (whole.empty()) return out;
    const PerfLayout perf = perforate(m);
    const std::vector<EndCut> ends = endReliefs(m);
    auto regionsOf = [&](int zone) {
        std::vector<const Region*> r;
        for (const auto& c : m.cuts) r.push_back(&c.region);
        for (const auto& pc : perf.cuts)
            if (pc.bend == zone) r.push_back(&pc.region);
        for (const auto& ec : ends)
            if (std::find(ec.pieces.begin(), ec.pieces.end(), zone) != ec.pieces.end()) r.push_back(&ec.region);
        return r;
    };
    for (size_t li = 0; li < whole.size(); ++li) {
        const auto& [bl, zone] = whole[li];
        const double len = (bl.b - bl.a).norm();
        if (len < 1e-12) continue;
        const Vec2 dir = (bl.b - bl.a) / len;
        std::vector<std::pair<double, double>> removed;
        for (const Region* r : regionsOf(zone)) {
            const auto t = lineCrossings(*r, bl.a, dir);
            for (size_t j = 0; j + 1 < t.size(); j += 2) {
                const double x = std::max(t[j], 0.0), y = std::min(t[j + 1], len);
                if (y > x) removed.push_back({x, y});
            }
        }
        std::sort(removed.begin(), removed.end());
        std::vector<std::pair<double, double>> kept;
        double from = 0;
        for (const auto& [x, y] : removed) {
            if (x - from >= SHEET_MIN_LENGTH) kept.push_back({from, x});
            from = std::max(from, y);
        }
        if (len - from >= SHEET_MIN_LENGTH) kept.push_back({from, len});
        size_t best = 0;
        for (size_t k = 1; k < kept.size(); ++k)
            if (kept[k].second - kept[k].first > kept[best].second - kept[best].first + 1e-9) best = k;
        for (size_t k = 0; k < kept.size(); ++k) {
            BendLine part = bl;
            if (kept[k].first > 0) part.a = bl.a + kept[k].first * dir;
            if (kept[k].second < len) part.b = bl.a + kept[k].second * dir;
            out.first.push_back(std::move(part));
            out.second.push_back({int(li), zone, k == best});
        }
    }
    return out;
}

}

std::vector<BendLine> bendLines(const Model& m) { return clippedBendLines(m).first; }

std::vector<BendLineGroup> bendLineGroups(const Model& m) { return clippedBendLines(m).second; }

}
