// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "printprep/formulas.h"
#include "printprep/prepare.h"

#include "base_geom/constants.h"
#include "kernel/algorithms.h"
#include "kernel/kernel_boolean.h"
#include "kernel/kernel_build.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_helix.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_tessellation.h"
#include "kernel/operation_params.h"
#include "kernel/profile_build.h"
#include "kernel/kernel_fwd.h"
#include "kernel/queries.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <optional>

namespace construe::printprep {

namespace {

kernel::Profile polygonProfile(const Point3& origin, const Vec3& a, const Vec3& uh, const std::vector<ProfilePoint>& pts) {
    Plane pl;
    pl.origin = origin;
    pl.x = a;
    pl.y = uh;
    pl.normal = a.cross(uh).normalized();
    std::vector<Point3> world;
    world.reserve(pts.size());
    for (const ProfilePoint& q : pts) world.push_back(origin + q.u * a + q.rho * uh);
    return kernel::polygonProfile(pl, world, 1);
}

Result<kernel::Shape> revolved(const kernel::Kernel& k, const Point3& c, const Vec3& a, const Vec3& uh, const std::vector<ProfilePoint>& pts) {
    auto r = kernel::build(k).revolve(polygonProfile(c, a, uh, pts), kernel::Axis{c, a}, kernel::RevolveExtent{kernel::RevolveExtent::Kind::Full, 0});
    if (!r) return r.error();
    return r->shape;
}

Result<kernel::Shape> ring(const kernel::Kernel& k, const Point3& c, const Vec3& a, const Vec3& uh, double t0, double t1,
                           double ra, double rb) {
    return revolved(k, c, a, uh, {{t0, ra}, {t1, ra}, {t1, rb}, {t0, rb}});
}

Result<kernel::Shape> changeRadius(const kernel::Kernel& k, const kernel::Shape& shape, const Point3& c, const Vec3& a, const Vec3& uh,
                                   double t0, double t1, double r, double r2, bool hole, const Cancel* cancel) {
    if (std::abs(r2 - r) < PRINT_MIN_CHANGE) return shape;
    const double e = PRINT_AIR_MARGIN;
    if (!(r2 > 2 * e) || !(r > 2 * e)) return Error("radius");
    bool cut = false;
    double ra = 0, rb = 0;
    if (!hole) {
        if (r2 < r) cut = true, ra = r2, rb = r + e;
        else ra = r - e, rb = r2;
    } else {
        if (r2 > r) cut = true, ra = r - e, rb = r2;
        else ra = r2, rb = r + e;
    }
    auto tool = ring(k, c, a, uh, t0, t1, ra, rb);
    if (!tool) return Error(tool.error().code);
    auto b = kernel::booleans(k).boolean(cut ? kernel::BoolKind::Subtract : kernel::BoolKind::Union, shape, *tool, cancel);
    if (!b) return Error(b.error().code);
    return b->shape;
}

Result<kernel::Shape> changeCone(const kernel::Kernel& k, const kernel::Shape& shape, const Point3& c, const Vec3& a, const Vec3& uh,
                                 double t0, double t1, double r0, double slope, double dr, bool hole, const Cancel* cancel) {
    if (slope == 0) return changeRadius(k, shape, c, a, uh, t0, t1, r0, r0 + dr, hole, cancel);
    if (std::abs(dr) < PRINT_MIN_CHANGE) return shape;
    const double e = PRINT_AIR_MARGIN;
    const double f0 = r0 + slope * t0, f1 = r0 + slope * t1;
    if (!(std::min(f0, f1) + std::min(dr, 0.0) > 2 * e)) return Error("radius");
    const bool cut = hole ? dr > 0 : dr < 0;
    double a0 = 0, a1 = 0, b0 = 0, b1 = 0;
    if (!hole) {
        if (cut) a0 = f0 + dr, a1 = f1 + dr, b0 = f0 + e, b1 = f1 + e;
        else a0 = f0 - e, a1 = f1 - e, b0 = f0 + dr, b1 = f1 + dr;
    } else {
        if (cut) a0 = f0 - e, a1 = f1 - e, b0 = f0 + dr, b1 = f1 + dr;
        else a0 = f0 + dr, a1 = f1 + dr, b0 = f0 + e, b1 = f1 + e;
    }
    auto tool = revolved(k, c, a, uh, {{t0, a0}, {t1, a1}, {t1, b1}, {t0, b0}});
    if (!tool) return Error(tool.error().code);
    auto b = kernel::booleans(k).boolean(cut ? kernel::BoolKind::Subtract : kernel::BoolKind::Union, shape, *tool, cancel);
    if (!b) return Error(b.error().code);
    return b->shape;
}

kernel::Motion rotation(const Point3& c, const Vec3& a, double angle) {
    const Eigen::Matrix3d M = Eigen::AngleAxisd(angle, a.normalized()).toRotationMatrix();
    kernel::Motion m;
    for (int r = 0; r < 3; ++r)
        for (int q = 0; q < 3; ++q) m.r[size_t(r * 3 + q)] = M(r, q);
    m.t = c - M * c;
    return m;
}

struct FitGeom {
    std::string id;
    Point3 c = Point3::Zero();
    Vec3 a = Vec3::UnitZ(), uh = Vec3::UnitX();
    double t0 = 0, t1 = 0, r = 0, r2 = 0, nominal = 0;
    bool hole = false;
};

bool sameAsThread(const FitGeom& g, const ThreadTarget& t) {
    if (g.a.cross(t.dir).norm() > PRINT_SAME_TOL) return false;
    const Vec3 off = t.origin - g.c;
    if ((off - off.dot(g.a) * g.a).norm() > PRINT_SAME_TOL) return false;
    if (std::abs(g.r - t.radius) > PRINT_SAME_TOL) return false;
    const double s0 = off.dot(g.a), s1 = s0 + t.length * t.dir.dot(g.a);
    return std::min(g.t1, std::max(s0, s1)) - std::max(g.t0, std::min(s0, s1)) > PRINT_SAME_TOL;
}

}

double fitTargetDiameter(double nominal, double upper, double lower, bool hole, double clearance) {
    return nominal + (upper + lower) / 2 + (hole ? clearance : -clearance);
}

Result<double> threadFieldDeviation(const std::string& field, double pitch, bool internal) {
    auto bad = [&] { return Error("PRINT_THREAD_FIELD").with("name", field); };
    if (field.size() != 2 || field[0] < '3' || field[0] > '9') return bad();
    const char l = field[1];
    const double p11 = 11 * pitch;
    if (internal) {
        if (l == 'H') return 0.0;
        if (l == 'G') return (15 + p11) / 1000;
        return bad();
    }
    switch (l) {
    case 'h': return 0.0;
    case 'g': return -(15 + p11) / 1000;
    case 'f': return -(30 + p11) / 1000;
    case 'e': return -(50 + p11) / 1000;
    default: return bad();
    }
}

ThreadDiameters basicThreadDiameters(double d, double pitch) {
    const double s3 = std::sqrt(3.0);
    return {d, d - 3 * s3 / 8 * pitch, d - 5 * s3 / 8 * pitch};
}

Result<ThreadDiameters> printThreadDiameters(double d, double pitch, bool internal, const Options& options) {
    return printThreadDiameters(ThreadProfile::Metric, d, pitch, internal, options);
}

double threadAirMargin(double pitch) { return std::min(PRINT_AIR_MARGIN, PRINT_THREAD_AIR_REL * pitch); }

std::vector<ProfilePoint> grooveProfile(double P, double minor, double major, bool internal) {
    const double r1 = minor / 2, rM = major / 2, e = threadAirMargin(P), t = 1 / std::sqrt(3.0);
    if (!internal) {
        const double w = P / 8 + (rM + e - r1) * t;
        return {{-P / 8, r1}, {P / 8, r1}, {w, rM + e}, {-w, rM + e}};
    }
    const double w = 3 * P / 8 + e * t;
    return {{-w, r1 - e}, {w, r1 - e}, {P / 16, rM}, {-P / 16, rM}};
}

Result<double> threadFieldShift(const std::string& field, double d, double pitch, bool internal) {
    auto dev = threadFieldDeviation(field, pitch, internal);
    if (!dev) return dev.error();
    static constexpr std::array<double, 7> grade{0.5, 0.63, 0.8, 1, 1.25, 1.6, 2};
    const double k = grade[size_t(field[0] - '3')];
    const double td2 = 90 * std::pow(pitch, 0.4) * std::pow(d, 0.1) / 1000 * (internal ? 1.32 : 1);
    const double extra = (k - 1) * td2 / 2;
    return internal ? *dev + extra : *dev - extra;
}

ThreadDiameters basicThreadDiameters(ThreadProfile profile, double d, double pitch) {
    switch (profile) {
    case ThreadProfile::Pipe55: {
        const double h = 0.640327 * pitch;
        return {d, d - h, d - 2 * h};
    }
    case ThreadProfile::Trapezoid: return {d, d - pitch / 2, d - pitch};
    case ThreadProfile::Metric: break;
    }
    return basicThreadDiameters(d, pitch);
}

double threadHalfAngle(ThreadProfile profile) {
    switch (profile) {
    case ThreadProfile::Pipe55: return 27.5 * PI / 180;
    case ThreadProfile::Trapezoid: return 15 * PI / 180;
    case ThreadProfile::Metric: break;
    }
    return PI / 6;
}

Result<ThreadDiameters> printThreadDiameters(ThreadProfile profile, double d, double pitch, bool internal, const Options& options) {
    auto sh = threadFieldShift(internal ? options.internalThreadField : options.externalThreadField, d, pitch, internal);
    if (!sh) return sh.error();
    const double s = internal ? *sh + options.clearance : *sh - options.clearance;
    const auto b = basicThreadDiameters(profile, d, pitch);
    return ThreadDiameters{b.major + s, b.pitch + s, b.minor + s};
}

std::vector<ProfilePoint> grooveProfile(ThreadProfile profile, double P, double minor, double pitchD, double major, bool internal) {
    if (profile == ThreadProfile::Metric) return grooveProfile(P, minor, major, internal);
    const double r1 = minor / 2, rM = major / 2, r2 = pitchD / 2, e = threadAirMargin(P), t = std::tan(threadHalfAngle(profile));
    auto b = [&](double rho) { return P / 4 + (internal ? r2 - rho : rho - r2) * t; };
    if (!internal) return {{-b(r1), r1}, {b(r1), r1}, {b(rM + e), rM + e}, {-b(rM + e), rM + e}};
    return {{-b(r1 - e), r1 - e}, {b(r1 - e), r1 - e}, {b(rM), rM}, {-b(rM), rM}};
}

double gearTurn(double offset, double d, double alpha) { return 2 * offset / (d * std::cos(alpha)); }

bool threadOnBody(const kernel::Kernel& k, const kernel::Shape& body, const ThreadTarget& t) {
    const Vec3 u = t.dir.unitOrthogonal(), v = t.dir.cross(u);
    const Point3 mid = t.origin + (t.length / 2) * t.dir;
    const double r = t.radius + t.taper * t.length / 4;
    for (int i = 0; i < 4; ++i) {
        const double phi = PI / 2 * i;
        if (kernel::measure(k).distanceToShape(body, mid + r * (std::cos(phi) * u + std::sin(phi) * v)) <= PRINT_SAME_TOL) return true;
    }
    return false;
}

namespace {

Error failedOf(const char* code, const std::string& id, const Error& e) {
    if (e.code == "KERNEL_CANCELLED") return e;
    return Error(code).with("id", id).with("detail", e.code);
}

struct FlatGeom {
    std::string id;
    std::vector<int> faces;
    std::vector<Vec3> normals;
    std::vector<Point3> points;
    double nominal = 0, target = 0, m = 0;
    bool hole = false;
};

std::optional<std::pair<Point3, Vec3>> facePlane(const kernel::Kernel& k, const kernel::Shape& s, int face) {
    const auto si = kernel::geometry(k).faceSurface(s, face);
    if (si.kind != kernel::SurfaceInfo::Kind::Plane) return std::nullopt;
    const Point3 c = kernel::measure(k).faceCentroid(s, face);
    Vec3 n = si.dir.normalized();
    const Point3 q = c - (c - si.point).dot(n) * n;
    if (kernel::geometry(k).faceNormalAt(s, face, q).dot(n) < 0) n = -n;
    return std::make_pair(q, n);
}

std::optional<FlatGeom> flatGeom(const kernel::Kernel& k, const kernel::Shape& s, const FlatTarget& f, double c) {
    if (f.faces.empty() || f.opposite.empty()) return std::nullopt;
    FlatGeom g;
    g.id = f.id;
    Vec3 n0 = Vec3::Zero();
    std::array<Point3, 2> base{Point3::Zero(), Point3::Zero()};
    for (int side = 0; side < 2; ++side) {
        const auto& list = side == 0 ? f.faces : f.opposite;
        for (size_t i = 0; i < list.size(); ++i) {
            const auto pl = facePlane(k, s, list[i]);
            if (!pl) return std::nullopt;
            if (side == 0 && i == 0) n0 = pl->second;
            if (pl->second.cross(n0).norm() > PRINT_SAME_TOL) return std::nullopt;
            if (i == 0) base[size_t(side)] = pl->first;
            else if (std::abs((pl->first - base[size_t(side)]).dot(n0)) > PRINT_SAME_TOL) return std::nullopt;
            g.faces.push_back(list[i]);
            g.normals.push_back(pl->second);
            g.points.push_back(pl->first);
        }
    }
    const double along = (base[1] - base[0]).dot(n0);
    g.nominal = std::abs(along);
    if (g.nominal < PRINT_SAME_TOL) return std::nullopt;
    g.hole = along > 0;
    g.target = fitTargetDiameter(g.nominal, f.upper, f.lower, g.hole, c);
    const double delta = (g.target - g.nominal) / 2;
    g.m = g.hole ? -delta : delta;
    return g;
}

std::vector<std::vector<Point2>> faceLoops(const kernel::FaceMesh& fm, const Point3& o, const Vec3& x, const Vec3& y) {
    std::map<std::array<long long, 3>, int> ids;
    std::vector<Point2> pts;
    std::vector<int> id(fm.positions.size() / 3);
    for (size_t i = 0; i < id.size(); ++i) {
        const Point3 p(fm.positions[3 * i], fm.positions[3 * i + 1], fm.positions[3 * i + 2]);
        const std::array<long long, 3> key{std::llround(p.x() * 1e5), std::llround(p.y() * 1e5), std::llround(p.z() * 1e5)};
        auto [it, fresh] = ids.emplace(key, int(pts.size()));
        if (fresh) pts.emplace_back((p - o).dot(x), (p - o).dot(y));
        id[i] = it->second;
    }
    std::map<std::pair<int, int>, int> count;
    for (size_t t = 0; t + 2 < fm.triangles.size(); t += 3)
        for (int j = 0; j < 3; ++j) {
            const int a = id[fm.triangles[t + size_t(j)]], b = id[fm.triangles[t + size_t((j + 1) % 3)]];
            if (a == b) continue;
            ++count[{a, b}];
        }
    std::map<int, int> next;
    for (const auto& [e, n] : count)
        if (!count.count({e.second, e.first})) next[e.first] = e.second;
    std::vector<std::vector<Point2>> loops;
    while (!next.empty()) {
        const int start = next.begin()->first;
        std::vector<Point2> loop;
        int v = start;
        for (size_t guard = 0; guard <= pts.size(); ++guard) {
            auto it = next.find(v);
            if (it == next.end()) return {};
            loop.push_back(pts[size_t(v)]);
            v = it->second;
            next.erase(it);
            if (v == start) break;
        }
        if (v != start || loop.size() < 3) return {};
        loops.push_back(std::move(loop));
    }
    return loops;
}

double signedArea(const std::vector<Point2>& l) {
    double a = 0;
    for (size_t i = 0; i < l.size(); ++i) {
        const Point2& p = l[i];
        const Point2& q = l[(i + 1) % l.size()];
        a += p.x() * q.y() - q.x() * p.y();
    }
    return a / 2;
}

Result<kernel::Shape> moveFace(const kernel::Kernel& k, const kernel::Shape& shape, const kernel::Shape& input, int face,
                               const Point3& q, const Vec3& n, double m, const Cancel* cancel) {
    if (std::abs(m) < PRINT_MIN_CHANGE) return shape;
    auto mesh = kernel::tessellation(k).tessellate(input, kernel::TessParams(PRINT_FLAT_CHORD, 0.1));
    if (!mesh) return Error(mesh.error().code);
    const kernel::FaceMesh* fm = nullptr;
    for (const auto& f : mesh->faces)
        if (f.face == face) fm = &f;
    if (!fm) return Error("contour");
    const Vec3 x = n.unitOrthogonal(), y = n.cross(x);
    auto loops = faceLoops(*fm, q, x, y);
    if (loops.empty()) return Error("contour");
    std::sort(loops.begin(), loops.end(), [](const auto& a, const auto& b) { return std::abs(signedArea(a)) > std::abs(signedArea(b)); });
    const double e = PRINT_AIR_MARGIN;
    const double start = m < 0 ? e : -e;
    Plane pl;
    pl.origin = q + start * n;
    pl.x = x;
    pl.y = y;
    pl.normal = n;
    auto world = [&](std::vector<Point2> l, bool ccw) {
        if ((signedArea(l) > 0) != ccw) std::reverse(l.begin(), l.end());
        std::vector<Point3> w;
        w.reserve(l.size());
        for (const Point2& p : l) w.push_back(pl.origin + p.x() * x + p.y() * y);
        return w;
    };
    kernel::Profile prof = kernel::polygonProfile(pl, world(loops[0], true), 1, true);
    int firstId = int(loops[0].size()) + 1;
    for (size_t i = 1; i < loops.size(); ++i) {
        prof.holes.push_back(kernel::polygonProfile(pl, world(loops[i], false), firstId, true).outer);
        firstId += int(loops[i].size());
    }
    kernel::Extent ext;
    ext.depth = std::abs(m) + e;
    auto tool = kernel::build(k).extrude(prof, ext, m < 0, cancel);
    if (!tool) return Error(tool.error().code);
    auto b = kernel::booleans(k).boolean(m < 0 ? kernel::BoolKind::Subtract : kernel::BoolKind::Union, shape, tool->shape, cancel);
    if (!b) return Error(b.error().code);
    return b->shape;
}

bool fullRound(const kernel::Kernel& k, const kernel::Shape& s, const Point3& c, const Vec3& a, double r, double t0, double t1) {
    const Vec3 u = a.unitOrthogonal(), v = a.cross(u);
    const Point3 mid = c + (t0 + t1) / 2 * a;
    for (int i = 0; i < 4; ++i) {
        const double phi = PI / 2 * i;
        if (kernel::measure(k).distanceToShape(s, mid + r * (std::cos(phi) * u + std::sin(phi) * v)) > PRINT_SAME_TOL) return false;
    }
    return true;
}

Result<kernel::Shape> threadTurns(const kernel::Kernel& k, const kernel::Shape& shape, const ThreadTarget& t, const ThreadDiameters& dd,
                                  const Cancel* cancel) {
    const double P = t.pitch, L = t.length;
    const Vec3 a = t.dir.normalized(), uh = a.unitOrthogonal();
    const double slope = t.taper / 2;
    double r1 = dd.minor / 2, rM = dd.major / 2;
    bool blankOnMinor = t.internal;
    if (t.taper != 0) {
        const double s = dd.major - t.d, depth = (dd.major - dd.minor) / 2;
        const bool drill = t.internal && 2 * t.radius <= t.d - 0.8 * P;
        if (drill) r1 = t.radius + s / 2, rM = r1 + depth;
        else rM = t.radius + s / 2, r1 = rM - depth;
    }
    auto fail = [&](const std::string& detail) { return Error("PRINT_THREAD_FAILED").with("id", t.feature).with("detail", detail); };
    if (t.starts < 1) return fail("starts");
    const double lead = P * t.starts;
    auto pts0 = grooveProfile(t.profile, P, 2 * r1, 2 * r1 + (dd.pitch - dd.minor), 2 * rM, t.internal);
    double w = 0;
    for (const auto& q : pts0) w = std::max(w, std::abs(q.u));
    const double et = threadAirMargin(P);
    auto air = [&](double u, double side) {
        const double uu = u + side * P / 2;
        const Point3 q = t.origin + uu * a + ((r1 + rM) / 2 + slope * uu) * uh;
        const Vec3 v = a.cross(uh);
        for (const Vec3& d : {uh, v, Vec3(-uh), Vec3(-v)})
            if (!kernel::geometry(k).rayHitsShape(shape, q, d, 0)) return true;
        return false;
    };
    const double us = air(0, -1) ? -(w + et) : w, ue = air(L, 1) ? L + w + et : L - w;
    const double turns = (ue - us) / P;
    if (!(turns > 0)) return fail("length");
    if (!(turns <= PRINT_THREAD_MAX_TURNS)) return fail("turns");
    Result<kernel::Shape> blank = t.taper == 0
        ? changeRadius(k, shape, t.origin, a, uh, 0, L, t.radius, blankOnMinor ? r1 : rM, t.internal, cancel)
        : changeCone(k, shape, t.origin, a, uh, 0, L, t.radius, slope, (blankOnMinor ? r1 : rM) - t.radius, t.internal, cancel);
    if (!blank) return failedOf("PRINT_THREAD_FAILED", t.feature, blank.error());
    kernel::Shape out = *blank;
    for (int z = 0; z < t.starts; ++z) {
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        const double u0 = us + z * P, nz = (ue - u0) / lead;
        if (!(nz > 0)) return fail("length");
        auto pts = grooveProfile(t.profile, P, 2 * (r1 + slope * u0), 2 * (r1 + slope * u0) + (dd.pitch - dd.minor),
                                 2 * (rM + slope * u0), t.internal);
        for (auto& q : pts) q.u += u0;
        const kernel::Profile prof = polygonProfile(t.origin, a, uh, pts);
        Result<kernel::OpResult> helix = Error("KERNEL_NOT_SUPPORTED").with("name", std::string("taperedHelicalSweep"));
        if (t.taper == 0) {
            helix = kernel::build(k).helicalSweep(prof, kernel::Axis{t.origin, a}, lead, nz, cancel);
        } else if (const kernel::KernelHelix* hx = kernel::helix(k)) {
            helix = hx->taperedHelicalSweep(prof, kernel::Axis{t.origin, a}, lead, nz, t.taper, cancel);
        }
        if (!helix) return failedOf("PRINT_THREAD_FAILED", t.feature, helix.error());
        if (t.left) {
            const Vec3 n = a.cross(uh).normalized();
            const Eigen::Matrix3d M = Eigen::Matrix3d::Identity() - 2 * n * n.transpose();
            kernel::Motion motion;
            for (int r = 0; r < 3; ++r)
                for (int q = 0; q < 3; ++q) motion.r[size_t(r * 3 + q)] = M(r, q);
            motion.t = t.origin - M * t.origin;
            auto mirrored = kernel::build(k).transform(helix->shape, motion);
            if (!mirrored) return failedOf("PRINT_THREAD_FAILED", t.feature, mirrored.error());
            helix = std::move(mirrored);
        }
        auto cut = kernel::booleans(k).boolean(kernel::BoolKind::Subtract, out, helix->shape, cancel);
        if (!cut) return failedOf("PRINT_THREAD_FAILED", t.feature, cut.error());
        out = cut->shape;
    }
    for (int end = 0; end < 2; ++end) {
        if (!(end == 0 ? t.chamferStart : t.chamferEnd)) continue;
        const double ue0 = end == 0 ? 0 : L, sg = end == 0 ? 1 : -1;
        const double a1 = r1 + slope * ue0, aM = rM + slope * ue0, h = aM - a1, e = PRINT_AIR_MARGIN;
        std::vector<ProfilePoint> tri = t.internal ? std::vector<ProfilePoint>{{-e, aM + e}, {-e, a1 - e}, {h + e, a1 - e}}
                                                   : std::vector<ProfilePoint>{{-e, a1 - e}, {h + e, aM + e}, {-e, aM + e}};
        for (auto& q : tri) q.u = ue0 + sg * q.u;
        if (end == 1) std::reverse(tri.begin(), tri.end());
        auto tool = revolved(k, t.origin, a, uh, tri);
        if (!tool) return failedOf("PRINT_THREAD_FAILED", t.feature, tool.error());
        auto cut = kernel::booleans(k).boolean(kernel::BoolKind::Subtract, out, *tool, cancel);
        if (!cut) return failedOf("PRINT_THREAD_FAILED", t.feature, cut.error());
        out = cut->shape;
    }
    return out;
}

Result<kernel::Shape> gearThin(const kernel::Kernel& k, const kernel::Shape& shape, const GearTarget& g, double offset, const Cancel* cancel) {
    const Vec3 a = g.dir.normalized(), uh = a.unitOrthogonal();
    const double e = PRINT_AIR_MARGIN, theta = gearTurn(offset, g.d, g.alpha);
    auto annulus = ring(k, g.origin, a, uh, 0, g.width, std::min(g.da, g.df) / 2 - e, std::max(g.da, g.df) / 2 + e);
    if (!annulus) return failedOf("PRINT_GEAR_FAILED", g.feature, annulus.error());
    auto rim = kernel::booleans(k).boolean(kernel::BoolKind::Intersect, shape, *annulus, cancel);
    if (!rim) return failedOf("PRINT_GEAR_FAILED", g.feature, rim.error());
    kernel::Shape out = shape;
    for (const double sg : {1.0, -1.0}) {
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        auto turned = kernel::build(k).transform(shape, rotation(g.origin, a, sg * theta));
        if (!turned) return failedOf("PRINT_GEAR_FAILED", g.feature, turned.error());
        auto strip = kernel::booleans(k).boolean(kernel::BoolKind::Subtract, rim->shape, turned->shape, cancel);
        if (!strip) return failedOf("PRINT_GEAR_FAILED", g.feature, strip.error());
        auto cut = kernel::booleans(k).boolean(kernel::BoolKind::Subtract, out, strip->shape, cancel);
        if (!cut) return failedOf("PRINT_GEAR_FAILED", g.feature, cut.error());
        out = cut->shape;
    }
    return out;
}

}

Result<Prepared> prepareBody(const kernel::Kernel& k, const kernel::Shape& body, const std::vector<FitTarget>& fits,
                             const std::vector<ThreadTarget>& threads, const Options& options, const Cancel* cancel) {
    PrintTargets t;
    t.fits = fits;
    t.threads = threads;
    return prepareBody(k, body, t, options, cancel);
}

Result<Prepared> prepareBody(const kernel::Kernel& k, const kernel::Shape& body, const PrintTargets& targets, const Options& options,
                             const Cancel* cancel) {
    const auto& fits = targets.fits;
    const auto& threads = targets.threads;
    const double c = options.clearance;
    if (!(c >= 0 && c <= PRINT_MAX_CLEARANCE)) return Error("PRINT_INVALID_CLEARANCE").with("actual", c);
    const std::string& pd = options.printDirection;
    if (!pd.empty() && pd != "x" && pd != "y" && pd != "z") return Error("PRINT_INVALID_DIRECTION").with("actual", pd);
    const double offset = options.gearOffset ? *options.gearOffset : c / 2;
    if (!(offset >= 0 && offset <= PRINT_MAX_CLEARANCE)) return Error("PRINT_INVALID_GEAR_OFFSET").with("actual", offset);
    Prepared out;
    std::vector<FitGeom> geoms;
    std::vector<int> fitFaces;
    for (const auto& f : fits) {
        const auto si = kernel::geometry(k).faceSurface(body, f.face);
        if (si.kind != kernel::SurfaceInfo::Kind::Cylinder) {
            out.warnings.push_back(Error("PRINT_FIT_SKIPPED").with("id", f.id).with("detail", std::string("surface")));
            continue;
        }
        FitGeom g;
        g.id = f.id;
        g.c = si.point;
        g.a = si.dir.normalized();
        g.uh = g.a.unitOrthogonal();
        g.r = si.radius;
        g.hole = kernel::geometry(k).faceNormalAt(body, f.face, si.point + g.r * g.uh).dot(g.uh) < 0;
        const auto range = kernel::axialRange(k, body, f.face, g.c, g.a);
        if (!range) {
            out.warnings.push_back(Error("PRINT_FIT_SKIPPED").with("id", f.id).with("detail", std::string("extent")));
            continue;
        }
        g.t0 = range->first, g.t1 = range->second;
        if (std::any_of(threads.begin(), threads.end(), [&](const ThreadTarget& t) { return sameAsThread(g, t); })) {
            out.warnings.push_back(Error("PRINT_FIT_SKIPPED").with("id", f.id).with("detail", std::string("thread")));
            continue;
        }
        g.nominal = 2 * g.r;
        g.r2 = fitTargetDiameter(g.nominal, f.upper, f.lower, g.hole, c) / 2;
        geoms.push_back(g);
        fitFaces.push_back(f.face);
    }
    std::vector<FlatGeom> flats;
    for (const auto& f : targets.flats) {
        auto g = flatGeom(k, body, f, c);
        if (!g) {
            out.warnings.push_back(Error("PRINT_FIT_SKIPPED").with("id", f.id).with("detail", std::string("surface")));
            continue;
        }
        flats.push_back(std::move(*g));
    }
    std::vector<FitGeom> holes;
    if (!pd.empty()) {
        const Vec3 up = pd == "x" ? Vec3::UnitX() : pd == "y" ? Vec3::UnitY() : Vec3::UnitZ();
        for (const auto& h : targets.holes) {
            if (std::find(fitFaces.begin(), fitFaces.end(), h.face) != fitFaces.end()) continue;
            const auto si = kernel::geometry(k).faceSurface(body, h.face);
            if (si.kind != kernel::SurfaceInfo::Kind::Cylinder) continue;
            FitGeom g;
            g.id = h.id;
            g.c = si.point;
            g.a = si.dir.normalized();
            g.uh = g.a.unitOrthogonal();
            g.r = si.radius;
            g.hole = kernel::geometry(k).faceNormalAt(body, h.face, si.point + g.r * g.uh).dot(g.uh) < 0;
            if (!g.hole || std::abs(g.a.dot(up)) > PRINT_HOLE_HORIZONTAL) continue;
            const auto range = kernel::axialRange(k, body, h.face, g.c, g.a);
            if (!range) continue;
            g.t0 = range->first, g.t1 = range->second;
            if (!fullRound(k, body, g.c, g.a, g.r, g.t0, g.t1)) continue;
            if (std::any_of(threads.begin(), threads.end(), [&](const ThreadTarget& t) { return sameAsThread(g, t); })) continue;
            g.nominal = 2 * g.r;
            g.r2 = g.r + PRINT_HOLE_SAG;
            holes.push_back(g);
        }
    }
    std::vector<ThreadDiameters> dims;
    for (const auto& t : threads) {
        auto d = printThreadDiameters(t.profile, t.d, t.pitch, t.internal, options);
        if (!d) return d.error();
        if (t.height > 0) {
            if (t.internal) d->major = d->minor + 2 * t.height;
            else d->minor = d->major - 2 * t.height;
        }
        dims.push_back(*d);
    }
    kernel::Shape shape = body;
    for (const auto& g : geoms) {
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        auto s = changeRadius(k, shape, g.c, g.a, g.uh, g.t0, g.t1, g.r, g.r2, g.hole, cancel);
        if (!s) return failedOf("PRINT_FIT_FAILED", g.id, s.error());
        shape = *s;
        out.changes.push_back({Change::Kind::Fit, g.id, g.hole, g.nominal, {2 * g.r2}});
    }
    for (const auto& g : flats) {
        for (size_t i = 0; i < g.faces.size(); ++i) {
            if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
            auto s = moveFace(k, shape, body, g.faces[i], g.points[i], g.normals[i], g.m, cancel);
            if (!s) return failedOf("PRINT_FIT_FAILED", g.id, s.error());
            shape = *s;
        }
        out.changes.push_back({Change::Kind::Flat, g.id, g.hole, g.nominal, {g.target}});
    }
    for (const auto& g : holes) {
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        auto s = changeRadius(k, shape, g.c, g.a, g.uh, g.t0, g.t1, g.r, g.r2, true, cancel);
        if (!s) return failedOf("PRINT_FIT_FAILED", g.id, s.error());
        shape = *s;
        out.changes.push_back({Change::Kind::Hole, g.id, true, g.nominal, {2 * g.r2}});
    }
    for (const auto& g : targets.gears) {
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        if (offset >= PRINT_MIN_CHANGE) {
            auto s = gearThin(k, shape, g, offset, cancel);
            if (!s) return s.error();
            shape = *s;
        }
        out.changes.push_back({Change::Kind::Gear, g.feature, g.internal, g.d, {offset}});
    }
    for (size_t i = 0; i < threads.size(); ++i) {
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        const ThreadTarget& t = threads[i];
        const ThreadDiameters& dd = dims[i];
        auto s = threadTurns(k, shape, t, dd, cancel);
        if (!s) return s.error();
        shape = *s;
        out.changes.push_back({Change::Kind::Thread, t.feature, t.internal, t.d, {dd.major, dd.pitch, dd.minor}});
    }
    out.shape = shape;
    return out;
}

}
