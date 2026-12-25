// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/eval_common.h"
#include "base_geom/tolerance.h"
#include "sheet/bodies.h"
#include "sheet/features.h"
#include "sheet/layouts.h"
#include "sheet/model.h"
#include "sheet/sheet_fwd.h"
#include "kernel/algorithms.h"
#include "kernel/kernel_boolean.h"
#include "kernel/kernel_mass.h"
#include "kernel/kernel_build.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_measure.h"
#include "kernel/tolerances.h"
#include "regen/regen.h"

#include <Eigen/QR>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <tuple>

namespace construe::regen {

constexpr double PATTERN_DRESS_TOL = 1e-5;

using namespace detail;

namespace {

struct WallEdge {
    kernel::EdgeRef ref;
};

std::optional<std::pair<double, Vec3>> wallFoot(const kernel::Kernel& k, const kernel::Shape& s, int face, const Point3& q) {
    const Point3 c = kernel::geometry(k).closestPointOnFace(s, face, q);
    const double t = (q - c).norm();
    if (t < kernel::KERNEL_MIN_DIMENSION) return std::nullopt;
    const Vec3 n = kernel::geometry(k).faceNormalAt(s, face, c).normalized();
    if (((q - c) + t * n).norm() > REGEN_WALL_TOL * std::max(1.0, t)) return std::nullopt;
    return std::make_pair(t, n);
}

struct Wall {
    std::vector<WallEdge> pairs;
    std::map<int, std::string> innerEdgeOf;
    std::vector<std::string> notKept;
};

constexpr double VARIABLE_AT_TOL = 1e-9;
constexpr double ROUND_JACOBIAN_STEP = 1e-7;
constexpr double ROUND_SOLVE_TOL = 1e-9;

std::optional<std::pair<double, double>> innerChamfer(const Vec3& nA, const Vec3& nB, double t, double a, double b, double angle) {
    Vec3 e = nA.cross(nB);
    if (e.norm() < CORNER_TANGENT_SIN_TOL) return std::nullopt;
    e.normalize();
    Vec3 uA = e.cross(nA), uB = e.cross(nB);
    if (uA.dot(nB) > 0) uA = -uA;
    if (uB.dot(nA) > 0) uB = -uB;
    const Vec3 pA = a * uA;
    Vec3 dir = angle > 0 ? Vec3(-std::cos(angle) * uA - std::sin(angle) * nA) : Vec3(b * uB - pA);
    if (dir.norm() < kernel::KERNEL_MIN_DIMENSION) return std::nullopt;
    Vec3 m = e.cross(dir).normalized();
    if (m.dot(pA) < 0) m = -m;
    const Vec3 corner = (-t / (1 + nA.dot(nB))) * (nA + nB);
    const double c = m.dot(pA) + t - m.dot(corner), da = uA.dot(m), db = uB.dot(m);
    if (std::abs(da) < CORNER_TANGENT_SIN_TOL || std::abs(db) < CORNER_TANGENT_SIN_TOL) return std::nullopt;
    return std::make_pair(c / da, c / db);
}

Wall wallEdges(const kernel::Kernel& k, const naming::NameTable& names, int bi, const kernel::Shape& shape,
               const std::vector<kernel::EdgeRef>& refs, double size, bool isFillet) {
    Wall w;
    std::map<int, std::string> outerBase;
    for (size_t i = 0; i < names.faces.size(); ++i)
        if (names.faces[i].body == bi)
            if (auto o = naming::outerBaseOfInner(names.faces[i].base)) outerBase[static_cast<int>(i)] = *o;
    if (outerBase.empty()) return w;
    struct Partner {
        const naming::EdgeEntry* outer = nullptr;
        double t = 0, cosPhi = 0;
        Vec3 nA = Vec3::Zero(), nB = Vec3::Zero();
        bool sameOrder = true;
    };
    std::map<int, Partner> partner;
    for (const auto& ie : names.edges) {
        if (ie.body != bi || ie.kernelEdges.empty() || !outerBase.count(ie.f1) || !outerBase.count(ie.f2)) continue;
        const std::string& oa = outerBase.at(ie.f1);
        const std::string& ob = outerBase.at(ie.f2);
        const Point3 q = kernel::measure(k).edgeMidpoint(shape, ie.kernelEdges[ie.kernelEdges.size() / 2]);
        Partner best;
        for (const auto& oe : names.edges) {
            if (oe.body != bi) continue;
            const auto& A = names.faces.at(oe.f1);
            const auto& B = names.faces.at(oe.f2);
            if (!((A.base == oa && B.base == ob) || (A.base == ob && B.base == oa))) continue;
            const auto fa = wallFoot(k, shape, A.face, q), fb = wallFoot(k, shape, B.face, q);
            if (!fa || !fb || std::abs(fa->first - fb->first) > REGEN_WALL_TOL * std::max(1.0, fa->first)) continue;
            const double t = (fa->first + fb->first) / 2;
            if (!best.outer || t < best.t)
                best = {&oe, t, std::clamp(fa->second.dot(fb->second), -1.0, 1.0), fa->second, fb->second, A.base == oa};
        }
        if (best.outer) {
            partner[ie.logical] = best;
            w.innerEdgeOf[ie.logical] = best.outer->full;
        }
    }
    std::optional<kernel::CanonicalTopology> topo;
    std::set<int> taken;
    for (const auto& r : refs) taken.insert(r.edge);
    for (const auto& r : refs) {
        int bestInner = -1;
        for (const auto& [ie, p] : partner)
            if (p.outer->logical == r.edge && !taken.count(ie) && (bestInner < 0 || p.t < partner.at(bestInner).t)) bestInner = ie;
        if (bestInner < 0) continue;
        taken.insert(bestInner);
        const Partner& p = partner.at(bestInner);
        const double d = r.size > 0 ? r.size : size;
        kernel::EdgeRef pair{bestInner, r.label, 0};
        if (isFillet && !r.radii.empty()) {
            if (!topo) topo = kernel::canonicalTopology(k, shape);
            const auto& li = topo->logicalEdges.at(size_t(bestInner));
            const auto& lo = topo->logicalEdges.at(size_t(r.edge));
            if (li.ends.size() != 2 || lo.ends.size() != 2) {
                w.notKept.push_back(r.label);
                continue;
            }
            const Point3 so = kernel::measure(k).vertexPoint(shape, lo.ends[0]), si = kernel::measure(k).vertexPoint(shape, li.ends[0]);
            const Vec3 vo = kernel::measure(k).vertexPoint(shape, lo.ends[1]) - so, vi = kernel::measure(k).vertexPoint(shape, li.ends[1]) - si;
            if (vo.norm() < kernel::KERNEL_MIN_DIMENSION || vi.norm() < kernel::KERNEL_MIN_DIMENSION) {
                w.notKept.push_back(r.label);
                continue;
            }
            auto toInner = [&](double tau) { return (so + tau * vo - si).dot(vi) / vi.squaredNorm(); };
            auto toOuter = [&](double tau) { return std::clamp((si + tau * vi - so).dot(vo) / vo.squaredNorm(), 0.0, 1.0); };
            auto lawAt = [&](double tau) {
                const auto& pts = r.radii;
                for (size_t i = 1; i < pts.size(); ++i)
                    if (tau <= pts[i].first) {
                        const double span = pts[i].first - pts[i - 1].first;
                        const double u = span > 0 ? (tau - pts[i - 1].first) / span : 0;
                        return pts[i - 1].second + u * (pts[i].second - pts[i - 1].second);
                    }
                return pts.back().second;
            };
            pair.radii.push_back({0.0, lawAt(toOuter(0)) - p.t});
            for (const auto& [tau, rad] : r.radii) {
                const double ti = toInner(tau);
                if (ti > VARIABLE_AT_TOL && ti < 1 - VARIABLE_AT_TOL) pair.radii.push_back({ti, rad - p.t});
            }
            pair.radii.push_back({1.0, lawAt(toOuter(1)) - p.t});
            std::sort(pair.radii.begin(), pair.radii.end());
            pair.radii.erase(std::unique(pair.radii.begin(), pair.radii.end(),
                                         [](const auto& a, const auto& b) { return b.first - a.first < VARIABLE_AT_TOL; }),
                             pair.radii.end());
            pair.linear = r.linear;
            int sharp = 0;
            for (const auto& pt : pair.radii) sharp += pt.second < kernel::KERNEL_MIN_DIMENSION;
            if (sharp == int(pair.radii.size())) continue;
            if (sharp > 0) {
                w.notKept.push_back(r.label);
                continue;
            }
            pair.size = pair.radii.front().second;
        } else if (isFillet) {
            pair.size = d - p.t;
        } else if (r.size2 > 0 || r.angle > 0) {
            const bool refIsF1 = !r.flip;
            const auto dist = innerChamfer(refIsF1 ? p.nA : p.nB, refIsF1 ? p.nB : p.nA, p.t, d, r.size2, r.angle);
            if (!dist) continue;
            pair.flip = refIsF1 != p.sameOrder;
            pair.size = dist->first;
            if (r.size2 > 0) pair.size2 = dist->second;
            pair.angle = r.angle;
            if (r.size2 > 0 && pair.size2 < kernel::KERNEL_MIN_DIMENSION && pair.size >= kernel::KERNEL_MIN_DIMENSION) {
                w.notKept.push_back(r.label);
                continue;
            }
        } else {
            const double half = std::acos(p.cosPhi) / 2;
            if (std::sin(half) < CORNER_TANGENT_SIN_TOL) continue;
            pair.size = d + (p.t - p.t / std::cos(half)) / std::sin(half);
        }
        if (pair.size < kernel::KERNEL_MIN_DIMENSION) {
            if (r.size2 > 0 && pair.size2 >= kernel::KERNEL_MIN_DIMENSION) w.notKept.push_back(r.label);
            continue;
        }
        w.pairs.push_back({pair});
    }
    return w;
}

constexpr double FILLET_FACES_ANGLE_TOL = 1e-6;
constexpr double FILLET_FACES_PLANE_TOL = 1e-6;

struct FaceSide {
    std::vector<int> faces;
    std::vector<std::string> names;
    bool planar = false;
    Point3 point = Point3::Zero(), centroid = Point3::Zero();
    Vec3 normal = Vec3::UnitZ();
    std::vector<Point3> vertices;
};

FaceSide faceSide(const kernel::Kernel& k, const PartState& in, const ResolvedRefs& refs) {
    FaceSide s;
    for (const auto& r : refs.refs) {
        s.names.push_back(r.name);
        for (const auto& e : r.entities)
            if (std::find(s.faces.begin(), s.faces.end(), e.index) == s.faces.end()) s.faces.push_back(e.index);
    }
    if (s.faces.empty()) return s;
    s.planar = true;
    double area = 0;
    for (int fi : s.faces) {
        const auto& fe = in.names.faces.at(size_t(fi));
        const kernel::Shape& sh = in.bodies.at(size_t(fe.body)).shape;
        const kernel::SurfaceInfo si = kernel::geometry(k).faceSurface(sh, fe.face);
        const Point3 c = kernel::measure(k).faceCentroid(sh, fe.face);
        const Vec3 n = kernel::geometry(k).faceNormalAt(sh, fe.face, c).normalized();
        if (fi == s.faces.front()) s.point = c, s.normal = n;
        if (si.kind != kernel::SurfaceInfo::Kind::Plane || n.cross(s.normal).norm() > FILLET_FACES_ANGLE_TOL ||
            std::abs((c - s.point).dot(s.normal)) > FILLET_FACES_PLANE_TOL)
            s.planar = false;
        const double a = kernel::measure(k).faceArea(sh, fe.face);
        s.centroid += a * c, area += a;
    }
    if (area > 0) s.centroid /= area;
    for (const auto& v : in.names.vertices)
        for (int fi : v.faces)
            if (std::find(s.faces.begin(), s.faces.end(), fi) != s.faces.end()) {
                s.vertices.push_back(kernel::measure(k).vertexPoint(in.bodies.at(size_t(v.body)).shape, v.vertex));
                break;
            }
    return s;
}

std::optional<kernel::Axis> toMeridian(const kernel::Kernel& k, const PartState& in, const std::vector<FaceSide*>& sides) {
    std::optional<kernel::Axis> ax;
    auto onAxis = [&](const Point3& p, const Vec3& d) {
        const Vec3 w = p - ax->origin;
        return d.cross(ax->direction).norm() <= FILLET_FACES_ANGLE_TOL && (w - w.dot(ax->direction) * ax->direction).norm() <= FILLET_FACES_PLANE_TOL;
    };
    struct Surf {
        kernel::SurfaceInfo si;
        const kernel::Shape* shape;
        int face;
    };
    std::vector<std::vector<Surf>> surfs(sides.size());
    for (size_t i = 0; i < sides.size(); ++i)
        for (int fi : sides[i]->faces) {
            const auto& fe = in.names.faces.at(size_t(fi));
            const kernel::Shape& sh = in.bodies.at(size_t(fe.body)).shape;
            surfs[i].push_back({kernel::geometry(k).faceSurface(sh, fe.face), &sh, fe.face});
            const auto& si = surfs[i].back().si;
            using K = kernel::SurfaceInfo::Kind;
            if ((si.kind == K::Cylinder || si.kind == K::Cone) && !ax) ax = kernel::Axis{si.point, si.dir.normalized()};
        }
    if (!ax) return std::nullopt;
    for (size_t i = 0; i < sides.size(); ++i) {
        const auto& f0 = surfs[i].front().si;
        for (const auto& s : surfs[i]) {
            using K = kernel::SurfaceInfo::Kind;
            const auto& si = s.si;
            if (si.kind != f0.kind) return std::nullopt;
            if (si.kind == K::Plane) {
                if (si.dir.normalized().cross(ax->direction).norm() > FILLET_FACES_ANGLE_TOL) return std::nullopt;
            } else if (si.kind == K::Cylinder) {
                if (!onAxis(si.point, si.dir.normalized()) || std::abs(si.radius - f0.radius) > FILLET_FACES_PLANE_TOL) return std::nullopt;
            } else if (si.kind == K::Cone) {
                if (!onAxis(si.point, si.dir.normalized()) || (si.point - f0.point).norm() > FILLET_FACES_PLANE_TOL ||
                    std::abs(si.halfAngle - f0.halfAngle) > FILLET_FACES_ANGLE_TOL)
                    return std::nullopt;
            } else {
                return std::nullopt;
            }
        }
        if (f0.kind == kernel::SurfaceInfo::Kind::Plane && !sides[i]->planar) return std::nullopt;
    }
    const Vec3 d = ax->direction;
    Vec3 r = Vec3::Zero();
    for (const auto* s : sides)
        for (const auto& v : s->vertices) {
            const Vec3 w = v - ax->origin, rad = w - w.dot(d) * d;
            if (r.isZero() && rad.norm() > FILLET_FACES_PLANE_TOL) r = rad.normalized();
        }
    if (r.isZero()) r = d.unitOrthogonal();
    for (size_t i = 0; i < sides.size(); ++i) {
        std::vector<Point3> pts;
        for (const auto& ee : in.names.edges) {
            const bool of = std::find(sides[i]->faces.begin(), sides[i]->faces.end(), ee.f1) != sides[i]->faces.end() ||
                            std::find(sides[i]->faces.begin(), sides[i]->faces.end(), ee.f2) != sides[i]->faces.end();
            if (!of) continue;
            const auto cv = kernel::geometry(k).edgeCurve(in.bodies.at(size_t(ee.body)).shape, ee.logical);
            if (cv.kind == kernel::CurveInfo::Kind::Circle) {
                if (!onAxis(cv.center, cv.axis.normalized())) return std::nullopt;
                pts.push_back(cv.center + cv.radius * r);
            } else if (cv.kind == kernel::CurveInfo::Kind::Line) {
                pts.push_back(cv.p1), pts.push_back(cv.p2);
            } else {
                return std::nullopt;
            }
        }
        if (surfs[i].front().si.kind == kernel::SurfaceInfo::Kind::Plane && !pts.empty()) {
            const Point3 q = ax->origin + (pts.front() - ax->origin).dot(d) * d;
            for (const auto& s : surfs[i])
                if ((kernel::geometry(k).closestPointOnFace(*s.shape, s.face, q) - q).norm() <= FILLET_FACES_PLANE_TOL) {
                    pts.push_back(q);
                    break;
                }
        }
        if (!pts.empty()) sides[i]->vertices = std::move(pts);
    }
    auto map = [&](const Point3& v) {
        const Vec3 w = v - ax->origin;
        const double z = w.dot(d);
        return Point3(ax->origin + z * d + (w - z * d).norm() * r);
    };
    for (size_t i = 0; i < sides.size(); ++i) {
        FaceSide& s = *sides[i];
        if (s.vertices.empty()) return std::nullopt;
        const Point3 v = s.vertices.front();
        const Vec3 n = kernel::geometry(k).faceNormalAt(*surfs[i].front().shape, surfs[i].front().face, v).normalized();
        const Vec3 w = v - ax->origin, rad = w - w.dot(d) * d;
        const double nr = rad.norm() > FILLET_FACES_PLANE_TOL ? n.dot(rad.normalized()) : 0;
        Point3 c = Point3::Zero();
        for (auto& x : s.vertices) x = map(x), c += x;
        s.centroid = c / double(s.vertices.size());
        s.point = map(v);
        s.normal = (n.dot(d) * d + nr * r).normalized();
        s.planar = true;
    }
    return ax;
}

std::pair<bool, kernel::Segment3> arcThrough(const Point3& center, const Point3& p, const Point3& q, const Point3& via, const Vec3& n) {
    const Vec3 ex = (p - center).normalized(), ey = n.cross(ex);
    auto ang = [&](const Point3& x) {
        const double a = std::atan2((x - center).dot(ey), (x - center).dot(ex));
        return a < 0 ? a + 2 * PI : a;
    };
    const double aq = ang(q), av = ang(via);
    kernel::Segment3 s;
    s.id = "round1";
    s.kind = kernel::Segment3::Kind::Arc;
    s.center = center;
    s.radius = (p - center).norm();
    const bool forward = av < aq;
    s.start = forward ? p : q;
    s.end = forward ? q : p;
    return {forward, s};
}

Result<kernel::OpResult> roundTool(const kernel::Kernel& k, const Point3& origin, const Vec3& axis, double length, const Point3& center,
                                   const std::vector<Point3>& path, const Point3& via,
                                   const std::optional<kernel::Axis>& revolveAbout = std::nullopt) {
    kernel::Profile pr;
    pr.plane.origin = origin;
    pr.plane.normal = axis;
    pr.plane.x = (path.front() - center).normalized();
    pr.plane.x = (pr.plane.x - pr.plane.x.dot(axis) * axis).normalized();
    pr.plane.y = axis.cross(pr.plane.x);
    auto onPlane = [&](const Point3& x) { return x - (x - origin).dot(axis) * axis; };
    std::vector<Point3> pts;
    for (const auto& x : path) pts.push_back(onPlane(x));
    auto [forward, arc] = arcThrough(onPlane(center), pts.front(), pts.back(), onPlane(via), axis);
    pr.outer.segments.push_back(arc);
    if (forward) std::reverse(pts.begin(), pts.end());
    for (size_t i = 0; i + 1 < pts.size(); ++i) {
        kernel::Segment3 l;
        l.id = "side" + std::to_string(i + 1);
        l.kind = kernel::Segment3::Kind::Line;
        l.p1 = pts[i], l.p2 = pts[i + 1];
        pr.outer.segments.push_back(l);
    }
    if (revolveAbout) {
        kernel::RevolveExtent re;
        re.kind = kernel::RevolveExtent::Kind::Full;
        return kernel::build(k).revolve(pr, *revolveAbout, re);
    }
    kernel::Extent e;
    e.kind = kernel::Extent::Kind::Blind;
    e.depth = length;
    return kernel::build(k).extrude(pr, e, false);
}

}

namespace {
struct CurvedTool {
    std::string error, sub;
    Point3 origin = Point3::Zero(), center = Point3::Zero(), via = Point3::Zero();
    Vec3 axis = Vec3::UnitZ();
    double length = 0;
    std::vector<Point3> path;
    std::string operation = "cut";
};

std::optional<CurvedTool> curvedPrism(const kernel::Kernel& k, const PartState& in, const FaceSide& s1, const FaceSide& s2, double R,
                                      const FaceSide* sm = nullptr) {
    using K = kernel::SurfaceInfo::Kind;
    struct Curve {
        bool circle = false;
        Vec3 n = Vec3::UnitX();
        Point3 p = Point3::Zero();
        double r = 0;
        double o = 1;
        Point3 cent = Point3::Zero();
        std::vector<std::pair<const kernel::Shape*, int>> faces;
    };
    std::optional<Vec3> ell;
    const int ns = sm ? 3 : 2;
    std::vector<Curve> cv(static_cast<size_t>(ns));
    std::vector<const FaceSide*> sides{&s1, &s2};
    if (sm) sides.push_back(sm);
    for (int i = 0; i < ns; ++i) {
        std::optional<kernel::SurfaceInfo> first;
        for (int fi : sides[i]->faces) {
            const auto& fe = in.names.faces.at(size_t(fi));
            const kernel::Shape& sh = in.bodies.at(size_t(fe.body)).shape;
            const auto si = kernel::geometry(k).faceSurface(sh, fe.face);
            cv[i].faces.push_back({&sh, fe.face});
            if (si.kind != K::Plane && si.kind != K::Cylinder) return std::nullopt;
            if (!first) {
                first = si;
                continue;
            }
            if (si.kind != first->kind) return std::nullopt;
            if (si.kind == K::Cylinder && (si.dir.normalized().cross(first->dir.normalized()).norm() > FILLET_FACES_ANGLE_TOL ||
                                           std::abs(si.radius - first->radius) > FILLET_FACES_PLANE_TOL ||
                                           ((si.point - first->point) - (si.point - first->point).dot(first->dir.normalized()) * first->dir.normalized()).norm() >
                                               FILLET_FACES_PLANE_TOL))
                return std::nullopt;
        }
        if (first->kind == K::Plane && !sides[i]->planar) return std::nullopt;
        if (first->kind == K::Cylinder) {
            cv[i].circle = true;
            const Vec3 d = first->dir.normalized();
            if (!ell) ell = d;
            else if (d.cross(*ell).norm() > FILLET_FACES_ANGLE_TOL) return std::nullopt;
            cv[i].p = first->point, cv[i].r = first->radius;
        }
        const auto& f0 = cv[i].faces.front();
        cv[i].cent = kernel::geometry(k).closestPointOnFace(*f0.first, f0.second, kernel::measure(k).faceCentroid(*f0.first, f0.second));
        const Vec3 n = kernel::geometry(k).faceNormalAt(*f0.first, f0.second, cv[i].cent).normalized();
        if (cv[i].circle) {
            Vec3 rad = cv[i].cent - cv[i].p;
            rad -= rad.dot(*ell) * *ell;
            cv[i].o = n.dot(rad) >= 0 ? 1.0 : -1.0;
        } else {
            cv[i].n = n, cv[i].p = cv[i].cent;
        }
    }
    if (!ell) return std::nullopt;
    const Vec3 L = *ell;
    for (const auto& c : cv)
        if (!c.circle && std::abs(c.n.dot(L)) > FILLET_FACES_ANGLE_TOL) return std::nullopt;
    const Point3 O = cv[0].cent;
    const Vec3 e1 = L.unitOrthogonal(), e2 = L.cross(e1);
    using P2 = Eigen::Vector2d;
    auto to2 = [&](const Point3& x) { return P2((x - O).dot(e1), (x - O).dot(e2)); };
    auto to3 = [&](const P2& u) { return Point3(O + u.x() * e1 + u.y() * e2); };
    struct C2 {
        bool circle;
        P2 n, p;
        double r, o;
    };
    std::vector<C2> q(static_cast<size_t>(ns));
    for (int i = 0; i < ns; ++i) q[i] = {cv[i].circle, P2(cv[i].n.dot(e1), cv[i].n.dot(e2)), to2(cv[i].p), cv[i].r, cv[i].o};
    for (auto& x : q)
        if (!x.circle) x.n.normalize();
    auto meetAll = [](C2 a, C2 b, double d0, double d1) {
        std::vector<P2> out;
        auto off = [](C2& c, double d) {
            if (c.circle) c.r += d;
            else c.p += d * c.n;
        };
        off(a, d0), off(b, d1);
        if (a.circle && !b.circle) std::swap(a, b);
        if (!a.circle && !b.circle) {
            Eigen::Matrix2d m;
            m.row(0) = a.n.transpose(), m.row(1) = b.n.transpose();
            if (std::abs(m.determinant()) < FILLET_FACES_ANGLE_TOL) return out;
            out.push_back(m.colPivHouseholderQr().solve(P2(a.n.dot(a.p), b.n.dot(b.p))));
        } else if (!a.circle) {
            if (b.r <= 0) return out;
            const double h = a.n.dot(b.p - a.p);
            if (std::abs(h) > b.r) return out;
            const P2 foot = b.p - h * a.n, t(-a.n.y(), a.n.x());
            const double w = std::sqrt(std::max(0.0, b.r * b.r - h * h));
            out.push_back(foot + w * t), out.push_back(foot - w * t);
        } else {
            if (a.r <= 0 || b.r <= 0) return out;
            const P2 dv = b.p - a.p;
            const double dd = dv.norm();
            if (dd < DEGENERATE_EPS || dd > a.r + b.r || dd < std::abs(a.r - b.r)) return out;
            const double x = (dd * dd + a.r * a.r - b.r * b.r) / (2 * dd), y = std::sqrt(std::max(0.0, a.r * a.r - x * x));
            const P2 ex = dv / dd, ey(-ex.y(), ex.x());
            out.push_back(a.p + x * ex + y * ey), out.push_back(a.p + x * ex - y * ey);
        }
        return out;
    };
    auto nearest = [](const std::vector<P2>& v, const P2& to) {
        size_t b = 0;
        for (size_t i = 1; i < v.size(); ++i)
            if ((v[i] - to).norm() < (v[b] - to).norm()) b = i;
        return v[b];
    };
    auto normalAt = [](const C2& c, const P2& x) -> P2 { return c.circle ? P2(c.o * (x - c.p).normalized()) : c.n; };
    CurvedTool t;
    t.axis = L;
    const P2 c1 = to2(cv[0].cent), c2 = to2(cv[1].cent);
    auto foot = [](const C2& c, const P2& C) -> P2 { return c.circle ? P2(c.p + c.r * (C - c.p).normalized()) : P2(C - c.n.dot(C - c.p) * c.n); };
    P2 C, viaP;
    std::vector<P2> tangents, poly;
    if (sm) {
        auto resid = [&](const Eigen::Vector3d& x) {
            Eigen::Vector3d f;
            const P2 c(x[0], x[1]);
            for (int i = 0; i < 3; ++i)
                f[i] = (q[i].circle ? q[i].o * ((c - q[i].p).norm() - q[i].r) : q[i].n.dot(c - q[i].p)) + x[2];
            return f;
        };
        const P2 cm = to2(cv[2].cent);
        const double r0 = (c1 - c2).norm() / 2;
        const P2 g = cm - r0 * normalAt(q[2], cm);
        Eigen::Vector3d x(g.x(), g.y(), r0);
        bool ok = false;
        for (int it = 0; it < 60 && !ok; ++it) {
            const Eigen::Vector3d f0 = resid(x);
            Eigen::Matrix3d jac;
            for (int j = 0; j < 3; ++j) {
                Eigen::Vector3d dx = Eigen::Vector3d::Zero();
                dx[j] = ROUND_JACOBIAN_STEP * std::max(1.0, std::abs(x[j]));
                jac.col(j) = (resid(x + dx) - f0) / dx[j];
            }
            const Eigen::Vector3d step = jac.colPivHouseholderQr().solve(-f0);
            if (!step.allFinite()) break;
            x += step;
            ok = resid(x).norm() <= ROUND_SOLVE_TOL * std::max(1.0, std::abs(x[2]));
        }
        if (!ok || !(x[2] > kernel::KERNEL_MIN_DIMENSION)) {
            t.error = "REGEN_FILLET_FACES_APART", t.sub = "/middle";
            return t;
        }
        C = P2(x[0], x[1]), R = x[2];
        const P2 T1 = foot(q[0], C), T2 = foot(q[1], C), Tm = foot(q[2], C);
        tangents = {T1, T2, Tm};
        viaP = Tm;
        const P2 nm = normalAt(q[2], Tm);
        const double lift = std::max(R, 1.0);
        poly = {T1, T1 + lift * normalAt(q[0], T1) + (Tm - T1).dot(nm) * nm + lift * nm,
                T2 + lift * normalAt(q[1], T2) + (Tm - T2).dot(nm) * nm + lift * nm, T2};
        t.operation = "cut";
    } else {
    const auto corners = meetAll(q[0], q[1], 0, 0);
    if (corners.empty()) {
        t.error = "REGEN_FILLET_FACES_APART", t.sub = "/side2";
        return t;
    }
    auto toFaces = [&](const P2& x) {
        double sum = 0;
        for (const auto& c : cv) {
            double dmin = 1e300;
            for (const auto& [sh, f] : c.faces) dmin = std::min(dmin, kernel::geometry(k).distanceToFace(*sh, f, to3(x)));
            sum += dmin;
        }
        return sum;
    };
    P2 Lc = nearest(corners, (c1 + c2) / 2);
    double best = 1e300;
    for (const auto& x : corners)
        if (const double d = toFaces(x); d > 1e3 * FILLET_FACES_PLANE_TOL && d < best) best = d, Lc = x;
    auto along = [&](const C2& c, const P2& toward) {
        const P2 n = normalAt(c, Lc), tt(-n.y(), n.x());
        return tt.dot(toward - Lc) >= 0 ? tt : P2(-tt);
    };
    const P2 d2 = along(q[1], c2);
    const double s = d2.dot(normalAt(q[0], Lc)) < 0 ? -1.0 : 1.0;
    if (s > 0) t.operation = "add";
    auto shift = [&](const C2& c) { return c.circle ? s * c.o * R : s * R; };
    const auto centres = meetAll(q[0], q[1], shift(q[0]), shift(q[1]));
    if (centres.empty()) {
        t.error = "REGEN_FILLET_FACES_APART", t.sub = "/side2";
        return t;
    }
    C = nearest(centres, Lc);
    const P2 T1 = foot(q[0], C), T2 = foot(q[1], C);
    tangents = {T1, T2};
    viaP = C + R * (Lc - C).normalized();
    const double sigma = s < 0 ? 1.0 : -1.0, h = R;
    const P2 b = (normalAt(q[0], Lc) + normalAt(q[1], Lc)).normalized();
    poly = {T1, T1 + sigma * h * normalAt(q[0], T1), Lc + sigma * h * b, T2 + sigma * h * normalAt(q[1], T2), T2};
    }
    double tmin = 1e300, tmax = -1e300;
    for (size_t si = sm ? 2 : 0; si < sides.size(); ++si)
        for (const auto& ee : in.names.edges) {
            const FaceSide* sd = sides[si];
            const bool of = std::find(sd->faces.begin(), sd->faces.end(), ee.f1) != sd->faces.end() ||
                            std::find(sd->faces.begin(), sd->faces.end(), ee.f2) != sd->faces.end();
            if (!of) continue;
            const auto ci = kernel::geometry(k).edgeCurve(in.bodies.at(size_t(ee.body)).shape, ee.logical);
            std::vector<Point3> pts;
            if (ci.kind == kernel::CurveInfo::Kind::Line) pts = {ci.p1, ci.p2};
            else if (ci.kind == kernel::CurveInfo::Kind::Circle) pts = {ci.center};
            else pts = {kernel::measure(k).edgeCentroid(in.bodies.at(size_t(ee.body)).shape, ee.logical)};
            for (const auto& x : pts) tmin = std::min(tmin, (x - O).dot(L)), tmax = std::max(tmax, (x - O).dot(L));
        }
    if (!(tmax - tmin > kernel::KERNEL_MIN_DIMENSION)) {
        t.error = "REGEN_FILLET_FACES_APART", t.sub = "/side2";
        return t;
    }
    const double mid = (tmin + tmax) / 2;
    for (int i = 0; i < ns; ++i) {
        const Point3 x = to3(tangents[size_t(i)]) + mid * L;
        double dmin = 1e300;
        for (const auto& [sh, f] : cv[i].faces) dmin = std::min(dmin, (kernel::geometry(k).closestPointOnFace(*sh, f, x) - x).norm());
            if (dmin > 1e3 * FILLET_FACES_PLANE_TOL) {
            t.error = "REGEN_FILLET_FACES_APART", t.sub = i == 0 ? "/side1" : i == 1 ? "/side2" : "/middle";
            return t;
        }
    }
    t.origin = O + tmin * L;
    for (const auto& u : poly) t.path.push_back(to3(u) + tmin * L);
    t.center = to3(C) + tmin * L;
    t.via = to3(viaP) + tmin * L;
    t.length = tmax - tmin;
    return t;
}

bool fallbackCode(const std::string& code) {
    return code == "KERNEL_FILLET_FAILED" || code == "KERNEL_CHAMFER_FAILED" || code == "KERNEL_RESULT_INVALID";
}

constexpr double FILLET_MAX_RADIUS_TOL = 0.005;
constexpr int FILLET_MAX_RADIUS_STEPS = 14;

constexpr int FILLET_LIMIT_SAMPLES = 32;
constexpr double FILLET_LIMIT_REL = 1e-3;

std::vector<std::pair<double, double>> narrowedLaw(const std::vector<std::pair<double, double>>& lim, double radius, double length) {
    auto smooth = [](double x) {
        x = std::clamp(x, 0.0, 1.0);
        return x * x * (3 - 2 * x);
    };
    std::vector<std::pair<double, double>> law;
    for (const auto& [t, l] : lim) {
        double r = radius;
        for (const auto& [tj, lj] : lim) r = std::min(r, lj + radius * smooth(std::abs(t - tj) * length / radius));
        law.push_back({t, r});
    }
    return law;
}

std::vector<std::pair<double, double>> variableLaw(const std::vector<std::pair<double, double>>& radii, bool linear) {
    if (linear || radii.size() < 2) return radii;
    std::vector<std::pair<double, double>> law{radii.front()};
    for (size_t i = 1; i < radii.size(); ++i)
        for (int k = 1; k <= 8; ++k) {
            const double x = k / 8.0, s = x * x * (3 - 2 * x);
            law.push_back({radii[i - 1].first + x * (radii[i].first - radii[i - 1].first),
                           radii[i - 1].second + s * (radii[i].second - radii[i - 1].second)});
        }
    return law;
}

struct ToolEdge {
    int edge = 0;
    double r0 = 0, r1 = 0;
    bool cut = true;
};
constexpr int FILLET_CORNER_ITERATIONS = 30;
constexpr double FILLET_CORNER_TOL = 1e-9;
constexpr double FILLET_CORNER_BALL_GROW = 2e-5;
std::optional<kernel::OpResult> cornerPatchTool(const kernel::Kernel& k, const PartState& in, int bi, int vertex,
                                                const std::vector<int>& edges, double r) {
    const kernel::Shape& sh = in.bodies.at(size_t(bi)).shape;
    std::vector<int> faces;
    for (const auto& v : in.names.vertices)
        if (v.body == bi && v.vertex == vertex)
            for (int fi : v.faces) faces.push_back(in.names.faces.at(size_t(fi)).face);
    std::sort(faces.begin(), faces.end());
    faces.erase(std::unique(faces.begin(), faces.end()), faces.end());
    if (faces.size() != 3) return std::nullopt;
    const Point3 V = kernel::measure(k).vertexPoint(sh, vertex);
    Point3 C = V;
    for (int f : faces) C -= r * kernel::geometry(k).faceNormalAt(sh, f, V).normalized();
    bool converged = false;
    for (int it = 0; it < FILLET_CORNER_ITERATIONS && !converged; ++it) {
        Eigen::Matrix3d m;
        Eigen::Vector3d rhs;
        for (int i = 0; i < 3; ++i) {
            const Point3 T = kernel::geometry(k).closestPointOnFace(sh, faces[size_t(i)], C);
            const Vec3 n = kernel::geometry(k).faceNormalAt(sh, faces[size_t(i)], T).normalized();
            m.row(i) = n.transpose();
            rhs[i] = n.dot(T) - r;
        }
        const Point3 next(m.colPivHouseholderQr().solve(rhs));
        if (!next.allFinite()) return std::nullopt;
        converged = (next - C).norm() < FILLET_CORNER_TOL;
        C = next;
    }
    if (!converged) return std::nullopt;
    std::vector<Vec3> d;
    for (int e : edges) {
        auto ev = kernel::geometry(k).edgeEvaluator(sh, e);
        if (!ev) return std::nullopt;
        double prm[2] = {0, 0};
        Point3 p;
        std::array<Vec3, 2> d1;
        std::array<Vec3, 3> d2;
        if (!(*ev)->nearest(V, prm) || !(*ev)->eval(prm, p, d1, d2) || d1[0].norm() < 1e-12) return std::nullopt;
        Vec3 t = d1[0].normalized();
        const double mid[2] = {0.5 * ((*ev)->lo[0] + (*ev)->hi[0]), 0};
        Point3 pm;
        if (!(*ev)->eval(mid, pm, d1, d2)) return std::nullopt;
        if (t.dot(pm - V) < 0) t = -t;
        d.push_back(t);
    }
    const double L = 3 * (V - C).norm() + r;
    kernel::MeshSpec mesh;
    mesh.vertices.push_back(C);
    for (int i = 0; i < 3; ++i) {
        Vec3 w = d[size_t((i + 1) % 3)].cross(d[size_t((i + 2) % 3)]);
        if (w.norm() < 1e-9) return std::nullopt;
        w.normalize();
        if (w.dot(d[size_t(i)]) > 0) w = -w;
        mesh.vertices.push_back(C + L * w);
    }
    const Point3 g = (mesh.vertices[0] + mesh.vertices[1] + mesh.vertices[2] + mesh.vertices[3]) / 4;
    for (std::array<int, 3> t : {std::array<int, 3>{0, 1, 2}, {0, 2, 3}, {0, 3, 1}, {1, 3, 2}}) {
        const Vec3 n = (mesh.vertices[size_t(t[1])] - mesh.vertices[size_t(t[0])]).cross(mesh.vertices[size_t(t[2])] - mesh.vertices[size_t(t[0])]);
        if (n.dot(mesh.vertices[size_t(t[0])] - g) < 0) std::swap(t[1], t[2]);
        mesh.triangles.push_back(t);
    }
    auto cone = kernel::build(k).solidFromMesh(mesh);
    if (!cone) return std::nullopt;
    const double rb = r * (1 + FILLET_CORNER_BALL_GROW);
    const Vec3 ax = (V - C).normalized();
    Vec3 ox = ax.unitOrthogonal();
    kernel::Profile pr;
    pr.plane.origin = C;
    pr.plane.x = ox;
    pr.plane.normal = ax.cross(ox).normalized();
    pr.plane.y = pr.plane.normal.cross(pr.plane.x);
    kernel::Segment3 arc;
    arc.id = "round1";
    arc.kind = kernel::Segment3::Kind::Arc;
    arc.center = C;
    arc.radius = rb;
    const bool ccw = ax.dot(pr.plane.normal.cross(ox)) > 0;
    arc.start = ccw ? Point3(C - rb * ax) : Point3(C + rb * ax);
    arc.end = ccw ? Point3(C + rb * ax) : Point3(C - rb * ax);
    kernel::Segment3 line;
    line.id = "side1";
    line.kind = kernel::Segment3::Kind::Line;
    line.p1 = arc.end;
    line.p2 = arc.start;
    pr.outer.segments = {arc, line};
    kernel::RevolveExtent re;
    re.kind = kernel::RevolveExtent::Kind::Full;
    auto ball = kernel::build(k).revolve(pr, kernel::Axis{C, ax}, re);
    if (!ball) return std::nullopt;
    auto tool = kernel::booleans(k).boolean(kernel::BoolKind::Subtract, *cone, ball->shape);
    if (!tool || kernel::booleans(k).components(tool->shape).empty()) return std::nullopt;
    for (auto& o : tool->history.faceOrigins) {
        kernel::Origin x;
        x.kind = kernel::Origin::Kind::Profile;
        x.role = kernel::ProfileRole::Side;
        x.segment = "round1";
        o = {x};
    }
    tool->history.deletedFaces.clear();
    return *tool;
}

bool dressFallback(Ctx& c, const PartState& in, std::vector<Body>& bodies, int bi, const std::vector<kernel::EdgeRef>& refs,
                   bool isFillet, double size, bool reduce, std::vector<std::string>& reduced, double& reducedMin) {
    const kernel::Kernel& k = c.k;
    PartState cur = in;
    cur.bodies = bodies;
    std::map<std::string, Point3> keyOf;
    for (const auto& r : refs)
        for (const auto& ee : in.names.edges)
            if (ee.body == bi && ee.logical == r.edge) keyOf[r.label] = ee.key;
    auto one = [&](const kernel::EdgeRef& er, double x) {
        const kernel::Shape& sh = cur.bodies.at(size_t(bi)).shape;
        return isFillet ? kernel::booleans(k).fillet(sh, {er}, x, c.cancel) : kernel::booleans(k).chamfer(sh, {er}, x, c.cancel);
    };
    auto commit = [&](const kernel::OpResult& r, naming::OpKind kind, const std::vector<naming::InputNames>& ins) {
        std::vector<Error> nw;
        const auto bases = naming::assignBases(kind, c.f.id(), r, ins, &nw);
        for (auto& w : nw) c.warning(w);
        auto parts = split(k, r.shape, bases);
        assignIds(k, parts, cur.bodies.at(size_t(bi)).id, true, true);
        cur.bodies.at(size_t(bi)) = parts.front();
        for (size_t pi = 1; pi < parts.size(); ++pi) cur.bodies.push_back(parts[pi]);
        rename(k, cur);
    };
    std::vector<ToolEdge> toolEdges;
    for (const auto& r0 : refs) {
        if (cancelled(c.cancel)) {
            c.cancelled = true;
            return false;
        }
        const naming::EdgeEntry* ee = nullptr;
        if (auto it = cur.names.byName.find(r0.label); it != cur.names.byName.end() && it->second.kind == naming::EntityKind::Edge) {
            const auto& e = cur.names.edges.at(size_t(it->second.index));
            if (e.body == bi) ee = &e;
        }
        if (!ee && keyOf.count(r0.label))
            for (const auto& e : cur.names.edges)
                if (e.body == bi && e.f1 != e.f2 && (e.key - keyOf[r0.label]).norm() <= PATTERN_DRESS_TOL * std::max(1.0, e.key.norm())) {
                    ee = &e;
                    break;
                }
        const kernel::Shape& inShape = in.bodies.at(size_t(bi)).shape;
        if (!ee)
            for (const auto& e : cur.names.edges)
                if (e.body == bi && e.f1 != e.f2 &&
                    kernel::geometry(k).distanceToEdge(inShape, r0.edge, e.key) <= PATTERN_DRESS_TOL * std::max(1.0, e.key.norm())) {
                    ee = &e;
                    break;
                }
        if (!ee) continue;
        kernel::EdgeRef er = r0;
        er.edge = ee->logical;
        const naming::InputNames inNames = bodyInputNames(cur, bi, cur.bodies.at(size_t(bi)).bases);
        auto r = one(er, size);
        if (r) {
            c.kernelWarnings(r->warnings);
            commit(*r, isFillet ? naming::OpKind::Fillet : naming::OpKind::Chamfer, {inNames});
            continue;
        }
        if (r.error().code == "KERNEL_CANCELLED") {
            c.cancelled = true;
            return false;
        }
        const kernel::Shape body = cur.bodies.at(size_t(bi)).shape;
        auto byTool = [&](const kernel::Shape& src, int edge, const std::vector<std::pair<double, double>>& law) {
            auto blend = kernel::booleans(k).edgeBlendTool(src, edge, law, !isFillet, c.cancel);
            if (!blend) {
                if (blend.error().code == "KERNEL_CANCELLED") c.cancelled = true;
                return false;
            }
            const ToolBuild tb = generatedTool(c, blend->tool);
            auto res = kernel::booleans(k).boolean(blend->cut ? kernel::BoolKind::Subtract : kernel::BoolKind::Union, body, tb.shape, c.cancel);
            if (!res) {
                if (res.error().code == "KERNEL_CANCELLED") c.cancelled = true;
                return false;
            }
            for (size_t fi = 0; fi < res->history.faceOrigins.size(); ++fi)
                for (const auto& o : res->history.faceOrigins[fi])
                    if (o.kind == kernel::Origin::Kind::FromFace && o.input.operand == 1) {
                        const auto& to = blend->tool.history.faceOrigins.at(size_t(o.input.face));
                        const bool own = !to.empty() && to.front().kind == kernel::Origin::Kind::Profile &&
                                         (to.front().role != kernel::ProfileRole::Side || to.front().segment == "round1");
                        if (!own) return false;
                    }
            if (kernel::booleans(k).components(res->shape).empty()) return false;
            commit(*res, naming::OpKind::Boolean, {inputOf(cur.bodies.at(size_t(bi)).bases), inputOf(tb.bases)});
            if (isFillet && !law.empty() && src == inShape)
                toolEdges.push_back({r0.edge, law.front().second, law.back().second, blend->cut});
            return true;
        };
        double inLength = ee->measure;
        for (const auto& e : in.names.edges)
            if (e.body == bi && e.logical == r0.edge) inLength = e.measure;
        const std::array<std::tuple<kernel::Shape, int, double>, 2> sources{
            std::tuple{inShape, r0.edge, inLength}, std::tuple{body, er.edge, ee->measure}};
        if (!r0.radii.empty()) {
            bool done = false;
            for (const auto& [src, edge, length] : sources)
                if (!done && !c.cancelled) done = byTool(src, edge, variableLaw(r0.radii, r0.linear));
            if (done) continue;
            if (c.cancelled) return false;
            c.kernelError(r.error());
            return false;
        }
        const bool sections = isFillet || (r0.size2 <= 0 && r0.angle <= 0);
        bool done = false;
        for (size_t si = 0; si < sources.size() && sections && !done; ++si) {
            const auto& [src, edge, length] = sources[si];
            auto lim = kernel::booleans(k).edgeBlendLimits(src, edge, size, FILLET_LIMIT_SAMPLES, !isFillet, c.cancel);
            if (!lim) {
                if (lim.error().code == "KERNEL_CANCELLED") {
                    c.cancelled = true;
                    return false;
                }
                continue;
            }
            double mx = size;
            for (const auto& [t, x] : *lim) mx = std::min(mx, x);
            if (mx >= size * (1 - FILLET_LIMIT_REL)) {
                done = byTool(src, edge, {{0, size}, {1, size}});
            } else if (isFillet && reduce) {
                const auto law = narrowedLaw(*lim, size, length);
                done = byTool(src, edge, law);
                if (done) {
                    double least = size;
                    for (const auto& [t, x] : law) least = std::min(least, x);
                    reduced.push_back(r0.label);
                    reducedMin = std::min(reducedMin, least);
                }
            } else if (mx > 0 && si + 1 == sources.size()) {
                c.error(Error(isFillet ? "REGEN_FILLET_TOO_LARGE" : "REGEN_CHAMFER_TOO_LARGE")
                            .with("ids", std::vector<std::string>{r0.label}).with("max", mx), isFillet ? "/radius" : "/distance");
                return false;
            }
            if (c.cancelled) return false;
        }
        if (done) continue;
        double lo = 0, hi = size;
        std::optional<kernel::OpResult> best;
        for (int step = 0; step < FILLET_MAX_RADIUS_STEPS && hi - lo > FILLET_MAX_RADIUS_TOL; ++step) {
            const double mid = 0.5 * (lo + hi);
            auto t = one(er, mid);
            if (!t && t.error().code == "KERNEL_CANCELLED") {
                c.cancelled = true;
                return false;
            }
            if (t) lo = mid, best = std::move(*t);
            else hi = mid;
        }
        if (isFillet && reduce && best) {
            c.kernelWarnings(best->warnings);
            commit(*best, naming::OpKind::Fillet, {inNames});
            reduced.push_back(r0.label);
            reducedMin = std::min(reducedMin, lo);
            continue;
        }
        Error e(isFillet ? "REGEN_FILLET_TOO_LARGE" : "REGEN_CHAMFER_TOO_LARGE");
        e.with("ids", std::vector<std::string>{r0.label});
        if (best) e.with("max", lo);
        else e.with("detail", std::string("no radius"));
        c.error(e, isFillet ? "/radius" : "/distance");
        return false;
    }
    if (!toolEdges.empty()) {
        const auto topo = kernel::canonicalTopology(k, in.bodies.at(size_t(bi)).shape);
        std::map<int, std::vector<int>> atVertex;
        for (size_t e = 0; e < topo.logicalEdges.size(); ++e)
            for (int v : topo.logicalEdges[e].ends) atVertex[v].push_back(int(e));
        std::set<int> done;
        for (const auto& te : toolEdges) {
            const auto& ends = topo.logicalEdges.at(size_t(te.edge)).ends;
            for (size_t ei = 0; ei < ends.size(); ++ei) {
                const int v = ends[ei];
                if (!done.insert(v).second || atVertex[v].size() != 3) continue;
                double r = std::numeric_limits<double>::infinity();
                int found = 0;
                for (int e : atVertex[v])
                    for (const auto& t : toolEdges)
                        if (t.edge == e && t.cut) {
                            ++found;
                            const auto& te2 = topo.logicalEdges.at(size_t(e)).ends;
                            r = std::min(r, te2.size() == 2 && te2[1] == v ? t.r1 : t.r0);
                            break;
                        }
                if (found != 3 || !(r > kernel::KERNEL_MIN_DIMENSION)) continue;
                auto tool = cornerPatchTool(k, in, bi, v, atVertex[v], r);
                if (!tool) continue;
                const ToolBuild tb = generatedTool(c, *tool);
                auto res = kernel::booleans(k).boolean(kernel::BoolKind::Subtract, cur.bodies.at(size_t(bi)).shape, tb.shape, c.cancel);
                if (!res || kernel::booleans(k).components(res->shape).empty()) continue;
                commit(*res, naming::OpKind::Boolean, {inputOf(cur.bodies.at(size_t(bi)).bases), inputOf(tb.bases)});
            }
        }
    }
    bodies = cur.bodies;
    return true;
}

bool ballCorrection(Ctx& c, PartState& st, const kernel::FaceBlend& blend) {
    constexpr double BALL_VOLUME_TOL = 1e-6;
    if (blend.sector.shape.null()) return true;
    const double vs = kernel::mass(c.k).volume(blend.sector.shape);
    if (!(vs > 0)) return true;
    if (blend.cut) {
        kernel::Shape rest = blend.sector.shape;
        for (const Body& b : st.bodies) {
            auto r = kernel::booleans(c.k).boolean(kernel::BoolKind::Subtract, rest, b.shape, c.cancel);
            if (!r) return true;
            rest = r->shape;
        }
        if (kernel::mass(c.k).volume(rest) <= BALL_VOLUME_TOL * vs) return true;
        return applyOperation(c, st, "add", generatedTool(c, blend.sector));
    }
    std::vector<kernel::OpResult> inside;
    for (const Body& b : st.bodies) {
        auto r = kernel::booleans(c.k).boolean(kernel::BoolKind::Intersect, b.shape, blend.sector.shape, c.cancel);
        if (!r || kernel::mass(c.k).volume(r->shape) <= BALL_VOLUME_TOL * vs) continue;
        for (auto& o : r->history.faceOrigins) {
            kernel::Origin x;
            x.kind = kernel::Origin::Kind::Profile;
            x.role = kernel::ProfileRole::Side;
            x.segment = "ball1";
            o = {x};
        }
        r->history.deletedFaces.clear();
        inside.push_back(std::move(*r));
    }
    for (const auto& r : inside)
        if (!applyOperation(c, st, "cut", generatedTool(c, r))) return false;
    return true;
}

EvalPtr evalFaceFillet(const kernel::Kernel& k_, detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st,
                       bool& cancelledOut, const doc::EdgeFeatureData* ef, std::map<int, std::vector<kernel::EdgeRef>>& perBody) {
    const bool full = !ef->middle().empty();
    const auto r1 = resolveMany(c, *input, ef->side1(), naming::EntityKind::Face, "/side1");
    const auto r2 = resolveMany(c, *input, ef->side2(), naming::EntityKind::Face, "/side2");
    const auto rm = full ? resolveMany(c, *input, ef->middle(), naming::EntityKind::Face, "/middle") : ResolvedRefs{};
    if (c.hasError()) return finish(c, input);
    FaceSide s1 = faceSide(k_, *input, r1), s2 = faceSide(k_, *input, r2), sm = full ? faceSide(k_, *input, rm) : FaceSide{};
    std::vector<std::string> ids = s1.names;
    ids.insert(ids.end(), s2.names.begin(), s2.names.end());
    ids.insert(ids.end(), sm.names.begin(), sm.names.end());
    auto facesError = [&](const char* code, const std::string& sub) {
        c.error(Error(code).with("ids", ids), sub);
        return finish(c, input);
    };
    std::set<int> bodies;
    for (const auto* s : {&s1, &s2, &sm})
        for (int fi : s->faces) bodies.insert(input->names.faces.at(size_t(fi)).body);
    if (bodies.size() != 1) return facesError("REGEN_FILLET_FACES_BODIES", "/side2");
    const int bi = *bodies.begin();
    auto in = [](const FaceSide& s, int f) { return std::find(s.faces.begin(), s.faces.end(), f) != s.faces.end(); };
    if (!full) {
        for (const auto& ee : input->names.edges)
            if (ee.f1 != ee.f2 && ((in(s1, ee.f1) && in(s2, ee.f2)) || (in(s1, ee.f2) && in(s2, ee.f1))))
            {
                kernel::EdgeRef er;
                er.edge = ee.logical, er.label = ee.full;
                perBody[ee.body].push_back(er);
            }
        if (!perBody.empty()) return nullptr;
    }
    std::optional<kernel::Axis> revolveAbout;
    if (!s1.planar || !s2.planar || (full && !sm.planar)) {
        std::vector<FaceSide*> sides{&s1, &s2};
        if (full) sides.push_back(&sm);
        FaceSide k1 = s1, k2 = s2, km = sm;
        std::vector<FaceSide*> trial{&k1, &k2};
        if (full) trial.push_back(&km);
        revolveAbout = toMeridian(k_, *input, trial);
        if (revolveAbout) s1 = k1, s2 = k2, sm = km;
        (void)sides;
    }
    auto roundBySections = [&]() -> EvalPtr {
        const naming::EdgeEntry* spine = nullptr;
        for (const auto& ee : input->names.edges)
            if (ee.f1 != ee.f2 && ((in(sm, ee.f1) && in(s1, ee.f2)) || (in(sm, ee.f2) && in(s1, ee.f1)))) {
                spine = &ee;
                break;
            }
        if (!spine) return facesError("REGEN_FILLET_FACES_APART", "/middle");
        const kernel::Shape& body = input->bodies.at(size_t(bi)).shape;
        auto face = [&](const FaceSide& s) { return input->names.faces.at(size_t(s.faces.front())).face; };
        auto blend = kernel::booleans(k_).fullRoundTool(body, spine->logical, face(s1), face(s2), face(sm), c.cancel);
        if (!blend) {
            if (blend.error().code == "KERNEL_OPERATION_FAILED") return facesError("REGEN_FILLET_FACES_APART", "/side2");
            c.kernelError(blend.error());
            return fail(c, input, cancelledOut);
        }
        ToolBuild tb = generatedTool(c, blend->tool);
        return commitTool(c, input, st, "cut", tb, cancelledOut);
    };
    const auto radius = full ? std::optional<double>(0) : c.field(ef->size(), expr::LENGTH, "/radius");
    if (!radius) return finish(c, input);
    if (!full && *radius <= 0) {
        c.badValue("radius", *radius, "/radius");
        return finish(c, input);
    }
    if (!revolveAbout && (!s1.planar || !s2.planar || (full && !sm.planar))) {
        const auto ct = curvedPrism(k_, *input, s1, s2, *radius, full ? &sm : nullptr);
        if (!ct && !full) {
            const kernel::Shape& body = input->bodies.at(size_t(bi)).shape;
            std::vector<int> f1, f2;
            for (int fi : s1.faces) f1.push_back(input->names.faces.at(size_t(fi)).face);
            for (int fi : s2.faces) f2.push_back(input->names.faces.at(size_t(fi)).face);
            auto blend = kernel::booleans(k_).faceBlendTool(body, f1, f2, *radius, c.cancel);
            if (!blend) {
                if (blend.error().code == "KERNEL_NOT_SUPPORTED") return facesError("REGEN_FILLET_FACES_UNSUPPORTED", "/side1");
                if (blend.error().code == "KERNEL_OPERATION_FAILED" && blend.error().stringParam("detail") &&
                    *blend.error().stringParam("detail") == "no ball path")
                    return facesError("REGEN_FILLET_FACES_APART", "/radius");
                c.kernelError(blend.error());
                return fail(c, input, cancelledOut);
            }
            ToolBuild tb = generatedTool(c, blend->tool);
            const std::string operation = blend->cut ? "cut" : "add";
            CommitOptions opt;
            opt.apply = [&] {
                if (!blend->cut) return ballCorrection(c, *st, *blend) && applyOperation(c, *st, operation, tb);
                return applyOperation(c, *st, operation, tb) && ballCorrection(c, *st, *blend);
            };
            return commitTool(c, input, st, operation, tb, cancelledOut, opt);
        }
        if (full && (!ct || !ct->error.empty())) return roundBySections();
        if (!ct) return facesError("REGEN_FILLET_FACES_UNSUPPORTED", "/side1");
        if (!ct->error.empty()) return facesError(ct->error.c_str(), ct->sub);
        auto tool = roundTool(k_, ct->origin, ct->axis, ct->length, ct->center, ct->path, ct->via);
        if (!tool) {
            c.kernelError(tool.error());
            return fail(c, input, cancelledOut);
        }
        ToolBuild tb = generatedTool(c, *tool);
        return commitTool(c, input, st, ct->operation, tb, cancelledOut);
    }
    const Vec3 n1 = s1.normal, n2 = s2.normal;
    Vec3 axis;
    Point3 lineP;
    auto meet = [](const Point3& pa, const Vec3& na, const Point3& pb, const Vec3& nb, const Vec3& dir) {
        const double da = na.dot(pa), db = nb.dot(pb), dd = dir.dot(pa);
        Eigen::Matrix3d m;
        m.row(0) = na.transpose(), m.row(1) = nb.transpose(), m.row(2) = dir.transpose();
        return Point3(m.colPivHouseholderQr().solve(Eigen::Vector3d(da, db, dd)));
    };
    Point3 center;
    double R = *radius;
    std::vector<Point3> path;
    Point3 via;
    std::string operation = "cut";
    std::vector<Point3> extentPts;
    if (full) {
        if (n1.dot(n2) > -1 + FILLET_FACES_ANGLE_TOL || std::abs(sm.normal.dot(n1)) > FILLET_FACES_ANGLE_TOL)
            return roundBySections();
        const double w = std::abs((s2.point - s1.point).dot(n1));
        if (w < kernel::KERNEL_MIN_DIMENSION) return facesError("REGEN_FILLET_FACES_APART", "/side2");
        R = w / 2;
        axis = n1.cross(sm.normal).normalized();
        lineP = meet(s1.point, n1, sm.point, sm.normal, axis);
        const Point3 corner1 = lineP, corner2 = lineP - w * n1;
        center = corner1 - R * n1 - R * sm.normal;
        const double lift = std::max(R, 1.0);
        path = {center + R * n1, corner1 + lift * sm.normal, corner2 + lift * sm.normal, center + R * n2};
        via = center + R * sm.normal;
        extentPts = sm.vertices;
        for (const auto& [s, t] : {std::pair{&s1, path.front()}, std::pair{&s2, path.back()}}) {
            double lo = 1e300;
            for (const auto& v : s->vertices) lo = std::min(lo, (v - lineP).dot(sm.normal));
            if ((t - lineP).dot(sm.normal) < lo - FILLET_FACES_PLANE_TOL) return facesError("REGEN_FILLET_FACES_APART", "/side1");
        }
    } else {
        if (n1.cross(n2).norm() <= FILLET_FACES_ANGLE_TOL) return facesError("REGEN_FILLET_FACES_PARALLEL", "/side2");
        axis = n1.cross(n2).normalized();
        lineP = meet(s1.point, n1, s2.point, n2, axis);
        auto inward = [&](const FaceSide& s, const Vec3& n) {
            Vec3 d = s.centroid - lineP;
            d -= d.dot(axis) * axis + d.dot(n) * n;
            return d.normalized();
        };
        const Vec3 d1 = inward(s1, n1), d2 = inward(s2, n2);
        const double sgn = d2.dot(n1) < 0 ? -1.0 : 1.0;
        if (sgn > 0) operation = "add";
        Eigen::Matrix3d m;
        m.row(0) = n1.transpose(), m.row(1) = n2.transpose(), m.row(2) = axis.transpose();
        center = Point3(m.colPivHouseholderQr().solve(
            Eigen::Vector3d(n1.dot(s1.point) + sgn * R, n2.dot(s2.point) + sgn * R, axis.dot(lineP))));
        const Point3 t1 = center - sgn * R * n1, t2 = center - sgn * R * n2;
        for (const auto& [s, d, tp] : {std::tuple{&s1, d1, t1}, std::tuple{&s2, d2, t2}}) {
            double lo = 1e300, hi = -1e300;
            for (const auto& v : s->vertices) lo = std::min(lo, (v - lineP).dot(d)), hi = std::max(hi, (v - lineP).dot(d));
            const double x = (tp - lineP).dot(d);
            if (s->vertices.empty() || x < lo - FILLET_FACES_PLANE_TOL || x > hi + FILLET_FACES_PLANE_TOL)
                return facesError("REGEN_FILLET_FACES_APART", s == &s1 ? "/side1" : "/side2");
        }
        path = {t1, lineP, t2};
        via = center + R * (lineP - center).normalized();
        extentPts = s1.vertices;
        extentPts.insert(extentPts.end(), s2.vertices.begin(), s2.vertices.end());
    }
    if (revolveAbout) {
        auto tool = roundTool(k_, revolveAbout->origin, axis, 0, center, path, via, revolveAbout);
        if (!tool) {
            c.kernelError(tool.error());
            return fail(c, input, cancelledOut);
        }
        ToolBuild tb = generatedTool(c, *tool);
        return commitTool(c, input, st, operation, tb, cancelledOut);
    }
    double tmin = 1e300, tmax = -1e300;
    for (const auto& v : extentPts) tmin = std::min(tmin, (v - lineP).dot(axis)), tmax = std::max(tmax, (v - lineP).dot(axis));
    if (!(tmax - tmin > kernel::KERNEL_MIN_DIMENSION)) return facesError("REGEN_FILLET_FACES_APART", "/side2");
    const Point3 origin = lineP + tmin * axis;
    auto shift = [&](const Point3& x) { return x + (tmin - (x - lineP).dot(axis)) * axis; };
    for (auto& x : path) x = shift(x);
    auto tool = roundTool(k_, origin, axis, tmax - tmin, shift(center), path, shift(via));
    if (!tool) {
        c.kernelError(tool.error());
        return fail(c, input, cancelledOut);
    }
    ToolBuild tb = generatedTool(c, *tool);
    (void)bi;
    return commitTool(c, input, st, operation, tb, cancelledOut);
}
}

EvalPtr RegenEngine::evalEdgeFeature(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut, const doc::EdgeFeatureData* ef) {
    [[maybe_unused]] const doc::Feature& f = c.f;
    [[maybe_unused]] const Cancel* cancel = c.cancel;
    const bool isFillet = f.type() == doc::FeatureType::Fillet;
    std::map<int, std::vector<kernel::EdgeRef>> perBody;
    std::set<std::pair<int, int>> seen;
    const auto resolved = resolveMany(c, *input, ef->edges(), naming::EntityKind::Edge, "/edges");
    for (const auto& ref : resolved.refs)
        for (const auto& e : ref.entities) {
            const auto& ee = input->names.edges.at(e.index);
            if (seen.insert({ee.body, ee.logical}).second) perBody[ee.body].push_back({ee.logical, ref.name});
        }
    if (c.hasError()) return finish(c, input);
    if (isFillet && !ef->side1().empty())
        if (EvalPtr r = evalFaceFillet(k_, c, input, st, cancelledOut, ef, perBody)) return r;
    if (!ef->faces().empty()) {
        std::set<std::pair<int, int>> excluded;
        for (const auto& x : ef->excludeEdges()) {
            const auto r = resolveRef(c.k, *input, x, naming::EntityKind::Edge, SplitPolicy::All);
            if (r.fate != naming::RefFate::Resolved) continue;
            for (const auto& e : r.entities) {
                const auto& ee = input->names.edges.at(e.index);
                excluded.insert({ee.body, ee.logical});
            }
        }
        const auto faces = resolveMany(c, *input, ef->faces(), naming::EntityKind::Face, "/faces");
        if (c.hasError()) return finish(c, input);
        int sheetBody = -1;
        if (sheetIntact(*input))
            for (size_t i = 0; i < input->bodies.size(); ++i)
                if (input->bodies[i].id == input->sheet->body) sheetBody = int(i);
        std::set<int> faceIdx, sheetFaces;
        for (const auto& ref : faces.refs)
            for (const auto& e : ref.entities)
                (input->names.faces.at(size_t(e.index)).body == sheetBody ? sheetFaces : faceIdx).insert(e.index);
        std::map<int, std::set<int>> vertexFaces;
        std::optional<kernel::CanonicalTopology> sheetTopo;
        if (!sheetFaces.empty()) {
            for (const auto& v : input->names.vertices)
                if (v.body == sheetBody) vertexFaces[v.vertex].insert(v.faces.begin(), v.faces.end());
            sheetTopo = kernel::canonicalTopology(k_, input->bodies.at(size_t(sheetBody)).shape);
        }
        auto nextToSheetFace = [&](const naming::EdgeEntry& ee) {
            if (ee.body != sheetBody) return false;
            bool next = sheetFaces.count(ee.f1) || sheetFaces.count(ee.f2);
            if (!next && size_t(ee.logical) < sheetTopo->logicalEdges.size())
                for (int v : sheetTopo->logicalEdges[size_t(ee.logical)].ends)
                    for (int fi : vertexFaces[v]) next = next || sheetFaces.count(fi);
            if (!next) return false;
            const auto ci = kernel::geometry(k_).edgeCurve(input->bodies.at(size_t(sheetBody)).shape, ee.logical);
            return ci.kind == kernel::CurveInfo::Kind::Line && sheet::cornerOfEdge(*input->sheet->model, ci.p1, ci.p2).has_value();
        };
        for (const auto& ee : input->names.edges) {
            if (ee.f1 == ee.f2) continue;
            const bool ofFace = faceIdx.count(ee.f1) || faceIdx.count(ee.f2);
            if (!ofFace && (sheetFaces.empty() || !nextToSheetFace(ee))) continue;
            if (excluded.count({ee.body, ee.logical})) continue;
            if (seen.insert({ee.body, ee.logical}).second) perBody[ee.body].push_back({ee.logical, ee.full});
        }
        if (perBody.empty()) {
            c.badValue("faces", "/faces");
            return finish(c, input);
        }
    }
    const auto size = c.field(ef->size(), expr::LENGTH, isFillet ? "/radius" : "/distance");
    if (!size) return finish(c, input);
    if (*size <= 0) {
        c.badValue(isFillet ? "radius" : "distance", *size, isFillet ? "/radius" : "/distance");
        return finish(c, input);
    }
    std::map<std::string, std::vector<std::pair<double, double>>> varOf;
    if (isFillet)
        for (size_t vi = 0; vi < ef->variable().size(); ++vi) {
            const auto& v = ef->variable()[vi];
            const std::string sub = "/variable/" + std::to_string(vi);
            if (std::find(ef->edges().begin(), ef->edges().end(), v.edge) == ef->edges().end() || varOf.count(v.edge)) {
                c.badValue("variable.edge", sub + "/edge");
                return finish(c, input);
            }
            std::vector<std::pair<double, double>> pts;
            for (size_t pi = 0; pi < v.points.size(); ++pi) {
                const std::string ps = sub + "/points/" + std::to_string(pi);
                const auto& p = v.points[pi];
                if (!(p.at >= 0 && p.at <= 1)) {
                    c.badValue("variable.at", p.at, ps + "/at");
                    return finish(c, input);
                }
                const auto r = c.field(p.radius, expr::LENGTH, ps + "/radius");
                if (!r) return finish(c, input);
                if (*r < 0 || (*r == 0 && p.at > 0 && p.at < 1)) {
                    c.badValue("variable.radius", *r, ps + "/radius");
                    return finish(c, input);
                }
                pts.push_back({p.at, *r});
            }
            std::sort(pts.begin(), pts.end());
            for (size_t k = 1; k < pts.size(); ++k)
                if (pts[k].first - pts[k - 1].first < VARIABLE_AT_TOL) {
                    c.badValue("variable.at", pts[k].first, sub + "/points");
                    return finish(c, input);
                }
            if (pts.empty() || pts.front().first > 0) pts.insert(pts.begin(), {0.0, *size});
            if (pts.back().first < 1) pts.push_back({1.0, *size});
            varOf[v.edge] = std::move(pts);
        }
    double size2 = 0, angle = 0;
    if (!isFillet && !ef->mode().empty()) {
        const bool byAngle = ef->mode() == "distanceAngle";
        const std::string sub = byAngle ? "/angle" : "/distance2";
        const auto v = c.field(ef->size2(), byAngle ? expr::Expected(expr::ANGLE) : expr::Expected(expr::LENGTH), sub);
        if (!v) return finish(c, input);
        if (byAngle ? !(*v > 0 && *v < PI / 2) : *v <= 0) {
            c.badValue(byAngle ? "angle" : "distance2", *v, sub);
            return finish(c, input);
        }
        (byAngle ? angle : size2) = *v;
    }
    if (sheetIntact(*input)) {
        int sheetBody = -1;
        for (size_t i = 0; i < input->bodies.size(); ++i)
            if (input->bodies[i].id == input->sheet->body) sheetBody = int(i);
        if (perBody.count(sheetBody)) {
            std::vector<SheetEdgeRef> edges;
            for (const auto& [bi, refs] : perBody)
                for (const auto& r : refs) {
                    if (bi != sheetBody) {
                        c.error(Error("SHEET_EDGE_NOT_THROUGH").with("name", r.label).with("ids", std::vector<std::string>{r.label}), "/edges");
                        return finish(c, input);
                    }
                    edges.push_back({bi, r.edge, r.label, "/edges"});
                }
            return evalSheetEdge(c, input, st, cancelledOut, edges, *size, size2, angle, ef->flip());
        }
    }
    std::vector<Body> bodies = st->bodies;
    DressEntry dress;
    dress.fillet = isFillet, dress.size = *size;
    std::vector<std::string> reduced;
    std::vector<std::string> oneByOne;
    double reducedMin = 1e300;
    for (auto& [bi, refs] : perBody) {
        if (cancelled(c.cancel)) return cancelledResult(cancelledOut);
        Body& b = bodies.at(bi);
        for (auto& r : refs) {
            r.size2 = size2, r.angle = angle, r.flip = ef->flip();
            if (auto it = varOf.find(r.label); it != varOf.end()) r.radii = it->second, r.linear = ef->transition() == "linear";
            if (!r.radii.empty()) continue;
            for (const auto& ee : input->names.edges)
                if (ee.body == bi && ee.logical == r.edge) {
                    dress.edges.push_back({ee.key, size2, angle, ef->flip()});
                    break;
                }
        }
        const Wall wall = wallEdges(k_, input->names, bi, b.shape, refs, *size, isFillet);
        std::vector<std::string> notKept;
        auto notKeptAdd = [&](const std::string& l) {
            if (std::find(notKept.begin(), notKept.end(), l) == notKept.end()) notKept.push_back(l);
        };
        for (const auto& l : wall.notKept) notKeptAdd(l);
        std::vector<kernel::EdgeRef> all = refs;
        for (const auto& w : wall.pairs) all.push_back(w.ref);
        auto op = [&](const std::vector<kernel::EdgeRef>& e) {
            return isFillet ? kernel::booleans(k_).fillet(b.shape, e, *size, cancel) : kernel::booleans(k_).chamfer(b.shape, e, *size, cancel);
        };
        auto r = op(all);
        bool wallKept = !wall.pairs.empty();
        if (!r && wallKept && r.error().code != "KERNEL_CANCELLED") {
            r = op(refs);
            wallKept = false;
            if (r)
                for (const auto& w : wall.pairs) notKeptAdd(w.ref.label);
        }
        const bool zero = std::any_of(refs.begin(), refs.end(), [](const kernel::EdgeRef& x) {
            return std::any_of(x.radii.begin(), x.radii.end(), [](const auto& p) { return p.second <= 0; });
        });
        if (!r && (zero || fallbackCode(r.error().code)) && r.error().code != "KERNEL_CANCELLED") {
            for (const auto& w : wall.pairs) notKeptAdd(w.ref.label);
            if (!notKept.empty()) c.warning(Error("REGEN_WALL_NOT_KEPT").with("ids", notKept));
            if (!dressFallback(c, *input, bodies, bi, refs, isFillet, *size, ef->reduce(), reduced, reducedMin))
                return c.cancelled ? cancelledResult(cancelledOut) : fail(c, input, cancelledOut);
            for (const auto& r0 : refs) oneByOne.push_back(r0.label);
            continue;
        }
        if (r && !notKept.empty()) c.warning(Error("REGEN_WALL_NOT_KEPT").with("ids", notKept));
        if (!r) {
            c.kernelError(r.error());
            return fail(c, input, cancelledOut);
        }
        c.kernelWarnings(r->warnings);
        naming::InputNames in = bodyInputNames(*input, bi, b.bases);
        if (wallKept) in.innerEdgeOf = wall.innerEdgeOf;
        std::vector<Error> nw;
        const auto bases = naming::assignBases(isFillet ? naming::OpKind::Fillet : naming::OpKind::Chamfer, f.id(), *r, {in}, &nw);
        for (auto& w : nw) c.warning(w);
        auto parts = split(k_, r->shape, bases);
        assignIds(k_, parts, b.id, true, true);
        b = parts.front();
        for (size_t pi = 1; pi < parts.size(); ++pi) bodies.push_back(parts[pi]);
    }
    st->bodies = bodies;
    if (!reduced.empty()) c.warning(Error("REGEN_FILLET_REDUCED").with("ids", reduced).with("actual", reducedMin), "/radius");
    if (!oneByOne.empty()) c.warning(Error("REGEN_DRESS_ONE_BY_ONE").with("ids", oneByOne), "/edges");
    if (!dress.edges.empty()) st->dresses[f.id()] = std::move(dress);
    rename(k_, *st);
    nameTableMessages(c, *input, *st);
    return finish(c, st);
}

namespace detail {
bool repeatDress(Ctx& c, PartState& st, const std::string& featureId, const DressEntry& d,
                 const std::vector<std::pair<std::string, kernel::Motion>>& motions, std::vector<std::string>& skipped) {
    for (const auto& [label, m] : motions) {
        rename(c.k, st);
        std::map<int, std::vector<kernel::EdgeRef>> perBody;
        std::set<std::pair<int, int>> seen;
        bool whole = true;
        for (const auto& e : d.edges) {
            const size_t found = seen.size();
            Point3 q;
            for (int r = 0; r < 3; ++r) q[r] = m.r[size_t(3 * r)] * e.key.x() + m.r[size_t(3 * r + 1)] * e.key.y() + m.r[size_t(3 * r + 2)] * e.key.z() + m.t[r];
            for (const auto& ee : st.names.edges)
                if (ee.f1 != ee.f2 && (ee.key - q).norm() <= PATTERN_DRESS_TOL * std::max(1.0, q.norm()) && seen.insert({ee.body, ee.logical}).second) {
                    kernel::EdgeRef er;
                    er.edge = ee.logical, er.label = ee.full, er.size2 = e.size2, er.angle = e.angle, er.flip = e.flip;
                    perBody[ee.body].push_back(er);
                    break;
                }
            whole = whole && seen.size() > found;
        }
        if (!whole) skipped.push_back(label);
        if (perBody.empty()) continue;
        const PartState before = st;
        std::vector<Body> bodies = st.bodies;
        for (auto& [bi, refs] : perBody) {
            if (cancelled(c.cancel)) {
                c.cancelled = true;
                return false;
            }
            Body& b = bodies.at(size_t(bi));
            auto r = d.fillet ? kernel::booleans(c.k).fillet(b.shape, refs, d.size, c.cancel) : kernel::booleans(c.k).chamfer(b.shape, refs, d.size, c.cancel);
            if (!r) {
                c.kernelError(r.error());
                return false;
            }
            c.kernelWarnings(r->warnings);
            naming::InputNames in = bodyInputNames(before, bi, b.bases);
            std::vector<Error> nw;
            const auto bases = naming::assignBases(d.fillet ? naming::OpKind::Fillet : naming::OpKind::Chamfer, featureId, *r, {in}, &nw);
            for (auto& w : nw) c.warning(w);
            auto parts = split(c.k, r->shape, bases);
            assignIds(c.k, parts, b.id, true, true);
            b = parts.front();
            for (size_t pi = 1; pi < parts.size(); ++pi) bodies.push_back(parts[pi]);
        }
        st.bodies = bodies;
    }
    return true;
}
}

}
