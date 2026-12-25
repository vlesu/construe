// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/eval_common.h"
#include "regen/resolve_axis.h"

#include "base_geom/spline.h"
#include "base_geom/tolerance.h"
#include "kernel/algorithms.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "kernel/tolerances.h"
#include "sketch/sketch.h"
#include "sketch/sketch3d.h"
#include "regen/regen.h"

#include <algorithm>
#include <cmath>
#include <functional>

namespace construe::regen {

Plane csysPlane(const Plane& cs, const std::string& which) {
    Plane p;
    p.origin = cs.origin;
    if (which == "yz") p.x = cs.y, p.y = cs.normal, p.normal = cs.x;
    else if (which == "zx") p.x = cs.normal, p.y = cs.x, p.normal = cs.y;
    else p.x = cs.x, p.y = cs.y, p.normal = cs.normal;
    return p;
}

std::optional<Vec3> csysAxisDir(const Plane& cs, const std::string& which) {
    if (which == "x") return cs.x;
    if (which == "y") return cs.y;
    if (which == "z") return cs.normal;
    return std::nullopt;
}

namespace detail {

std::optional<Plane> csysRecord(Ctx& c, const PartState& in, const Json& r, const std::string& sub) {
    const std::string id = r["csys"].get<std::string>();
    auto it = in.csys.find(id);
    if (it == in.csys.end()) {
        c.error(Error("REGEN_INPUT_ERROR").with("id", id), sub + "/csys");
        return std::nullopt;
    }
    return it->second;
}

namespace {

Eigen::Matrix3d rotX(double a) {
    Eigen::Matrix3d m;
    m << 1, 0, 0, 0, std::cos(a), -std::sin(a), 0, std::sin(a), std::cos(a);
    return m;
}
Eigen::Matrix3d rotY(double a) {
    Eigen::Matrix3d m;
    m << std::cos(a), 0, std::sin(a), 0, 1, 0, -std::sin(a), 0, std::cos(a);
    return m;
}
Eigen::Matrix3d rotZ(double a) {
    Eigen::Matrix3d m;
    m << std::cos(a), -std::sin(a), 0, std::sin(a), std::cos(a), 0, 0, 0, 1;
    return m;
}

CurveFn planar(const Plane& fr, double s0, double s1, std::function<void(double, Point2&, Vec2&, Vec2&)> f) {
    CurveFn cf;
    cf.s0 = s0, cf.s1 = s1;
    cf.eval = [fr, f](double s, Point3& p, Vec3& d1, Vec3& d2) {
        Point2 q;
        Vec2 a, b;
        f(s, q, a, b);
        p = fr.toWorld(q);
        d1 = a.x() * fr.x + a.y() * fr.y;
        d2 = b.x() * fr.x + b.y() * fr.y;
        return true;
    };
    return cf;
}

CurveFn lineFn(const Plane& fr, const Point2& a, const Point2& b) {
    return planar(fr, 0, 1, [a, b](double s, Point2& p, Vec2& d1, Vec2& d2) {
        p = a + s * (b - a), d1 = b - a, d2 = Vec2::Zero();
    });
}

CurveFn ellipseFn(const Plane& fr, const Point2& c, double rx, double ry, double rot, double t0, double t1) {
    const double cr = std::cos(rot), sr = std::sin(rot);
    return planar(fr, t0, t1, [=](double t, Point2& p, Vec2& d1, Vec2& d2) {
        auto R = [&](double x, double y) { return Vec2(cr * x - sr * y, sr * x + cr * y); };
        p = c + R(rx * std::cos(t), ry * std::sin(t));
        d1 = R(-rx * std::sin(t), ry * std::cos(t));
        d2 = R(-rx * std::cos(t), -ry * std::sin(t));
    });
}

std::pair<double, double> arcAngles(const Point2& c, double rx, double ry, double rot, const Point2& a, const Point2& b) {
    auto param = [&](const Point2& q) {
        const Vec2 d = q - c;
        const double x = std::cos(rot) * d.x() + std::sin(rot) * d.y(), y = -std::sin(rot) * d.x() + std::cos(rot) * d.y();
        return std::atan2(y / ry, x / rx);
    };
    const double t0 = param(a);
    double t1 = param(b);
    while (t1 <= t0) t1 += 2 * PI;
    return {t0, t1};
}

std::optional<CurveFn> sketchCurveFn(Ctx& c, const PartState& in, const Json& r, const std::string& sub) {
    const std::string sk = r.value("sketch", std::string()), ent = r.value("entity", std::string());
    const doc::FeaturePtr sf = c.d.active().find(sk);
    auto it = in.sketches.find(sk);
    if (it != in.sketches.end() && it->second.space) {
        for (const auto& cv : it->second.space->curves) {
            if (cv.id != ent) continue;
            if (cv.type == sketch3d::EntityType::Spline) return paramCurveFn(cv.spline);
            CurveFn cf;
            if (cv.type == sketch3d::EntityType::Line) {
                const Point3 a = cv.a, b = cv.b;
                cf.eval = [a, b](double s, Point3& p, Vec3& d1, Vec3& d2) {
                    p = a + s * (b - a), d1 = b - a, d2 = Vec3::Zero();
                    return true;
                };
                return cf;
            }
            const Vec3 r0 = cv.a - cv.center, y = cv.normal.cross(r0);
            const Point3 ctr = cv.center;
            cf.s0 = 0, cf.s1 = cv.radius > 0 ? sketch3d::curveLength(cv) / cv.radius : 0;
            cf.eval = [ctr, r0, y](double t, Point3& p, Vec3& d1, Vec3& d2) {
                p = ctr + std::cos(t) * r0 + std::sin(t) * y;
                d1 = -std::sin(t) * r0 + std::cos(t) * y;
                d2 = -std::cos(t) * r0 - std::sin(t) * y;
                return true;
            };
            return cf;
        }
        c.error(Error("REGEN_INPUT_ERROR").with("id", ent), sub);
        return std::nullopt;
    }
    const sketch::Entity* e = sf && sf->sketchData() ? sf->sketchData()->findEntity(ent) : nullptr;
    if (it == in.sketches.end() || !e) {
        c.error(Error("REGEN_INPUT_ERROR").with("id", it == in.sketches.end() ? sk : ent), sub);
        return std::nullopt;
    }
    const SketchEntry& se = it->second;
    const sketch::SolvedState& S = se.result.state;
    auto pt = [&](const std::string& id) -> std::optional<Point2> {
        if (id == "origin") return Point2::Zero();
        if (auto p = S.points.find(id); p != S.points.end()) return p->second;
        return std::nullopt;
    };
    auto missing = [&]() -> std::optional<CurveFn> {
        c.error(Error("REGEN_INPUT_ERROR").with("id", ent), sub);
        return std::nullopt;
    };
    using T = sketch::EntityType;
    switch (e->type) {
        case T::Line: {
            const auto a = pt(e->p1), b = pt(e->p2);
            if (!a || !b) return missing();
            return lineFn(se.frame, *a, *b);
        }
        case T::Circle: {
            const auto ctr = pt(e->center);
            const auto rr = S.radii.find(ent);
            if (!ctr) return missing();
            const double rad = rr != S.radii.end() ? rr->second : e->r;
            return ellipseFn(se.frame, *ctr, rad, rad, 0, 0, 2 * PI);
        }
        case T::Arc: {
            const auto ctr = pt(e->center), a = pt(e->start), b = pt(e->end);
            if (!ctr || !a || !b) return missing();
            const double rad = (*a - *ctr).norm();
            const auto [t0, t1] = arcAngles(*ctr, rad, rad, 0, *a, *b);
            return ellipseFn(se.frame, *ctr, rad, rad, 0, t0, t1);
        }
        case T::Ellipse:
        case T::EllipseArc: {
            const auto ctr = pt(e->center);
            if (!ctr) return missing();
            sketch::SolvedState::EllipseShape sh{e->rx, e->ry, e->angle};
            if (auto es = S.ellipses.find(ent); es != S.ellipses.end()) sh = es->second;
            if (e->type == T::Ellipse) return ellipseFn(se.frame, *ctr, sh.rx, sh.ry, sh.angle, 0, 2 * PI);
            const auto a = pt(e->start), b = pt(e->end);
            if (!a || !b) return missing();
            const auto [t0, t1] = arcAngles(*ctr, sh.rx, sh.ry, sh.angle, *a, *b);
            return ellipseFn(se.frame, *ctr, sh.rx, sh.ry, sh.angle, t0, t1);
        }
        case T::Bezier:
        case T::BSpline: {
            for (const auto& p : e->poles)
                if (!pt(p)) return missing();
            const spline::Flat fl = spline::expand(sketch::splineCurve(*e, S, sf->sketchData()));
            return planar(se.frame, fl.a, fl.b, [fl](double t, Point2& p, Vec2& d1, Vec2& d2) {
                Point2 out[3];
                spline::derivs(fl, t, out);
                p = out[0], d1 = out[1], d2 = out[2];
            });
        }
        case T::Projected: {
            auto pj = se.projections.find(ent);
            if (pj == se.projections.end()) return missing();
            const sketch::Projection& g = pj->second;
            using K = sketch::Projection::Kind;
            if (g.kind == K::Line) return lineFn(se.frame, Point2(g.x1, g.y1), Point2(g.x2, g.y2));
            if (g.kind == K::Circle) return ellipseFn(se.frame, Point2(g.cx, g.cy), g.r, g.r, 0, 0, 2 * PI);
            if (g.kind == K::Arc) {
                const auto [t0, t1] = arcAngles(Point2(g.cx, g.cy), g.r, g.r, 0, Point2(g.sx, g.sy), Point2(g.ex, g.ey));
                return ellipseFn(se.frame, Point2(g.cx, g.cy), g.r, g.r, 0, t0, t1);
            }
            break;
        }
        default: break;
    }
    c.error(refGeometry("curve", "not a curve"), sub);
    return std::nullopt;
}

}

std::optional<CurveFn> curveFn(Ctx& c, const PartState& part, const Json& r, const std::string& sub) {
    const PartState& in = refStateOf(part, r);
    if (r.is_object() && r.contains("edge")) {
        auto e = resolveOne(c, in, r["edge"].get<std::string>(), naming::EntityKind::Edge, sub + "/edge");
        if (!e) return std::nullopt;
        const auto& ee = in.names.edges.at(e->index);
        auto ev = kernel::geometry(c.k).edgeEvaluator(in.bodies.at(ee.body).shape, ee.logical);
        if (!ev) {
            c.error(ev.error(), sub + "/edge");
            return std::nullopt;
        }
        std::shared_ptr<const kernel::GeometryEvaluator> g = *ev;
        CurveFn cf;
        cf.s0 = g->lo[0], cf.s1 = g->hi[0];
        cf.eval = [g](double s, Point3& p, Vec3& d1, Vec3& d2) {
            std::array<Vec3, 2> a;
            std::array<Vec3, 3> b;
            if (!g->eval(&s, p, a, b)) return false;
            d1 = a[0], d2 = b[0];
            return true;
        };
        return cf;
    }
    if (r.is_object() && r.contains("sketchCurve") && r["sketchCurve"].is_object())
        return sketchCurveFn(c, in, r["sketchCurve"], sub + "/sketchCurve");
    if (r.is_object() && r.contains("feature") && r["feature"].is_string())
        return paramCurveRef(c, in, r["feature"].get<std::string>(), sub + "/feature");
    c.error(refGeometry("curve", "not a curve"), sub);
    return std::nullopt;
}

double speed(const CurveFn& f, double s) {
    Point3 p;
    Vec3 a, b;
    return f.eval(s, p, a, b) ? a.norm() : 0.0;
}

double lengthTo(const CurveFn& f, double s) {
    static const double X[5] = {0.0, -0.5384693101056831, 0.5384693101056831, -0.9061798459386640, 0.9061798459386640};
    static const double W[5] = {0.5688888888888889, 0.4786286704993665, 0.4786286704993665, 0.2369268850561891, 0.2369268850561891};
    const double h = (f.s1 - f.s0) / REF_CURVE_GAUSS;
    double sum = 0;
    for (int i = 0; i < REF_CURVE_GAUSS; ++i) {
        const double a = f.s0 + i * h;
        if (a >= s) break;
        const double b = std::min(a + h, s), m = (a + b) / 2, r = (b - a) / 2;
        for (int k = 0; k < 5; ++k) sum += W[k] * r * speed(f, m + r * X[k]);
    }
    return sum;
}

bool evalCsys(Ctx& c, const PartState& in, PartState& st, const doc::Feature& f) {
    const Json& d = f.refGeom()->def();
    const std::string mode = d.value("mode", std::string());
    Plane cs;
    if (mode == "refs") {
        const auto o = refPoint(c, in, d["origin"], "/origin");
        const auto ux = resolveAxis(c, in, d["x"], "/x", AxisField{AXIS_ANY | AXIS_NORMAL, "x", {}});
        std::optional<RefAxis> uy;
        std::optional<Plane> xy;
        if (d.contains("y")) uy = resolveAxis(c, in, d["y"], "/y", AxisField{AXIS_ANY | AXIS_NORMAL, "y", {}});
        else xy = refPlane(c, in, d["xy"], "/xy");
        if (!o || !ux || (!uy && !xy)) return false;
        Vec3 X = ux->dir.normalized() * (d.value("reverseX", false) ? -1.0 : 1.0);
        const double sy = d.value("reverseY", false) ? -1.0 : 1.0;
        Vec3 Y, Z;
        if (uy) {
            const Vec3 v = uy->dir.normalized() * sy;
            const Vec3 w = v - v.dot(X) * X;
            if (w.norm() <= REF_PARALLEL_TOL) {
                c.error(refGeometry("y", "axes parallel"), "/y");
                return false;
            }
            Y = w.normalized();
            Z = X.cross(Y);
        } else {
            Z = xy->normal.normalized() * sy;
            const Vec3 w = X - X.dot(Z) * Z;
            if (w.norm() <= REF_PARALLEL_TOL) {
                c.error(refGeometry("x", "axis normal to plane"), "/x");
                return false;
            }
            X = w.normalized();
            Y = Z.cross(X);
        }
        cs.origin = *o, cs.x = X, cs.y = Y, cs.normal = Z;
    } else {
        Plane b;
        if (d.contains("base")) {
            const auto r = csysRecord(c, in, d["base"], "/base");
            if (!r) return false;
            b = *r;
        }
        double v[6] = {0, 0, 0, 0, 0, 0};
        const char* keys[6] = {"dx", "dy", "dz", "rx", "ry", "rz"};
        bool ok = true;
        for (int i = 0; i < 6; ++i) {
            if (!d.contains(keys[i])) continue;
            const auto q = c.field(d[keys[i]].get<std::string>(), i < 3 ? expr::LENGTH : expr::ANGLE, std::string("/") + keys[i]);
            if (!q) ok = false;
            else v[i] = *q;
        }
        if (!ok) return false;
        Eigen::Matrix3d MB;
        MB.col(0) = b.x, MB.col(1) = b.y, MB.col(2) = b.normal;
        const Eigen::Matrix3d M = MB * rotX(v[3]) * rotY(v[4]) * rotZ(v[5]);
        cs.origin = b.origin + MB * Vec3(v[0], v[1], v[2]);
        cs.x = M.col(0), cs.y = M.col(1), cs.normal = M.col(2);
    }
    st.csys[f.id()] = cs;
    return true;
}

bool evalNormalToCurve(Ctx& c, const PartState& in, PartState& st, const doc::Feature& f) {
    const Json& d = f.refGeom()->def();
    const auto cf = curveFn(c, in, d["curve"], "/curve");
    std::optional<double> frac;
    std::optional<Point3> target;
    if (d.contains("at")) {
        frac = c.field(d["at"].get<std::string>(), expr::DIMLESS, "/at");
        if (frac && (*frac < 0 || *frac > 1)) {
            c.badValue("at", *frac, "/at");
            return false;
        }
    } else {
        target = refPoint(c, in, d["point"], "/point");
    }
    if (!cf || (!frac && !target)) return false;
    const double span = cf->s1 - cf->s0;
    double s = cf->s0;
    if (frac) {
        const double total = lengthTo(*cf, cf->s1), goal = *frac * total;
        double lo = cf->s0, hi = cf->s1;
        if (*frac >= 1) s = hi;
        else if (*frac > 0) {
            while (hi - lo > 1e-12 * span) {
                const double m = (lo + hi) / 2;
                (lengthTo(*cf, m) < goal ? lo : hi) = m;
            }
            s = (lo + hi) / 2;
        }
    } else {
        auto dist = [&](double t) {
            Point3 p;
            Vec3 a, b;
            return cf->eval(t, p, a, b) ? (p - *target).norm() : 1e300;
        };
        const double h = span / REF_CURVE_SAMPLES;
        int best = 0;
        double bd = dist(cf->s0);
        for (int i = 1; i <= REF_CURVE_SAMPLES; ++i)
            if (const double di = dist(cf->s0 + i * h); di < bd) bd = di, best = i;
        double lo = cf->s0 + std::max(0, best - 1) * h, hi = cf->s0 + std::min(REF_CURVE_SAMPLES, best + 1) * h;
        const double g = (std::sqrt(5.0) - 1) / 2;
        while (hi - lo > 1e-12 * span) {
            const double m1 = hi - g * (hi - lo), m2 = lo + g * (hi - lo);
            (dist(m1) < dist(m2) ? hi : lo) = (dist(m1) < dist(m2) ? m2 : m1);
        }
        s = (lo + hi) / 2;
        if (dist(s) > REF_ON_CURVE_TOL) {
            c.error(refGeometry("point", "point not on curve"), "/point");
            return false;
        }
    }
    Point3 p;
    Vec3 d1, d2;
    if (!cf->eval(s, p, d1, d2) || d1.norm() <= 1e-12) {
        c.error(refGeometry("curve", "curve degenerate"), "/curve");
        return false;
    }
    const Vec3 T = d1.normalized();
    const Vec3 N = d2 - d2.dot(T) * T;
    Plane pl;
    pl.origin = p;
    pl.normal = d.value("flip", false) ? Vec3(-T) : T;
    pl.x = N.norm() > REF_PARALLEL_TOL * d1.squaredNorm() ? N.normalized() : kernel::seamDirection(T);
    pl.y = pl.normal.cross(pl.x);
    st.planes[f.id()] = pl;
    return true;
}

bool evalPoint(Ctx& c, const PartState& in, PartState& st, const doc::Feature& f) {
    const Json& d = f.refGeom()->def();
    const std::string mode = d.value("mode", std::string());
    std::optional<Point3> out;
    if (mode == "ref") {
        out = refPoint(c, refStateOf(in, d["point"]), d["point"], "/point");
    } else if (mode == "center") {
        const Json& of = d["of"];
        const PartState& src = refStateOf(in, of);
        if (of.contains("edge")) {
            auto e = resolveOne(c, src, of["edge"].get<std::string>(), naming::EntityKind::Edge, "/of/edge");
            if (!e) return false;
            const auto& ee = src.names.edges.at(e->index);
            const auto ci = kernel::geometry(c.k).edgeCurve(src.bodies.at(ee.body).shape, ee.logical);
            if (ci.kind != kernel::CurveInfo::Kind::Circle) {
                c.error(refGeometry("of", "no center"), "/of/edge");
                return false;
            }
            out = ci.center;
        } else if (of.contains("face")) {
            auto fr = resolveOne(c, src, of["face"].get<std::string>(), naming::EntityKind::Face, "/of/face");
            if (!fr) return false;
            const auto& fe = src.names.faces.at(fr->index);
            const auto si = kernel::geometry(c.k).faceSurface(src.bodies.at(fe.body).shape, fe.face);
            if (si.kind != kernel::SurfaceInfo::Kind::Sphere && si.kind != kernel::SurfaceInfo::Kind::Torus) {
                c.error(refGeometry("of", "no center"), "/of/face");
                return false;
            }
            out = si.point;
        } else {
            const Json& r = of["sketchCurve"];
            const std::string sk = r.value("sketch", std::string()), ent = r.value("entity", std::string());
            const doc::FeaturePtr sf = c.d.active().find(sk);
            const auto it = in.sketches.find(sk);
            const sketch::Entity* e = sf && sf->sketchData() ? sf->sketchData()->findEntity(ent) : nullptr;
            if (it == in.sketches.end() || !e) {
                c.error(Error("REGEN_INPUT_ERROR").with("id", it == in.sketches.end() ? sk : ent), "/of/sketchCurve");
                return false;
            }
            using T = sketch::EntityType;
            if (e->type != T::Circle && e->type != T::Arc && e->type != T::Ellipse && e->type != T::EllipseArc) {
                c.error(refGeometry("of", "no center"), "/of/sketchCurve");
                return false;
            }
            const auto& P = it->second.result.state.points;
            const auto pc = P.find(e->center);
            if (pc == P.end()) {
                c.error(Error("REGEN_INPUT_ERROR").with("id", ent), "/of/sketchCurve");
                return false;
            }
            out = it->second.frame.toWorld(pc->second);
        }
    } else if (mode == "onCurve") {
        const auto cf = curveFn(c, refStateOf(in, d["curve"]), d["curve"], "/curve");
        std::optional<double> frac, dist;
        if (d.contains("at")) {
            frac = c.field(d["at"].get<std::string>(), expr::DIMLESS, "/at");
            if (frac && (*frac < 0 || *frac > 1)) {
                c.badValue("at", *frac, "/at");
                return false;
            }
        } else {
            dist = c.field(d["distance"].get<std::string>(), expr::LENGTH, "/distance");
        }
        if (!cf || (!frac && !dist)) return false;
        const double total = lengthTo(*cf, cf->s1);
        if (total <= kernel::KERNEL_MIN_DIMENSION) {
            c.error(refGeometry("curve", "curve degenerate"), "/curve");
            return false;
        }
        if (dist) {
            if (*dist < 0 || *dist > total + LINEAR_TOL) {
                c.badValue("distance", *dist, "/distance");
                return false;
            }
            frac = std::min(1.0, *dist / total);
        }
        if (d.value("reverse", false)) frac = 1 - *frac;
        const double span = cf->s1 - cf->s0, goal = *frac * total;
        double s = cf->s0;
        if (*frac >= 1) {
            s = cf->s1;
        } else if (*frac > 0) {
            double lo = cf->s0, hi = cf->s1;
            while (hi - lo > 1e-12 * span) {
                const double m = (lo + hi) / 2;
                (lengthTo(*cf, m) < goal ? lo : hi) = m;
            }
            s = (lo + hi) / 2;
        }
        Point3 p;
        Vec3 d1, d2;
        if (!cf->eval(s, p, d1, d2)) {
            c.error(refGeometry("curve", "curve degenerate"), "/curve");
            return false;
        }
        out = p;
    } else if (mode == "intersection") {
        const auto ln = resolveAxis(c, refStateOf(in, d["line"]), d["line"], "/line", AxisField{AXIS_ANY, "line", {}});
        const auto pl = refPlane(c, refStateOf(in, d["plane"]), d["plane"], "/plane");
        if (!ln || !pl) return false;
        const Vec3 u = ln->dir.normalized(), n = pl->normal.normalized();
        if (std::abs(u.dot(n)) <= REF_PARALLEL_TOL) {
            c.error(refGeometry("line", "line parallel to plane"), "/line");
            return false;
        }
        out = ln->point + ((pl->origin - ln->point).dot(n) / u.dot(n)) * u;
    } else if (mode == "project") {
        const auto p = refPoint(c, refStateOf(in, d["point"]), d["point"], "/point");
        const PartState& fs = refStateOf(in, Json{{"face", d["face"]}});
        auto fr = resolveOne(c, fs, d["face"].get<std::string>(), naming::EntityKind::Face, "/face");
        if (!p || !fr) return false;
        const auto& fe = fs.names.faces.at(fr->index);
        out = kernel::geometry(c.k).closestPointOnFace(fs.bodies.at(fe.body).shape, fe.face, *p);
    } else {
        double v[3] = {0, 0, 0};
        const char* keys[3] = {"x", "y", "z"};
        bool ok = true;
        for (int i = 0; i < 3; ++i) {
            if (!d.contains(keys[i])) continue;
            const auto q = c.field(d[keys[i]].get<std::string>(), expr::LENGTH, std::string("/") + keys[i]);
            if (!q) ok = false;
            else v[i] = *q;
        }
        if (!ok) return false;
        Plane b;
        if (d.contains("base")) {
            const auto r = csysRecord(c, in, d["base"], "/base");
            if (!r) return false;
            b = *r;
        }
        out = b.origin + v[0] * b.x + v[1] * b.y + v[2] * b.normal;
    }
    if (!out) return false;
    st.points[f.id()] = *out;
    return true;
}

}
}
