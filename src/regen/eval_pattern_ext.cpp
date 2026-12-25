// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/eval_common.h"

#include "base_geom/geom2.h"
#include "base_geom/spline.h"
#include "kernel/algorithms.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_projection.h"
#include "sketch/loop_polyline.h"
#include "sketch/sketch.h"
#include "regen/regen.h"

#include <Eigen/Geometry>

#include <algorithm>
#include <cmath>

namespace construe::regen::detail {

namespace {

constexpr double PATTERN_FILL_CHORD = 1e-3;
constexpr double PATTERN_FILL_MAX_NODES = 1e6;

kernel::Motion rotationAbout(const Vec3& axis, double th, const Point3& from, const Point3& to) {
    const Eigen::Matrix3d R = Eigen::AngleAxisd(th, axis.normalized()).toRotationMatrix();
    kernel::Motion m;
    for (int r = 0; r < 3; ++r)
        for (int q = 0; q < 3; ++q) m.r[r * 3 + q] = R(r, q);
    m.t = to - R * from;
    return m;
}

double paramAt(const CurveFn& f, double goal) {
    double lo = f.s0, hi = f.s1;
    const double span = f.s1 - f.s0;
    while (hi - lo > 1e-12 * span) {
        const double m = (lo + hi) / 2;
        (lengthTo(f, m) < goal ? lo : hi) = m;
    }
    return (lo + hi) / 2;
}

double nearestParam(const CurveFn& f, const Point3& q) {
    auto dist = [&](double t) {
        Point3 p;
        Vec3 a, b;
        return f.eval(t, p, a, b) ? (p - q).norm() : 1e300;
    };
    const double span = f.s1 - f.s0, h = span / REF_CURVE_SAMPLES;
    int best = 0;
    double bd = dist(f.s0);
    for (int i = 1; i <= REF_CURVE_SAMPLES; ++i)
        if (const double di = dist(f.s0 + i * h); di < bd) bd = di, best = i;
    double lo = f.s0 + std::max(0, best - 1) * h, hi = f.s0 + std::min(REF_CURVE_SAMPLES, best + 1) * h;
    const double g = (std::sqrt(5.0) - 1) / 2;
    while (hi - lo > 1e-12 * span) {
        const double m1 = hi - g * (hi - lo), m2 = lo + g * (hi - lo);
        if (dist(m1) < dist(m2)) hi = m2;
        else lo = m1;
    }
    return (lo + hi) / 2;
}

std::optional<std::vector<PatternInstance>> curveInstances(Ctx& c, const PartState& in, const Point3& ref) {
    const Json& d = c.f.pattern()->def();
    const auto cf = curveFn(c, in, d["curve"], "/curve");
    const auto n = c.field(d["count"].get<std::string>(), expr::DIMLESS, "/count");
    std::optional<double> sp;
    if (d.contains("spacing")) {
        sp = c.field(d["spacing"].get<std::string>(), expr::LENGTH, "/spacing");
        if (sp && *sp <= 0) {
            c.badValue("spacing", *sp, "/spacing");
            return std::nullopt;
        }
        if (!sp) return std::nullopt;
    }
    if (!cf || !n) return std::nullopt;
    const double r = std::round(*n);
    if (std::abs(*n - r) > PATTERN_INT_TOL || r < 1 || r > PATTERN_MAX_INSTANCES) {
        c.badValue("count", *n, "/count");
        return std::nullopt;
    }
    const int count = int(r);
    const bool rev = d.value("reverse", false);
    const bool tangent = d.value("orient", std::string("keep")) == "tangent";
    Point3 a, b;
    Vec3 d1, d2;
    cf->eval(cf->s0, a, d1, d2);
    cf->eval(cf->s1, b, d1, d2);
    const bool closed = (b - a).norm() <= PATTERN_POINT_TOL * std::max(1.0, a.norm());
    const double L = lengthTo(*cf, cf->s1), lenTol = 1e-9 * std::max(1.0, L);
    const double sQ = nearestParam(*cf, ref), lQ = lengthTo(*cf, sQ);
    std::vector<PatternInstance> inst;
    if (count == 1) return inst;
    const double delta = sp ? *sp : closed ? L / count : (rev ? lQ : L - lQ) / (count - 1);
    if (delta <= lenTol) {
        c.error(Error("REGEN_REF_GEOMETRY").with("name", std::string("curve")).with("detail", std::string("source at curve end")), "/curve");
        return std::nullopt;
    }
    Point3 PQ;
    Vec3 TQ, NQ;
    if (!cf->eval(sQ, PQ, TQ, NQ) || TQ.norm() <= 1e-12) {
        c.error(Error("REGEN_REF_GEOMETRY").with("name", std::string("curve")).with("detail", std::string("curve degenerate")), "/curve");
        return std::nullopt;
    }
    const Vec3 tq = TQ.normalized();
    const Vec3 nq = NQ - NQ.dot(tq) * tq;
    const Vec3 flipAxis = nq.norm() > REF_PARALLEL_TOL * TQ.squaredNorm() ? Vec3(tq.cross(nq.normalized())) : kernel::seamDirection(tq);
    int beyond = 0;
    for (int k = 1; k < count; ++k) {
        double l = lQ + (rev ? -1.0 : 1.0) * k * delta;
        if (closed) {
            l = std::fmod(l, L);
            if (l < 0) l += L;
        } else if (l < -lenTol || l > L + lenTol) {
            ++beyond;
            continue;
        }
        l = std::clamp(l, 0.0, L);
        const double s = l <= 0 ? cf->s0 : l >= L ? cf->s1 : paramAt(*cf, l);
        Point3 P;
        Vec3 T, N;
        if (!cf->eval(s, P, T, N)) continue;
        PatternInstance x;
        x.label = std::to_string(k);
        if (tangent && T.norm() > 1e-12) {
            const Vec3 t = T.normalized();
            const Vec3 ax = tq.cross(t);
            const double sn = ax.norm(), cs = tq.dot(t);
            if (sn <= REF_PARALLEL_TOL && cs > 0) x.m.t = P - PQ;
            else if (sn <= REF_PARALLEL_TOL) x.m = rotationAbout(flipAxis, PI, PQ, P);
            else x.m = rotationAbout(ax, std::atan2(sn, cs), PQ, P);
        } else {
            x.m.t = P - PQ;
        }
        inst.push_back(x);
    }
    if (beyond > 0) c.warning(Error("REGEN_PATTERN_BEYOND_CURVE").with("actual", double(beyond)), "/count");
    return inst;
}

struct FillBoundary {
    Plane frame;
    std::vector<std::pair<Point2, Point2>> segs;
};

void addPolyline(FillBoundary& b, const std::vector<Point2>& pts, bool close) {
    for (size_t i = 0; i + 1 < pts.size(); ++i) b.segs.push_back({pts[i], pts[i + 1]});
    if (close && pts.size() > 2) b.segs.push_back({pts.back(), pts.front()});
}

std::vector<Point2> curve2Polyline(const kernel::Curve2& g) {
    using K = kernel::Curve2::Kind;
    std::vector<Point2> out;
    auto arc = [&](const Point2& ctr, double r, double t0, double sweep) {
        const double th = PATTERN_FILL_CHORD < r ? 2 * std::acos(1 - PATTERN_FILL_CHORD / r) : PI / 8;
        const int n = std::clamp(int(std::ceil(sweep / std::max(th, 1e-6))), 4, 4096);
        for (int i = 0; i <= n; ++i) out.push_back(ctr + r * Point2(std::cos(t0 + sweep * i / n), std::sin(t0 + sweep * i / n)));
    };
    switch (g.kind) {
        case K::Line: out = {g.p1, g.p2}; break;
        case K::Circle: arc(g.center, g.radius, 0, 2 * PI); break;
        case K::Arc: {
            const double t0 = std::atan2(g.start.y() - g.center.y(), g.start.x() - g.center.x());
            double t1 = std::atan2(g.end.y() - g.center.y(), g.end.x() - g.center.x());
            while (t1 <= t0) t1 += 2 * PI;
            arc(g.center, g.radius, t0, t1 - t0);
            break;
        }
        case K::Spline: {
            const spline::Flat f = spline::expand(g.spline);
            for (double t : spline::flattenParams(f, PATTERN_FILL_CHORD)) out.push_back(spline::eval(f, t));
            break;
        }
        default: break;
    }
    return out;
}

std::optional<FillBoundary> fillBoundary(Ctx& c, const PartState& in, const Json& bj) {
    FillBoundary b;
    if (bj.contains("sketch")) {
        const std::string sk = bj["sketch"];
        auto it = in.sketches.find(sk);
        if (it == in.sketches.end()) {
            c.error(Error("REGEN_INPUT_ERROR").with("id", sk), "/boundary/sketch");
            return std::nullopt;
        }
        b.frame = it->second.frame;
        const auto& regs = it->second.result.profiles.regions;
        std::vector<const sketch::Region*> use;
        if (bj.contains("region")) {
            const std::string rid = bj["region"];
            bool geometric = false;
            const auto* r = findRegion(it->second.result.profiles, sk, rid, &geometric);
            if (geometric) c.warning(Error("NAMING_REF_GEOMETRIC").with("name", rid));
            if (!r) {
                c.error(Error("REGEN_PROFILE_MISSING").with("id", sk).with("name", rid), "/boundary/region");
                return std::nullopt;
            }
            use.push_back(r);
        } else {
            for (const auto& r : regs)
                if (r.depth % 2 == 0) use.push_back(&r);
        }
        for (const auto* r : use) {
            addPolyline(b, sketch::loopPolyline(r->outer, PATTERN_FILL_CHORD), true);
            for (const auto& h : r->holes) addPolyline(b, sketch::loopPolyline(h, PATTERN_FILL_CHORD), true);
        }
        return b;
    }
    const std::string name = bj["face"];
    const auto fr = resolveOne(c, in, name, naming::EntityKind::Face, "/boundary/face");
    if (!fr) return std::nullopt;
    const auto& fe = in.names.faces.at(fr->index);
    const kernel::Shape& sh = in.bodies.at(fe.body).shape;
    const auto si = kernel::geometry(c.k).faceSurface(sh, fe.face);
    if (si.kind != kernel::SurfaceInfo::Kind::Plane) {
        c.error(Error("REGEN_FACE_NOT_PLANAR").with("name", name), "/boundary/face");
        return std::nullopt;
    }
    b.frame = sketch::faceFrame(si.point, si.dir);
    for (const auto& ee : in.names.edges) {
        if (ee.f1 != fr->index && ee.f2 != fr->index) continue;
        auto g = kernel::projection(c.k).projectEdge(sh, ee.logical, b.frame);
        if (!g) {
            c.kernelError(g.error());
            return std::nullopt;
        }
        addPolyline(b, curve2Polyline(*g), false);
    }
    return b;
}

bool inside(const FillBoundary& b, const Point2& p, double minDist) {
    bool in = false;
    double dmin = 1e300;
    for (const auto& [a, q] : b.segs) {
        if ((a.y() > p.y()) != (q.y() > p.y())) {
            const double x = a.x() + (p.y() - a.y()) * (q.x() - a.x()) / (q.y() - a.y());
            if (x > p.x()) in = !in;
        }
        dmin = std::min(dmin, geom2::distToSegment(p, a, q));
    }
    return in && dmin >= minDist;
}

std::optional<std::vector<PatternInstance>> fillInstances(Ctx& c, const PartState& in, const Point3& ref) {
    const Json& d = c.f.pattern()->def();
    const auto bnd = fillBoundary(c, in, d["boundary"]);
    const auto p = c.field(d["spacing"].get<std::string>(), expr::LENGTH, "/spacing");
    std::optional<double> m = 0.0;
    if (d.contains("margin")) m = c.field(d["margin"].get<std::string>(), expr::LENGTH, "/margin");
    if (p && *p <= 0) {
        c.badValue("spacing", *p, "/spacing");
        return std::nullopt;
    }
    if (m && *m < 0) {
        c.badValue("margin", *m, "/margin");
        return std::nullopt;
    }
    if (!bnd || !p || !m) return std::nullopt;
    const Vec3 X = bnd->frame.x.normalized(), Y = bnd->frame.y.normalized();
    const Vec3 rq = ref - bnd->frame.origin;
    const double uQ = rq.dot(X), vQ = rq.dot(Y);
    std::vector<PatternInstance> inst;
    if (bnd->segs.empty()) return inst;
    Point2 lo = bnd->segs[0].first, hi = lo;
    for (const auto& [a, q] : bnd->segs) lo = lo.cwiseMin(a).cwiseMin(q), hi = hi.cwiseMax(a).cwiseMax(q);
    const std::string grid = d.value("grid", std::string("square"));
    const double minDist = std::max(*m, 1e-9);
    auto tooMany = [&] {
        c.badValue("spacing", *p, "/spacing");
        return std::nullopt;
    };
    auto take = [&](double u, double v, std::string label) {
        if (!inside(*bnd, Point2(u, v), minDist)) return true;
        if (inst.size() >= size_t(PATTERN_MAX_INSTANCES)) return false;
        PatternInstance x;
        x.m.t = (u - uQ) * X + (v - vQ) * Y;
        x.label = std::move(label);
        inst.push_back(std::move(x));
        return true;
    };
    if (grid == "circular") {
        const double R = std::max({(lo - Point2(uQ, vQ)).norm(), (hi - Point2(uQ, vQ)).norm(), (Point2(lo.x(), hi.y()) - Point2(uQ, vQ)).norm(),
                                   (Point2(hi.x(), lo.y()) - Point2(uQ, vQ)).norm()});
        const int K = int(std::floor(R / *p));
        if (double(K) * K * 7 > PATTERN_FILL_MAX_NODES) return tooMany();
        for (int k = 1; k <= K; ++k) {
            const int nk = std::max(1, int(std::lround(2 * PI * k)));
            for (int q = 0; q < nk; ++q) {
                const double a = 2 * PI * q / nk;
                if (!take(uQ + k * *p * std::cos(a), vQ + k * *p * std::sin(a), std::to_string(k) + "_" + std::to_string(q))) return tooMany();
            }
        }
        return inst;
    }
    const bool stag = grid == "staggered";
    const double dv = stag ? *p * std::sqrt(3.0) / 2 : *p;
    const long j0 = long(std::floor((lo.y() - vQ) / dv)), j1 = long(std::ceil((hi.y() - vQ) / dv));
    const long i0 = long(std::floor((lo.x() - uQ) / *p)) - 1, i1 = long(std::ceil((hi.x() - uQ) / *p)) + 1;
    if (double(j1 - j0 + 1) * double(i1 - i0 + 1) > PATTERN_FILL_MAX_NODES) return tooMany();
    for (long j = j0; j <= j1; ++j) {
        const double shift = stag ? 0.5 * double(((j % 2) + 2) % 2) : 0.0;
        for (long i = i0; i <= i1; ++i) {
            if (i == 0 && j == 0) continue;
            if (!take(uQ + (double(i) + shift) * *p, vQ + double(j) * dv, std::to_string(i) + "_" + std::to_string(j))) return tooMany();
        }
    }
    return inst;
}

}

std::optional<std::vector<PatternInstance>> curveFillInstances(Ctx& c, const PartState& in, const Point3& ref) {
    const std::string mode = c.f.pattern()->def().value("mode", std::string());
    return mode == "curve" ? curveInstances(c, in, ref) : fillInstances(c, in, ref);
}

}
