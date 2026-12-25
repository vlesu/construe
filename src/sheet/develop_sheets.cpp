// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "sheet/sheet.h"

#include "base_error/cancel.h"
#include "base_geom/constants.h"
#include "base_geom/spline.h"
#include "kernel/algorithms.h"
#include "kernel/kernel_develop.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_topology.h"

#include <Eigen/Eigenvalues>

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace construe::sheet {

namespace {

using MK = kernel::DevelopMap::Kind;

Vec3 mapNormalAt(const kernel::DevelopMap& m, const Point3& q) {
    if (m.kind == MK::Plane) return m.axis;
    Vec3 d = q - m.origin;
    Vec3 radial = d - d.dot(m.axis) * m.axis;
    radial = radial.norm() > 0 ? Vec3(radial.normalized()) : m.xRef;
    if (m.kind == MK::Cylinder) return radial;
    return std::cos(m.halfAngle) * radial - std::sin(m.halfAngle) * m.axis;
}

}

double regionArea(const Region& r) {
    auto loop = [](const Loop& l) {
        if (l.size() == 1 && l[0].kind == Seg::Kind::Circle) return PI * l[0].r * l[0].r;
        std::vector<Point2> pts;
        for (const auto& s : l) {
            std::vector<Point2> q;
            if (s.kind == Seg::Kind::Line) {
                q = {s.a};
            } else if (s.kind == Seg::Kind::Arc) {
                const double a0 = std::atan2(s.a.y() - s.c.y(), s.a.x() - s.c.x());
                double a1 = std::atan2(s.b.y() - s.c.y(), s.b.x() - s.c.x());
                if (a1 <= a0) a1 += 2 * PI;
                for (int i = 0; i < 256; ++i) {
                    const double t = a0 + (a1 - a0) * i / 256;
                    q.push_back(s.c + s.r * Vec2(std::cos(t), std::sin(t)));
                }
            } else if (s.kind == Seg::Kind::Spline) {
                const spline::Flat f = spline::expand(s.curve);
                for (int i = 0; i < 256; ++i) q.push_back(spline::eval(f, f.a + (f.b - f.a) * i / 256));
            }
            if (s.rev) {
                std::vector<Point2> all = q;
                all.push_back(s.b);
                std::reverse(all.begin(), all.end());
                all.pop_back();
                q = all;
            }
            pts.insert(pts.end(), q.begin(), q.end());
        }
        double a = 0;
        for (size_t i = 0; i < pts.size(); ++i) {
            const Point2& p = pts[i];
            const Point2& n = pts[(i + 1) % pts.size()];
            a += p.x() * n.y() - n.x() * p.y();
        }
        return std::abs(a) / 2;
    };
    double a = loop(r.outer);
    for (const auto& h : r.holes) a -= loop(h);
    return a;
}

namespace {

Transform3 developedFrame(const kernel::DevelopMap& m) {
    const Vec3 yRef = m.axis.cross(m.xRef);
    Vec3 x, y, z;
    Point3 o;
    if (m.kind == MK::Plane) {
        o = m.origin, x = m.xRef, y = yRef, z = m.axis;
    } else if (m.kind == MK::Cylinder) {
        o = m.origin + m.radius * m.xRef, x = yRef, y = m.axis, z = m.xRef;
    } else {
        const double sa = std::sin(m.halfAngle), ca = std::cos(m.halfAngle);
        o = m.origin + m.radius * m.xRef, x = yRef, y = sa * m.xRef + ca * m.axis, z = ca * m.xRef - sa * m.axis;
    }
    Transform3 F = Transform3::Identity();
    F.linear().col(0) = x.normalized();
    F.linear().col(1) = y.normalized();
    F.linear().col(2) = z.normalized();
    F.translation() = o;
    return F;
}

double angleAbout(const kernel::DevelopMap& m, const Point3& P) {
    const Vec3 d = P - m.origin;
    return std::atan2(d.dot(m.axis.cross(m.xRef)), d.dot(m.xRef));
}

std::optional<Point2> onEdge(const Region& r, const std::string& label, const Point2& o, const Vec2& dir) {
    const Vec2 n(-dir.y(), dir.x());
    auto side = [&](const Point2& p) { return (p - o).dot(n); };
    std::optional<Point2> best;
    auto take = [&](const Point2& q) {
        if ((q - o).dot(dir) < -1e-9) return;
        if (!best || (q - o).dot(dir) < (*best - o).dot(dir)) best = q;
    };
    auto scan = [&](const Loop& l) {
        for (const auto& s : l) {
            if (s.label != label) continue;
            if (s.kind == Seg::Kind::Arc) {
                const Vec2 w = o - s.c;
                const double pb = w.dot(dir), disc = pb * pb - (w.squaredNorm() - s.r * s.r);
                if (disc < 0) continue;
                const double a0 = std::atan2(s.a.y() - s.c.y(), s.a.x() - s.c.x());
                double span = std::atan2(s.b.y() - s.c.y(), s.b.x() - s.c.x()) - a0;
                if (span <= 0) span += 2 * PI;
                for (const double lam : {-pb - std::sqrt(disc), -pb + std::sqrt(disc)}) {
                    const Point2 q = o + lam * dir;
                    double at = std::atan2(q.y() - s.c.y(), q.x() - s.c.x()) - a0;
                    if (at < 0) at += 2 * PI;
                    const double tolA = 1e-7 / std::max(s.r, 1e-9);
                    if (at <= span + tolA || at >= 2 * PI - tolA) take(q);
                }
                continue;
            }
            std::vector<Point2> pts;
            if (s.kind == Seg::Kind::Spline) {
                const spline::Flat f = spline::expand(s.curve);
                for (int i = 0; i <= 256; ++i) pts.push_back(spline::eval(f, f.a + (f.b - f.a) * i / 256));
            } else {
                pts = {s.a, s.b};
            }
            for (size_t i = 1; i < pts.size(); ++i) {
                const double s0 = side(pts[i - 1]), s1 = side(pts[i]);
                const bool touch = std::abs(s0) <= 1e-7 || std::abs(s1) <= 1e-7;
                if ((s0 > 0) == (s1 > 0) && !touch) continue;
                const double w = s1 != s0 ? s0 / (s0 - s1) : 0;
                take(pts[i - 1] + w * (pts[i] - pts[i - 1]));
            }
        }
    };
    scan(r.outer);
    for (const auto& h : r.holes) scan(h);
    return best;
}

}

Model developedModel(const kernel::DevelopMap& map, const Region& region, const Params& params) {
    Model m;
    m.params = params;
    Transform3 root = developedFrame(map);
    root.translation() -= params.kFactor * params.thickness * root.linear().col(2);
    m.root = root;
    Piece p;
    p.kind = map.kind != MK::Plane ? Piece::Kind::Roll : Piece::Kind::Wall;
    p.parent = -1;
    p.region = region;
    p.faceA = "a", p.faceB = "b";
    if (p.kind == Piece::Kind::Roll) {
        const Transform3 inv = root.inverse();
        p.roll = map;
        p.roll.origin = inv * map.origin;
        p.roll.axis = (inv.linear() * map.axis).normalized();
        p.roll.xRef = (inv.linear() * map.xRef).normalized();
    }
    m.pieces.push_back(std::move(p));
    return m;
}

namespace {

bool isTorseFace(const kernel::Kernel& k, const kernel::Shape& S, int f) {
    auto dv = kernel::develop(k).faceDevelopability(S, f);
    if (dv) return false;
    const std::string* name = dv.error().stringParam("name");
    return dv.error().code == "KERNEL_NOT_SUPPORTED" && name && *name == "surfaceType";
}

}

namespace {

struct RulingPair {
    Point3 p = Point3::Zero(), q = Point3::Zero();
};

std::vector<RulingPair> rulingsOf(const kernel::RuledDevelopment& rd) {
    std::vector<RulingPair> out;
    for (const auto& r : rd.rulings) out.push_back({r.p, r.q});
    return out;
}

int sameRuling(const RulingPair& a, const RulingPair& b) {
    if ((a.p - b.p).norm() <= SHEET_REC_TOL && (a.q - b.q).norm() <= SHEET_REC_TOL) return 0;
    if ((a.p - b.q).norm() <= SHEET_REC_TOL && (a.q - b.p).norm() <= SHEET_REC_TOL) return 1;
    return -1;
}

void swapEnds(std::vector<RulingPair>& v) {
    for (auto& r : v) std::swap(r.p, r.q);
}

std::optional<std::vector<RulingPair>> chainParts(std::vector<RulingPair> a, std::vector<RulingPair> b, const RulingPair& seam) {
    auto orient = [&](std::vector<RulingPair>& v, const RulingPair& start) {
        for (int pass = 0; pass < 2; ++pass) {
            if (const int s = sameRuling(v.front(), start); s >= 0) {
                if (s == 1) swapEnds(v);
                return true;
            }
            std::reverse(v.begin(), v.end());
        }
        return false;
    };
    if (!orient(a, seam)) {
        std::swap(a, b);
        if (!orient(a, seam)) return std::nullopt;
    }
    if (!orient(b, a.back())) return std::nullopt;
    if (sameRuling(b.back(), seam) != 0) return std::nullopt;
    a.insert(a.end(), b.begin() + 1, b.end());
    return a;
}

}

Result<RuledFaceDevelopment> developRuledFace(const kernel::Kernel& k, const kernel::Shape& S, int face, double lo,
                                              const Params& params, std::optional<Point3> seamAt, const Cancel* cancel) {
    auto fail = [&](const char* detail) { return Error("SHEET_DEVELOP_FACE").with("detail", std::string(detail)).with("face", double(face)); };
    auto rd = kernel::develop(k).developRuled(S, face, SHEET_RULED_TOL, cancel);
    if (!rd) return rd.error();
    std::vector<RulingPair> R = rulingsOf(*rd);
    if (R.size() < 2) return fail("loops");
    RuledFaceDevelopment out;
    out.maxStrain = rd->maxStrain;
    out.around = R.size() > 2 && sameRuling(R.front(), R.back()) == 0;
    if (out.around && seamAt) {
        size_t best = 0;
        double bd = HUGE_VAL;
        for (size_t i = 0; i < R.size(); ++i) {
            const Vec3 d = R[i].q - R[i].p;
            const double t = std::clamp((*seamAt - R[i].p).dot(d) / std::max(d.squaredNorm(), 1e-300), 0.0, 1.0);
            if (const double dd = (*seamAt - (R[i].p + t * d)).norm(); dd < bd) bd = dd, best = i;
        }
        if (best != 0 && best + 1 != R.size()) {
            kernel::Segment3 cut;
            cut.kind = kernel::Segment3::Kind::Line, cut.p1 = R[best].p, cut.p2 = R[best].q;
            auto sp = kernel::develop(k).splitFace(S, face, {cut}, cancel);
            if (!sp) return sp.error();
            std::vector<int> parts;
            for (size_t f = 0; f < sp->history.faceOrigins.size(); ++f)
                for (const auto& o : sp->history.faceOrigins[f])
                    if (o.kind == kernel::Origin::Kind::FromFace && o.input.face == face && o.modified) {
                        parts.push_back(int(f));
                        break;
                    }
            if (parts.size() != 2) return fail("seam");
            std::vector<std::vector<RulingPair>> pr;
            for (int f : parts) {
                auto r2 = kernel::develop(k).developRuled(sp->shape, f, SHEET_RULED_TOL, cancel);
                if (!r2) return r2.error();
                out.maxStrain = std::max(out.maxStrain, r2->maxStrain);
                pr.push_back(rulingsOf(*r2));
            }
            auto chained = chainParts(pr[0], pr[1], R[best]);
            if (!chained) return fail("seam");
            R = std::move(*chained);
        }
    }
    const double T = params.thickness, K = params.kFactor;
    std::vector<Point3> PA, PB, P, Q;
    std::vector<Vec3> NK;
    for (const auto& r : R) {
        Vec3 n = kernel::geometry(k).faceNormalAt(S, face, 0.5 * (r.p + r.q));
        if (!(n.norm() > 0)) return fail("surface");
        n.normalize();
        NK.push_back(n);
        PA.push_back(r.p + lo * n), PB.push_back(r.q + lo * n);
        P.push_back(PA.back() + K * T * n), Q.push_back(PB.back() + K * T * n);
    }
    if (out.around) PA.back() = PA.front(), PB.back() = PB.front(), NK.back() = NK.front(), P.back() = P.front(), Q.back() = Q.front();
    auto place = [](const Point2& o1, double r1, const Point2& o2, double r2, const Point2& ref, const Point2& from) {
        const Vec2 d = o2 - o1;
        const double L = d.norm(), x = (r1 * r1 - r2 * r2 + L * L) / (2 * L), y = std::sqrt(std::max(0.0, r1 * r1 - x * x));
        const Vec2 e = d / L, f(-e.y(), e.x());
        const Point2 c1 = o1 + x * e + y * f, c2 = o1 + x * e - y * f;
        auto right = [&](const Point2& c) { const Vec2 s = ref - from, w = c - from; return s.x() * w.y() - s.y() * w.x() < 0; };
        return right(c1) ? c1 : c2;
    };
    const size_t M = P.size();
    std::vector<Point2> p2 = {Point2(0, 0)}, q2 = {Point2(0, (Q[0] - P[0]).norm())};
    if (!((Q[0] - P[0]).norm() > SHEET_JOIN_TOL)) return fail("loops");
    for (size_t i = 0; i + 1 < M; ++i) {
        const Point2 pn = place(p2[i], (P[i + 1] - P[i]).norm(), q2[i], (P[i + 1] - Q[i]).norm(), q2[i], p2[i]);
        const Point2 qn = place(q2[i], (Q[i + 1] - Q[i]).norm(), pn, (Q[i + 1] - P[i + 1]).norm(), q2[i], pn);
        p2.push_back(pn), q2.push_back(qn);
    }
    auto edge = [](std::vector<Point2> pts, const char* label, std::vector<Seg>& outSegs) {
        std::vector<Point2> u;
        for (const auto& x : pts)
            if (u.empty() || (x - u.back()).norm() > 1e-9) u.push_back(x);
        if (u.size() < 2) return;
        bool straight = true;
        const Vec2 d = u.back() - u.front();
        for (const auto& x : u)
            straight = straight && std::abs(d.x() * (x - u.front()).y() - d.y() * (x - u.front()).x()) / std::max(d.norm(), 1e-300) <= SHEET_JOIN_TOL;
        Seg s;
        s.a = u.front(), s.b = u.back(), s.label = label;
        if (!straight && u.size() >= 3) s.kind = Seg::Kind::Spline, s.curve = spline::interpolate(u);
        outSegs.push_back(s);
    };
    auto line = [](const Point2& a, const Point2& b, const char* label, std::vector<Seg>& outSegs) {
        if ((b - a).norm() <= 1e-9) return;
        Seg s;
        s.a = a, s.b = b, s.label = label;
        outSegs.push_back(s);
    };
    Region region;
    edge(p2, "s0", region.outer);
    line(p2.back(), q2.back(), out.around ? "seam" : "e1", region.outer);
    edge(std::vector<Point2>(q2.rbegin(), q2.rend()), "s1", region.outer);
    line(q2.front(), p2.front(), out.around ? "seam" : "e0", region.outer);
    if (region.outer.size() < 3) return fail("loops");
    const Vec3 y = (Q[0] - P[0]).normalized(), z = NK[0];
    const Vec3 x = y.cross(z).normalized();
    Transform3 F = Transform3::Identity();
    F.linear().col(0) = x, F.linear().col(1) = y, F.linear().col(2) = x.cross(y).normalized();
    F.translation() = PA[0];
    Point3 ca = Point3::Zero(), cb = Point3::Zero();
    Vec3 dir = Vec3::Zero();
    for (size_t i = 0; i < M; ++i) ca += PA[i], cb += PB[i], dir += (PB[i] - PA[i]).normalized();
    ca /= double(M), cb /= double(M);
    Eigen::Matrix3d C = Eigen::Matrix3d::Zero();
    for (const auto& a : PA) C += (a - ca) * (a - ca).transpose();
    const Eigen::SelfAdjointEigenSolver<Eigen::Matrix3d> es(C);
    Vec3 N = es.eigenvalues()(1) > 1e-12 * std::max(es.eigenvalues()(2), 1e-300) ? Vec3(es.eigenvectors().col(0)) : Vec3(dir.normalized());
    if (N.dot(dir) < 0) N = -N;
    Model m;
    m.params = params;
    m.root = F;
    const Transform3 inv = F.inverse();
    Piece pc;
    pc.kind = Piece::Kind::Ruled;
    pc.parent = -1;
    pc.region = region;
    pc.faceA = "a", pc.faceB = "b";
    pc.ruled.ca = inv * ca, pc.ruled.cb = inv * cb;
    pc.ruled.normal = (inv.linear() * N).normalized(), pc.ruled.xRef = Vec3::UnitX();
    for (size_t i = 0; i < M; ++i)
        pc.ruled.pa.push_back(inv * PA[i]), pc.ruled.pb.push_back(inv * PB[i]), pc.ruled.nk.push_back(inv.linear() * NK[i]);
    pc.ruled.open = !out.around;
    m.pieces.push_back(std::move(pc));
    out.model = std::move(m);
    out.area = regionArea(region);
    return out;
}

std::vector<int> developOpenFaces(const kernel::Kernel& k, const kernel::Shape& S) {
    const kernel::CanonicalTopology topo = kernel::canonicalTopology(k, S);
    std::set<int> open;
    std::map<int, bool> torse;
    auto isTorse = [&](int f) {
        if (!torse.count(f)) torse[f] = isTorseFace(k, S, f);
        return torse[f];
    };
    for (const auto& L : topo.logicalEdges) {
        const int f1 = L.faces.first, f2 = L.faces.second;
        if (f1 < 0 || f2 < 0 || f1 == f2) continue;
        for (const auto& [pf, rf] : {std::pair{f1, f2}, std::pair{f2, f1}}) {
            const auto ps = kernel::geometry(k).faceSurface(S, pf), rs = kernel::geometry(k).faceSurface(S, rf);
            if (ps.kind != kernel::SurfaceInfo::Kind::Plane) continue;
            if (rs.kind == kernel::SurfaceInfo::Kind::Other && isTorse(rf)) {
                if (kernel::geometry(k).edgeCurve(S, int(&L - topo.logicalEdges.data())).kind != kernel::CurveInfo::Kind::Line) open.insert(pf);
                continue;
            }
            if (rs.kind != kernel::SurfaceInfo::Kind::Cylinder && rs.kind != kernel::SurfaceInfo::Kind::Cone) continue;
            if (std::abs(std::abs(ps.dir.normalized().dot(rs.dir.normalized())) - 1) <= 1e-9) open.insert(pf);
        }
    }
    return {open.begin(), open.end()};
}

Result<DevelopLayout> developSheets(const kernel::Kernel& k, const kernel::Shape& S, const std::vector<std::string>& bases,
                                    const DevelopParams& prm, const Cancel* cancel) {
    const double T = prm.thickness, K = prm.kFactor;
    if (!(T >= SHEET_MIN_THICKNESS)) return Error("SHEET_DEVELOP").with("detail", std::string("thickness"));
    DevelopLayout out;
    out.thickness = T;
    out.open = prm.open ? *prm.open : developOpenFaces(k, S);
    const std::set<int> open(out.open.begin(), out.open.end());
    const int faces = kernel::topology(k).counts(S).faces;
    const kernel::CanonicalTopology topo = kernel::canonicalTopology(k, S);
    for (int f = 0; f < faces; ++f) {
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        if (open.count(f)) continue;
        auto skip = [&](Error e) {
            if (!e.params.count("face")) e = e.with("face", double(f));
            out.warnings.push_back(std::move(e));
        };
        const std::string baseKey = f < int(bases.size()) && !bases[size_t(f)].empty() ? bases[size_t(f)] : "f" + std::to_string(f);
        auto rollPart = [&](const std::string& key, const kernel::DevelopMap& map, const Region& region) {
            DevelopPart part;
            part.face = f;
            part.key = key;
            part.roll = map.kind != MK::Plane;
            Params pp;
            pp.thickness = T, pp.kFactor = K, pp.radius = 0;
            part.model = developedModel(map, region, pp);
            part.area = regionArea(region);
            return part;
        };
        auto marksOf = [&](const kernel::DevelopMap& map, const Region& region, double psi0, double span) {
            std::vector<PatternMark> mk;
            std::vector<std::string> shared;
            for (size_t le = 0; le < topo.logicalEdges.size(); ++le) {
                const auto& L = topo.logicalEdges[le];
                const int other = L.faces.first == f ? L.faces.second : L.faces.second == f ? L.faces.first : -2;
                if (other >= 0 && other != f && !open.count(other)) shared.push_back("e" + std::to_string(le));
            }
            for (int qd = 0; qd < 4; ++qd) {
                double psi = std::fmod(qd * PI / 2 - psi0, 2 * PI);
                if (psi < -1e-9) psi += 2 * PI;
                if (psi > span - 1e-9) continue;
                Point2 o(0, 0);
                Vec2 dir(0, 1);
                if (map.kind == MK::Cylinder) {
                    o = Point2(map.radius * psi, 0);
                } else {
                    const double sa = std::sin(map.halfAngle), phi = psi * sa;
                    o = Point2(0, -map.radius / sa), dir = Vec2(std::sin(phi), std::cos(phi));
                }
                for (const auto& lab : shared)
                    if (auto at = onEdge(region, lab, o, dir)) mk.push_back(PatternMark{*at, lab, qd * 90});
            }
            return mk;
        };
        auto neutral = [&](const Vec3& n, const Point3& q) {
            const double s = kernel::geometry(k).faceNormalAt(S, f, q).dot(n) >= 0 ? 1.0 : -1.0;
            double lo = 0;
            switch (prm.side) {
                case DevelopSide::Outward: lo = s > 0 ? 0 : -T; break;
                case DevelopSide::Inward: lo = s > 0 ? -T : 0; break;
                case DevelopSide::Middle: lo = -T / 2; break;
            }
            return lo + K * T;
        };
        const Point3 q = kernel::geometry(k).closestPointOnFace(S, f, kernel::measure(k).faceCentroid(S, f));
        auto dv = kernel::develop(k).faceDevelopability(S, f);
        if (!dv && dv.error().code == "KERNEL_NOT_SUPPORTED" && dv.error().stringParam("name") &&
            *dv.error().stringParam("name") == "surfaceType") {
            const double lo = prm.side == DevelopSide::Outward ? 0 : prm.side == DevelopSide::Inward ? -T : -T / 2;
            Params pp;
            pp.thickness = T, pp.kFactor = K, pp.radius = 0;
            auto rf = developRuledFace(k, S, f, lo, pp, prm.seamAt, cancel);
            if (!rf) {
                skip(rf.error());
                continue;
            }
            DevelopPart part;
            part.face = f, part.key = baseKey, part.roll = true, part.ruled = true;
            part.model = std::move(rf->model);
            part.area = rf->area, part.maxStrain = rf->maxStrain;
            out.parts.push_back(std::move(part));
            continue;
        }
        if (!dv) {
            const kernel::SurfaceInfo si = kernel::geometry(k).faceSurface(S, f);
            std::optional<ElbowSpine> cone;
            if (prm.elbow && si.kind != kernel::SurfaceInfo::Kind::Torus)
                if (auto sp = conicalElbowSpine(k, S, f)) cone = *sp;
            if (!prm.elbow || (si.kind != kernel::SurfaceInfo::Kind::Torus && !cone)) {
                skip(Error("SHEET_DEVELOP_FACE").with("detail", std::string("surface")));
                continue;
            }
            const Vec3 ax = cone ? cone->axis : Vec3(si.dir.normalized());
            const Point3 C = cone ? cone->center : si.point;
            const double Rb = cone ? cone->rb : si.radius;
            Vec3 u = (q - C) - (q - C).dot(ax) * ax;
            u = u.norm() > 0 ? Vec3(u.normalized()) : Vec3(ax.unitOrthogonal());
            const Vec3 tube = cone && cone->theta == 0 ? u : Vec3((q - (C + Rb * u)).normalized());
            const double tn = neutral(tube, q);
            PatternOptions o;
            o.seam = prm.seamAllowance, o.gap = prm.gap, o.maxWidth = prm.maxWidth, o.marks = prm.marks;
            o.overlap = prm.elbow->overlap, o.seamAngle = prm.elbow->seamAngle, o.alternate = prm.elbow->alternate;
            auto e = cone ? conicalElbow(k, S, f, tn, prm.elbow->links, prm.elbow->tol, o)
                          : segmentedElbow(k, S, f, si.convex ? tn : -tn, prm.elbow->links, prm.elbow->tol, o);
            if (!e) {
                skip(e.error());
                continue;
            }
            std::vector<int> partOf(size_t(e->links), 0), partsOf(size_t(e->links), 0);
            for (int l : e->patternLink) ++partsOf[size_t(l)];
            for (size_t j = 0; j < e->patterns.size(); ++j) {
                const int l = e->patternLink[j];
                std::string key = baseKey + ".link" + std::to_string(l + 1);
                if (partsOf[size_t(l)] > 1) key += "#" + std::to_string(partOf[size_t(l)] + 1);
                DevelopPart part = rollPart(key, e->maps[j], e->patterns[j]);
                part.area = e->areas[j];
                part.link = l, part.links = e->links;
                part.part = partOf[size_t(l)]++, part.parts = partsOf[size_t(l)];
                part.marks = e->marks[j];
                out.parts.push_back(std::move(part));
            }
            continue;
        }
        const double tn = neutral(mapNormalAt(dv->map, q), q);
        std::optional<double> seam = prm.seam;
        if (dv->map.kind != MK::Plane && prm.seamAt) seam = angleAbout(dv->map, *prm.seamAt);
        if (dv->map.kind == MK::Plane) seam.reset();
        auto fd = developFace(k, S, f, tn, seam);
        if (!fd) {
            skip(fd.error());
            continue;
        }
        bool around = false;
        for (const auto& sg : fd->region.outer) around = around || sg.label == "seam";
        const bool split = prm.parts > 1 || prm.maxWidth > 0 || prm.seamAllowance > 0 || prm.gap > 0;
        if (!around || !split) {
            DevelopPart part = rollPart(baseKey, fd->map, fd->region);
            if (around && prm.marks) part.marks = marksOf(fd->map, fd->region, 0, 2 * PI);
            out.parts.push_back(std::move(part));
            continue;
        }
        const kernel::DevelopMap& nm = fd->map;
        double perPsi = nm.radius;
        if (nm.kind == MK::Cone) {
            const double sa = std::sin(nm.halfAngle), rho0 = nm.radius / sa;
            double rhoMax = 0;
            for (const auto& sg : fd->region.outer)
                for (const Point2& p : {sg.a, sg.b}) rhoMax = std::max(rhoMax, (p - Point2(0, -rho0)).norm());
            perPsi = rhoMax * sa;
        }
        const double W = 2 * PI * perPsi;
        int parts = std::max(1, prm.parts);
        if (prm.maxWidth > 0) parts = std::max(parts, int(std::ceil(W / prm.maxWidth - 1e-12)));
        const double psiS = seam.value_or(0);
        bool failed = false;
        for (int pi = 0; pi < parts && !failed; ++pi) {
            const double u0 = W * pi / parts, width = W / parts - prm.gap + prm.seamAllowance;
            if (!(width > SHEET_MIN_LENGTH)) {
                skip(Error("SHEET_DEVELOP_FACE").with("detail", std::string("gap")));
                failed = true;
                break;
            }
            auto pd = developFace(k, S, f, tn, psiS + u0 / perPsi, width / perPsi);
            if (!pd) {
                skip(pd.error());
                failed = true;
                break;
            }
            DevelopPart part = rollPart(parts > 1 ? baseKey + "#" + std::to_string(pi + 1) : baseKey, pd->map, pd->region);
            part.part = pi, part.parts = parts;
            if (prm.marks) part.marks = marksOf(pd->map, pd->region, u0 / perPsi, width / perPsi);
            out.parts.push_back(std::move(part));
        }
    }
    if (out.parts.empty()) return Error("SHEET_DEVELOP").with("detail", std::string("empty"));
    return out;
}

}
