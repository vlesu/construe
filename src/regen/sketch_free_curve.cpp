// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/sketch_free_curve.h"

#include "base_geom/spline.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace construe::regen {

namespace {

constexpr double kTwoPi = 2 * std::numbers::pi;
constexpr int kEllipseChords = 64;
constexpr int kNearestSamples = 256;
constexpr int kNewtonIter = 30;

class PlanarCurveEval : public kernel::GeometryEvaluator {
public:
    explicit PlanarCurveEval(const Plane& frame) : frame_(frame) { dim = 1; }

    bool eval(const double* prm, Point3& p, std::array<Vec3, 2>& d1, std::array<Vec3, 3>& d2) const override {
        Point2 c[3];
        planar(prm[0], c);
        p = frame_.toWorld(c[0]);
        d1 = {c[1].x() * frame_.x + c[1].y() * frame_.y, Vec3::Zero()};
        d2 = {c[2].x() * frame_.x + c[2].y() * frame_.y, Vec3::Zero(), Vec3::Zero()};
        return std::isfinite(p.x()) && std::isfinite(p.y()) && std::isfinite(p.z());
    }

    bool nearest(const Point3& q, double* prm) const override {
        const Point2 X = frame_.toLocal(q);
        double best = lo[0], bestD = std::numeric_limits<double>::infinity();
        for (int i = 0; i <= kNearestSamples; ++i) {
            const double t = lo[0] + (hi[0] - lo[0]) * i / kNearestSamples;
            Point2 c[3];
            planar(t, c);
            const double d = (c[0] - X).squaredNorm();
            if (d < bestD) bestD = d, best = t;
        }
        double t = best;
        for (int it = 0; it < kNewtonIter; ++it) {
            Point2 c[3];
            planar(t, c);
            const Point2 r = c[0] - X;
            const double g = r.dot(c[1]), h = c[1].squaredNorm() + r.dot(c[2]);
            if (!(std::abs(h) > 1e-300)) break;
            const double nt = std::clamp(t - g / h, lo[0], hi[0]);
            if (std::abs(nt - t) < 1e-14 * (1 + std::abs(t))) {
                t = nt;
                break;
            }
            t = nt;
        }
        prm[0] = t;
        return true;
    }

protected:
    virtual void planar(double t, Point2 out[3]) const = 0;
    Plane frame_;
};

class EllipseEval final : public PlanarCurveEval {
public:
    EllipseEval(const Plane& frame, const Point2& c, const sketch::SolvedState::EllipseShape& sh, double t0, double t1)
        : PlanarCurveEval(frame), c_(c), sh_(sh) {
        lo[0] = t0;
        hi[0] = t1;
    }

private:
    void planar(double t, Point2 out[3]) const override {
        const double cs = std::cos(sh_.angle), sn = std::sin(sh_.angle);
        auto rot = [&](double x, double y) { return Point2(x * cs - y * sn, x * sn + y * cs); };
        out[0] = c_ + rot(sh_.rx * std::cos(t), sh_.ry * std::sin(t));
        out[1] = rot(-sh_.rx * std::sin(t), sh_.ry * std::cos(t));
        out[2] = rot(-sh_.rx * std::cos(t), -sh_.ry * std::sin(t));
    }
    Point2 c_;
    sketch::SolvedState::EllipseShape sh_;
};

class SplineEval final : public PlanarCurveEval {
public:
    SplineEval(const Plane& frame, spline::Flat f) : PlanarCurveEval(frame), f_(std::move(f)) {
        lo[0] = f_.a;
        hi[0] = f_.b;
    }

private:
    void planar(double t, Point2 out[3]) const override { spline::derivs(f_, spline::wrap(f_, t), out); }
    spline::Flat f_;
};

class SpaceCurveEval final : public kernel::GeometryEvaluator {
public:
    explicit SpaceCurveEval(approx::Curve3 c) : c_(std::move(c)) {
        dim = 1;
        lo[0] = c_.t0();
        hi[0] = c_.t1();
    }

    bool eval(const double* prm, Point3& p, std::array<Vec3, 2>& d1, std::array<Vec3, 3>& d2) const override {
        const double t = prm[0], h = 1e-5 * std::max(1.0, hi[0] - lo[0]);
        p = approx::eval(c_, t);
        const Point3 a = approx::eval(c_, t - h), b = approx::eval(c_, t + h);
        d1 = {(b - a) / (2 * h), Vec3::Zero()};
        d2 = {(b - 2 * p + a) / (h * h), Vec3::Zero(), Vec3::Zero()};
        return std::isfinite(p.x()) && std::isfinite(p.y()) && std::isfinite(p.z());
    }

    bool nearest(const Point3& q, double* prm) const override {
        double best = lo[0], bestD = std::numeric_limits<double>::infinity();
        for (int i = 0; i <= kNearestSamples; ++i) {
            const double t = lo[0] + (hi[0] - lo[0]) * i / kNearestSamples;
            const double d = (approx::eval(c_, t) - q).squaredNorm();
            if (d < bestD) bestD = d, best = t;
        }
        double t = best;
        for (int it = 0; it < kNewtonIter; ++it) {
            Point3 p;
            std::array<Vec3, 2> d1;
            std::array<Vec3, 3> d2;
            eval(&t, p, d1, d2);
            const Vec3 r = p - q;
            const double g = r.dot(d1[0]), hh = d1[0].squaredNorm() + r.dot(d2[0]);
            if (!(std::abs(hh) > 1e-300)) break;
            const double nt = std::clamp(t - g / hh, lo[0], hi[0]);
            if (std::abs(nt - t) < 1e-14 * (1 + std::abs(t))) {
                t = nt;
                break;
            }
            t = nt;
        }
        prm[0] = t;
        return true;
    }

private:
    approx::Curve3 c_;
};

}

std::optional<SketchFreeCurve> spaceFreeCurve(const approx::Curve3& c) {
    if (c.P.empty() || c.U.empty() || !(c.t1() > c.t0())) return std::nullopt;
    SketchFreeCurve out;
    auto ev = std::make_shared<SpaceCurveEval>(c);
    const int chords = 32 * std::max<int>(1, int(c.P.size()) - 1);
    for (int i = 0; i <= chords; ++i) out.polyline.push_back(approx::eval(c, c.t0() + (c.t1() - c.t0()) * i / chords));
    out.eval = std::move(ev);
    return out;
}

std::optional<SketchFreeCurve> sketchFreeCurve(const sketch::Entity& e, const sketch::SolvedState& s, const Plane& frame,
                                               const sketch::SketchData* sd) {
    SketchFreeCurve out;
    std::shared_ptr<PlanarCurveEval> ev;
    int chords = 0;
    if (sketch::isEllipseType(e.type)) {
        const auto it = s.ellipses.find(e.id);
        const sketch::SolvedState::EllipseShape shape = it != s.ellipses.end() ? it->second : sketch::SolvedState::EllipseShape{e.rx, e.ry, e.angle};
        const auto* sh = &shape;
        const auto c = s.points.find(e.center);
        if (c == s.points.end() || !(shape.rx > 0) || !(shape.ry > 0)) return std::nullopt;
        double t0 = 0, t1 = kTwoPi;
        if (e.type == sketch::EntityType::EllipseArc) {
            const auto a = s.points.find(e.start), b = s.points.find(e.end);
            if (a == s.points.end() || b == s.points.end()) return std::nullopt;
            const double cs = std::cos(sh->angle), sn = std::sin(sh->angle);
            auto param = [&](const Point2& p) {
                const Point2 w = p - c->second;
                return std::atan2((-w.x() * sn + w.y() * cs) / sh->ry, (w.x() * cs + w.y() * sn) / sh->rx);
            };
            t0 = param(a->second);
            t1 = param(b->second);
            while (t1 <= t0) t1 += kTwoPi;
        }
        ev = std::make_shared<EllipseEval>(frame, c->second, shape, t0, t1);
        chords = std::max(4, int(std::ceil(kEllipseChords * (t1 - t0) / kTwoPi)));
    } else if (sketch::isSplineType(e.type)) {
        const spline::Curve cu = sketch::splineCurve(e, s, sd);
        if (!spline::validate(cu).empty()) return std::nullopt;
        auto sp = std::make_shared<SplineEval>(frame, spline::expand(cu));
        chords = 32 * std::max<int>(1, int(cu.knots.size()) - 1);
        ev = sp;
    } else {
        return std::nullopt;
    }
    for (int i = 0; i <= chords; ++i) {
        const double t = ev->lo[0] + (ev->hi[0] - ev->lo[0]) * i / chords;
        Point3 p;
        std::array<Vec3, 2> d1;
        std::array<Vec3, 3> d2;
        if (!ev->eval(&t, p, d1, d2)) return std::nullopt;
        out.polyline.push_back(p);
    }
    out.eval = std::move(ev);
    return out;
}

}
