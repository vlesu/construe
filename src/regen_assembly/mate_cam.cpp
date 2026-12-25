// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen_assembly/mate_detail.h"
#include "base_geom/spline.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_projection.h"
#include "kernel/queries.h"

#include <algorithm>
#include <cmath>

namespace construe::regen::mate_detail {

namespace {

constexpr double CAM_JOIN_TOL = 1e-6;
constexpr double CAM_SMOOTH_SIN = 1e-3;
constexpr int CAM_NEAREST_SAMPLES = 720;

struct Piece {
    kernel::Curve2 c;
    bool rev = false;
    double len = 0;
    spline::Flat flat;
    void at(double s, Point2& p, Point2& d1, Point2& d2) const {
        const double t = rev ? len - s : s;
        const double sg = rev ? -1.0 : 1.0;
        switch (c.kind) {
            case kernel::Curve2::Kind::Line: {
                const Point2 dir = (c.p2 - c.p1) / len;
                p = c.p1 + t * dir, d1 = sg * dir, d2 = Point2::Zero();
                return;
            }
            case kernel::Curve2::Kind::Arc:
            case kernel::Curve2::Kind::Circle: {
                const double r = c.radius;
                const double a0 = c.kind == kernel::Curve2::Kind::Circle ? 0.0 : std::atan2(c.start.y() - c.center.y(), c.start.x() - c.center.x());
                const double a = a0 + t / r;
                const Point2 radial(std::cos(a), std::sin(a)), tangential(-std::sin(a), std::cos(a));
                p = c.center + r * radial, d1 = sg * tangential, d2 = -radial / r;
                return;
            }
            default: {
                const double u = flat.a + (flat.b - flat.a) * t / len;
                Point2 out[3];
                spline::derivs(flat, u, out);
                const double k = (flat.b - flat.a) / len;
                p = out[0], d1 = sg * k * out[1], d2 = k * k * out[2];
                return;
            }
        }
    }
    Point2 startPoint() const {
        Point2 p, d1, d2;
        at(0, p, d1, d2);
        return p;
    }
    Point2 endPoint() const {
        Point2 p, d1, d2;
        at(len, p, d1, d2);
        return p;
    }
};

double lengthOf(const kernel::Curve2& c, const spline::Flat* f) {
    switch (c.kind) {
        case kernel::Curve2::Kind::Line: return (c.p2 - c.p1).norm();
        case kernel::Curve2::Kind::Circle: return 2 * PI * c.radius;
        case kernel::Curve2::Kind::Arc: {
            const double a0 = std::atan2(c.start.y() - c.center.y(), c.start.x() - c.center.x());
            double a1 = std::atan2(c.end.y() - c.center.y(), c.end.x() - c.center.x());
            while (a1 <= a0) a1 += 2 * PI;
            return c.radius * (a1 - a0);
        }
        case kernel::Curve2::Kind::Spline: {
            double L = 0;
            Point2 prev = spline::eval(*f, f->a);
            for (int i = 1; i <= 256; ++i) {
                const Point2 q = spline::eval(*f, f->a + (f->b - f->a) * i / 256);
                L += (q - prev).norm();
                prev = q;
            }
            return L;
        }
        default: return 0;
    }
}

class CamChain final : public kernel::GeometryEvaluator {
public:
    Plane plane;
    std::vector<Piece> pieces;
    std::vector<double> starts;
    double total = 0;

    bool eval(const double* prm, Point3& p, std::array<Vec3, 2>& d1, std::array<Vec3, 3>& d2) const override {
        double u = std::fmod(prm[0], total);
        if (u < 0) u += total;
        size_t i = size_t(std::upper_bound(starts.begin(), starts.end(), u) - starts.begin());
        i = i == 0 ? 0 : i - 1;
        Point2 q, t1, t2;
        pieces[i].at(std::min(u - starts[i], pieces[i].len), q, t1, t2);
        auto w = [&](const Point2& a) { return Vec3(a.x() * plane.x + a.y() * plane.y); };
        p = plane.origin + w(q) + prm[1] * plane.normal;
        d1 = {w(t1), plane.normal};
        d2 = {w(t2), Vec3::Zero(), Vec3::Zero()};
        return true;
    }
    bool nearest(const Point3& x, double* prm) const override {
        const Vec3 d = x - plane.origin;
        const Point2 q(d.dot(plane.x), d.dot(plane.y));
        double best = 1e300, bu = 0;
        for (int k = 0; k < CAM_NEAREST_SAMPLES; ++k) {
            const double u = total * k / CAM_NEAREST_SAMPLES;
            const double v = 0;
            double pr[2] = {u, v};
            Point3 p;
            std::array<Vec3, 2> a;
            std::array<Vec3, 3> b;
            eval(pr, p, a, b);
            const Vec3 r = p - plane.origin;
            const double dist = (Point2(r.dot(plane.x), r.dot(plane.y)) - q).squaredNorm();
            if (dist < best) best = dist, bu = u;
        }
        prm[0] = bu;
        prm[1] = d.dot(plane.normal);
        return true;
    }
};

}

std::optional<Prim> camChainPrim(const kernel::Kernel& k, const kernel::Shape& body, int face, std::optional<Error>& err, const std::string& ref) {
    auto bad = [&](const char* detail) -> std::optional<Prim> {
        err = Error("ASM_MATE_BAD_REF").with("ref", ref).with("detail", detail);
        return std::nullopt;
    };
    const auto si = kernel::geometry(k).faceSurface(body, face);
    using SK = kernel::SurfaceInfo::Kind;
    const Point3 c = kernel::measure(k).faceCentroid(body, face);
    Vec3 e;
    if (si.kind == SK::Cylinder) {
        e = si.dir.normalized();
    } else if (si.kind == SK::Plane || si.kind == SK::Cone || si.kind == SK::Sphere || si.kind == SK::Torus) {
        return bad("not a side face of an extrusion");
    } else {
        auto ev = kernel::geometry(k).faceEvaluator(body, face);
        if (!ev) return bad("not a side face of an extrusion");
        double prm[2];
        if (!(*ev)->nearest(c, prm)) return bad("not a side face of an extrusion");
        Point3 p;
        std::array<Vec3, 2> d1;
        std::array<Vec3, 3> d2;
        if (!(*ev)->eval(prm, p, d1, d2)) return bad("not a side face of an extrusion");
        const double tol = 1e-9;
        if (d2[2].norm() <= tol * std::max(1.0, d1[1].squaredNorm()) && d2[1].norm() <= tol * std::max(1.0, d1[0].norm() * d1[1].norm()))
            e = d1[1].normalized();
        else if (d2[0].norm() <= tol * std::max(1.0, d1[0].squaredNorm()) && d2[1].norm() <= tol * std::max(1.0, d1[0].norm() * d1[1].norm()))
            e = d1[0].normalized();
        else
            return bad("not a side face of an extrusion");
    }
    auto chain = std::make_shared<CamChain>();
    const auto [x, y] = orthoPair(e);
    chain->plane.origin = c, chain->plane.x = x, chain->plane.y = y, chain->plane.normal = e;
    auto sec = kernel::projection(k).planeSection(body, chain->plane, true);
    if (!sec || sec->empty()) return bad("no section");
    std::vector<Piece> all;
    for (const auto& cv : *sec) {
        Piece pc;
        pc.c = cv;
        if (cv.kind == kernel::Curve2::Kind::Spline) {
            if (!spline::validate(cv.spline).empty()) return bad("section curve");
            pc.flat = spline::expand(cv.spline);
        } else if (cv.kind != kernel::Curve2::Kind::Line && cv.kind != kernel::Curve2::Kind::Arc && cv.kind != kernel::Curve2::Kind::Circle) {
            return bad("section curve");
        }
        pc.len = lengthOf(cv, &pc.flat);
        if (pc.len > CAM_JOIN_TOL) all.push_back(pc);
    }
    std::vector<bool> used(all.size(), false);
    std::vector<std::vector<Piece>> loops;
    for (size_t i = 0; i < all.size(); ++i) {
        if (used[i]) continue;
        used[i] = true;
        std::vector<Piece> loop{all[i]};
        for (bool grown = true; grown && (loop.back().endPoint() - loop.front().startPoint()).norm() > CAM_JOIN_TOL;) {
            grown = false;
            for (size_t j = 0; j < all.size(); ++j) {
                if (used[j]) continue;
                Piece pc = all[j];
                if ((pc.startPoint() - loop.back().endPoint()).norm() > CAM_JOIN_TOL) {
                    pc.rev = true;
                    if ((pc.startPoint() - loop.back().endPoint()).norm() > CAM_JOIN_TOL) continue;
                }
                used[j] = true;
                loop.push_back(pc);
                grown = true;
                break;
            }
        }
        if ((loop.back().endPoint() - loop.front().startPoint()).norm() <= CAM_JOIN_TOL) loops.push_back(std::move(loop));
    }
    const Point2 origin = Point2::Zero();
    const std::vector<Piece>* best = nullptr;
    double bestD = 1e300;
    for (const auto& l : loops)
        for (const auto& pc : l)
            for (int k2 = 0; k2 <= 16; ++k2) {
                Point2 p, d1, d2;
                pc.at(pc.len * k2 / 16, p, d1, d2);
                if ((p - origin).norm() < bestD) bestD = (p - origin).norm(), best = &l;
            }
    if (!best) return bad("not closed");
    for (size_t i = 0; i < best->size(); ++i) {
        const Piece& a = (*best)[i];
        const Piece& b = (*best)[(i + 1) % best->size()];
        Point2 p, ta, tb, d2;
        a.at(a.len, p, ta, d2);
        b.at(0, p, tb, d2);
        const double sn = ta.x() * tb.y() - ta.y() * tb.x();
        if (std::abs(sn) > CAM_SMOOTH_SIN || ta.dot(tb) <= 0) return bad("not smooth");
    }
    chain->pieces = *best;
    for (const auto& pc : chain->pieces) {
        chain->starts.push_back(chain->total);
        chain->total += pc.len;
    }
    const BBox3 box = kernel::measure(k).bbox(body);
    double vlo = 1e300, vhi = -1e300;
    for (int i = 0; i < 8; ++i) {
        const double v = (Vec3(box.corner(static_cast<BBox3::CornerType>(i))) - c).dot(e);
        vlo = std::min(vlo, v), vhi = std::max(vhi, v);
    }
    chain->lo = {0.0, vlo};
    chain->hi = {chain->total, vhi};
    double prm[2];
    chain->nearest(c, prm);
    Point3 p;
    std::array<Vec3, 2> d1;
    std::array<Vec3, 3> d2;
    chain->eval(prm, p, d1, d2);
    const Vec3 n = kernel::geometry(k).faceNormalAt(body, face, c);
    chain->orient = d1[0].cross(d1[1]).dot(n) >= 0 ? 1.0 : -1.0;
    Prim out{Prim::Kind::Point, c, e, 0};
    out.surface = Prim::Surface::Freeform;
    out.freeform = std::make_shared<const MateFreeform>(MateFreeform{chain, Motion3{}});
    return out;
}

}
