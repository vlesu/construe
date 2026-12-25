// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "kernel/kernel_face_copy.h"
#include "regen/eval_common.h"
#include "regen/resolve_axis.h"
#include "regen/thin_profile.h"
#include "kernel/algorithms.h"
#include "kernel/kernel_boolean.h"
#include "kernel/kernel_build.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_topology.h"
#include "kernel/solid_spec.h"
#include "kernel/tolerances.h"
#include "regen/regen.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>

namespace construe::regen {

namespace {
constexpr double REGEN_THIN_DRAFT_REL_TOL = 1e-9;
}

using namespace detail;

namespace {

constexpr double UP_TO_TOL = 1e-6;
constexpr double EXTRUDE_PARALLEL_TOL = 1e-7;
constexpr double UP_TO_SIDE_SIN = 1e-6;

struct UpToTarget {
    bool plane = false;
    Point3 q = Point3::Zero();
    Vec3 m = Vec3::UnitZ();
    kernel::Shape surface;
    std::vector<std::string> bases;
    std::optional<kernel::SurfaceInfo> face;
    kernel::Shape faceBody;
    Point3 facePoint = Point3::Zero();
    std::string faceBase;
    const approx::Surface3* param = nullptr;
};

struct RefLine {
    Point3 p;
    Vec3 u;
};

std::optional<UpToTarget> planeTarget(const Point3& q, const Vec3& m) {
    UpToTarget t;
    t.plane = true;
    t.q = q;
    t.m = m.normalized();
    return t;
}

std::optional<RefLine> upToLine(Ctx& c, const PartState& in, const std::string& name, const std::string& sub) {
    const auto ax = resolveAxis(c, in, Json{{"edge", name}}, sub, AxisField{AXIS_EDGE, "to", {}});
    if (!ax) return std::nullopt;
    return RefLine{ax->point, ax->dir};
}

std::optional<UpToTarget> upToTarget(Ctx& c, const PartState& in, const doc::ExtrudeData& x, const Vec3& n,
                                     const std::vector<kernel::Shape>& bounds) {
    if (x.endType() == "upToNext") {
        if (bounds.empty()) {
            c.error(Error("REGEN_UP_TO_NO_BODIES"), "/end");
            return std::nullopt;
        }
        std::vector<naming::InputNames> ins;
        std::vector<kernel::Shape> shapes;
        for (const auto& b : in.bodies) {
            shapes.push_back(b.shape);
            ins.push_back(inputOf(b.bases));
        }
        UpToTarget t;
        if (shapes.size() != bounds.size()) {
            t.surface = kernel::booleans(c.k).combine(bounds).shape;
            return t;
        }
        const kernel::OpResult comb = kernel::booleans(c.k).combine(shapes);
        std::vector<Error> nw;
        t.bases = naming::assignBases(naming::OpKind::Combine, c.f.id(), comb, ins, &nw);
        t.surface = comb.shape;
        return t;
    }
    const Json& to = x.upTo();
    auto geom = [&](const std::string& detail, const std::string& sub) {
        c.error(refGeometry("to", detail), sub);
        return std::nullopt;
    };
    if (!to.is_array() || to.empty() || to.size() > 2) return geom("refs do not define a plane", "/end/to");
    auto csysPlane = [](const Json& r) { return r.is_object() && r.contains("csys") && r.contains("plane"); };
    if (to.size() == 1 && csysPlane(to[0])) {
        const auto pl = refPlane(c, in, to[0], "/end/to/0");
        if (!pl) return std::nullopt;
        return planeTarget(pl->origin, pl->normal);
    }
    if (to.size() == 1) {
        const std::string sub = "/end/to/0";
        const auto tg = resolveTarget(c, in, to[0], sub);
        if (!tg) return std::nullopt;
        using TK = TargetGeom::Kind;
        switch (tg->kind) {
            case TK::Point: return planeTarget(tg->point, n);
            case TK::Line:
                if (std::abs(tg->dir.dot(n)) > EXTRUDE_PARALLEL_TOL) return geom("edge not parallel to sketch", sub + "/edge");
                return planeTarget(tg->point, n);
            case TK::Circle:
            case TK::PlanarCurve:
            case TK::Plane: return planeTarget(tg->point, tg->dir);
            case TK::Surface: {
                UpToTarget t;
                t.param = tg->param;
                return t;
            }
            case TK::Face: {
                UpToTarget t;
                t.face = tg->surface;
                t.faceBody = *tg->body;
                t.facePoint = tg->point;
                t.faceBase = tg->faceBase;
                t.surface = *tg->body;
                t.bases = *tg->bodyBases;
                if (tg->owned) {
                    const BBox3 fb = kernel::measure(c.k).bbox(*tg->body);
                    const double span = (fb.max() - fb.min()).norm();
                    const auto* fc = kernel::faceCopies(c.k);
                    auto prism = fc ? fc->facePrism(*tg->body, (x.reverse() ? -1.0 : 1.0) * n.normalized() * (4 * span + 1)) : Result<kernel::Shape>(Error("KERNEL_NOT_SUPPORTED").with("name", std::string("facePrism")));
                    if (prism) {
                        t.surface = *prism;
                        t.bases.assign(size_t(kernel::topology(c.k).counts(*prism).faces), tg->faceBase);
                    }
                }
                return t;
            }
        }
        return geom("refs do not define a plane", sub);
    }
    std::vector<RefLine> lines;
    std::vector<Point3> points;
    for (size_t i = 0; i < 2; ++i) {
        const Json& r = to[i];
        const std::string sub = "/end/to/" + std::to_string(i);
        if (csysPlane(r)) return geom("refs do not define a plane", sub);
        if (r.contains("edge")) {
            if (auto l = upToLine(c, in, r["edge"].get<std::string>(), sub)) lines.push_back(*l);
        } else if (r.contains("vertex") || r.contains("sketchPoint") || r.contains("csys") || r.contains("curvePoint") ||
                   (r.contains("datum") && r["datum"] == "origin") ||
                   (r.contains("feature") && r["feature"].is_string() && in.points.count(r["feature"].get<std::string>()))) {
            if (auto p = refPoint(c, in, r, sub)) points.push_back(*p);
        } else {
            return geom("refs do not define a plane", sub);
        }
    }
    if (c.hasError()) return std::nullopt;
    if (lines.empty()) return geom("refs do not define a plane", "/end/to");
    const RefLine& a = lines[0];
    Vec3 m;
    if (lines.size() == 2) {
        const RefLine& b = lines[1];
        m = a.u.cross(b.u);
        if (m.norm() <= EXTRUDE_PARALLEL_TOL) m = a.u.cross(b.p - a.p);
        else if (std::abs((b.p - a.p).dot(m.normalized())) > UP_TO_TOL) return geom("refs do not define a plane", "/end/to");
    } else {
        m = a.u.cross(points[0] - a.p);
    }
    if (m.norm() <= EXTRUDE_PARALLEL_TOL) return geom("refs do not define a plane", "/end/to");
    return planeTarget(a.p, m);
}

bool startComponents(Ctx& c, const kernel::OpResult& r, const std::vector<std::string>& bases, const Plane& F, const Vec3& d,
                     double endDepth, ToolBuild& out, bool& reachedEnd) {
    const Vec3 n = F.normal.normalized();
    std::vector<kernel::Shape> shapes;
    std::vector<naming::InputNames> ins;
    reachedEnd = false;
    for (const auto& b : split(c.k, r.shape, bases)) {
        bool start = false, end = false;
        const int nf = kernel::topology(c.k).counts(b.shape).faces;
        for (int f = 0; f < nf; ++f) {
            const auto si = kernel::geometry(c.k).faceSurface(b.shape, f);
            if (si.kind != kernel::SurfaceInfo::Kind::Plane || si.dir.normalized().cross(n).norm() > EXTRUDE_PARALLEL_TOL) continue;
            const double h = (si.point - F.origin).dot(d);
            if (std::abs(h) <= UP_TO_TOL) start = true;
            if (endDepth > 0 && std::abs(h - endDepth) <= UP_TO_TOL) end = true;
        }
        if (!start) continue;
        reachedEnd = reachedEnd || end;
        shapes.push_back(b.shape);
        ins.push_back(inputOf(b.bases));
    }
    if (shapes.empty()) return false;
    if (shapes.size() == 1) {
        out.shape = shapes[0];
        out.bases = ins[0].bases;
    } else {
        const kernel::OpResult comb = kernel::booleans(c.k).combine(shapes);
        std::vector<Error> nw;
        out.bases = naming::assignBases(naming::OpKind::Combine, c.f.id(), comb, ins, &nw);
        out.shape = comb.shape;
    }
    out.ok = !out.shape.null();
    return true;
}

std::optional<kernel::OpResult> upToBoolean(Ctx& c, kernel::BoolKind kind, const ToolBuild& prism, const kernel::Shape& target,
                                            const std::vector<std::string>& targetBases, std::vector<std::string>& bases) {
    auto r = kernel::booleans(c.k).boolean(kind, prism.shape, target, c.cancel);
    if (!r) {
        c.kernelError(r.error());
        return std::nullopt;
    }
    c.kernelWarnings(r->warnings);
    std::vector<Error> nw;
    bases = naming::assignBases(naming::OpKind::Boolean, c.f.id(), *r, {inputOf(prism.bases), inputOf(targetBases)}, &nw);
    for (auto& w : nw) c.warning(w);
    return *r;
}

std::optional<kernel::OpResult> surfaceSolid(Ctx& c, const kernel::SurfaceInfo& si0, const Point3& facePoint, const BBox3& cover,
                                             const std::string& surfaceBase, std::vector<std::string>& bases, double grow = 0) {
    using SK = kernel::SurfaceInfo::Kind;
    kernel::SurfaceInfo si = si0;
    if (si.kind == SK::Cylinder || si.kind == SK::Sphere) si.radius += grow;
    if (si.kind == SK::Torus) si.minorRadius += grow;
    const Vec3 a = si.dir.normalized();
    const double D = (cover.max() - cover.min()).norm();
    const double H = 4 * D + 2 * std::max(si.radius, si.minorRadius) + 2 * std::abs(grow) + 1;
    const Vec3 px = a.unitOrthogonal();
    auto seg = [](const std::string& id, const Point3& p1, const Point3& p2) {
        kernel::Segment3 s;
        s.id = id;
        s.kind = kernel::Segment3::Kind::Line;
        s.p1 = p1;
        s.p2 = p2;
        return s;
    };
    std::optional<kernel::OpResult> out;
    if (si.kind == SK::Cylinder) {
        if (si.radius <= 0) return std::nullopt;
        kernel::Profile pr;
        pr.plane.normal = a;
        pr.plane.origin = si.point + ((cover.center() - si.point).dot(a) - H) * a;
        pr.plane.x = px;
        pr.plane.y = a.cross(px);
        kernel::Segment3 cs;
        cs.id = "surf1";
        cs.kind = kernel::Segment3::Kind::Circle;
        cs.center = pr.plane.origin;
        cs.radius = si.radius;
        pr.outer.segments.push_back(cs);
        kernel::Extent e;
        e.kind = kernel::Extent::Kind::Blind;
        e.depth = 2 * H;
        auto r = kernel::build(c.k).extrude(pr, e, false, c.cancel);
        if (!r) return std::nullopt;
        out = *r;
    } else {
        kernel::Profile pr;
        pr.plane.x = a;
        pr.plane.y = px;
        pr.plane.normal = a.cross(px);
        pr.plane.origin = si.point;
        auto at = [&](double u, double v) { return pr.plane.toWorld(Point2(u, v)); };
        if (si.kind == SK::Sphere) {
            if (si.radius <= 0) return std::nullopt;
            for (int q = 0; q < 2; ++q) {
                kernel::Segment3 arc;
                arc.id = q == 0 ? "surf1" : "surf2";
                arc.kind = kernel::Segment3::Kind::Arc;
                arc.center = si.point;
                arc.radius = si.radius;
                arc.start = q == 0 ? at(si.radius, 0) : at(0, si.radius);
                arc.end = q == 0 ? at(0, si.radius) : at(-si.radius, 0);
                pr.outer.segments.push_back(arc);
            }
            pr.outer.segments.push_back(seg("axis1", at(-si.radius, 0), at(si.radius, 0)));
        } else if (si.kind == SK::Cone) {
            const double t = std::tan(si.halfAngle);
            if (!(si.halfAngle > 0) || !(si.halfAngle < std::numbers::pi / 2) || !std::isfinite(t)) return std::nullopt;
            const double side = (facePoint - si.point).dot(a) >= 0 ? 1.0 : -1.0;
            const double h = side * std::max(H, (cover.center() - si.point).dot(a) * side + H);
            const double u0 = -side * grow / std::sin(si.halfAngle);
            if (std::abs(u0) >= std::abs(h)) return std::nullopt;
            pr.outer.segments.push_back(seg("surf1", at(u0, 0), at(h, std::abs(h - u0) * t)));
            pr.outer.segments.push_back(seg("base1", at(h, std::abs(h - u0) * t), at(h, 0)));
            pr.outer.segments.push_back(seg("axis1", at(h, 0), at(u0, 0)));
        } else if (si.kind == SK::Torus) {
            if (!(si.minorRadius > 0) || si.radius <= si.minorRadius) return std::nullopt;
            kernel::Segment3 cs;
            cs.id = "surf1";
            cs.kind = kernel::Segment3::Kind::Circle;
            cs.center = at(0, si.radius);
            cs.radius = si.minorRadius;
            pr.outer.segments.push_back(cs);
        } else {
            return std::nullopt;
        }
        kernel::Axis ax;
        ax.origin = si.point;
        ax.direction = a;
        kernel::RevolveExtent re;
        re.kind = kernel::RevolveExtent::Kind::Full;
        auto r = kernel::build(c.k).revolve(pr, ax, re, c.cancel);
        if (!r) return std::nullopt;
        out = *r;
    }
    bases.clear();
    for (const auto& origins : out->history.faceOrigins) {
        bool onSurface = false;
        for (const auto& o : origins)
            onSurface = onSurface || (o.kind == kernel::Origin::Kind::Profile && (o.segment == "surf1" || o.segment == "surf2"));
        bases.push_back(onSurface && !surfaceBase.empty() ? surfaceBase : naming::upToBase(c.f.id(), onSurface));
    }
    return out;
}

}

template <class Build>
static bool upToTool(Ctx& c, const PartState& in, const PartState& st, const doc::ExtrudeData& x, const Plane& F, Build build,
                     ToolBuild& tool) {
    const Vec3 n = F.normal.normalized();
    const Vec3 d = x.reverse() ? Vec3(-n) : n;
    const std::vector<kernel::Shape> bounds = operationBounds(c, st);
    auto target = upToTarget(c, in, x, n, bounds);
    if (!target) return false;
    double offset = 0;
    if (x.endType() == "upTo" && !x.upToOffset().empty()) {
        const auto o = c.field(x.upToOffset(), expr::LENGTH, "/end/offset");
        if (!o) return false;
        offset = *o;
    }
    auto prismOf = [&](double L) {
        kernel::Extent e;
        e.kind = kernel::Extent::Kind::Blind;
        e.depth = L;
        return build(e);
    };
    auto behind = [&] {
        c.error(Error("REGEN_UP_TO_BEHIND"), "/end");
        return false;
    };
    bool reachedEnd = false;
    if (target->plane) {
        const Vec3 m = target->m;
        const double md = m.dot(d);
        if (std::abs(md) <= EXTRUDE_PARALLEL_TOL) {
            c.error(refGeometry("to", "plane parallel to direction"), "/end/to");
            return false;
        }
        const Vec3 mp = md > 0 ? m : Vec3(-m);
        const Point3 q = target->q - offset * mp;
        if (m.cross(n).norm() <= EXTRUDE_PARALLEL_TOL) {
            const double D = (q - F.origin).dot(d);
            if (D <= 0) return behind();
            tool = prismOf(D);
            return tool.ok;
        }
        const ToolBuild probe = prismOf(1.0);
        if (!probe.ok) return false;
        const BBox3 pb = kernel::measure(c.k).bbox(probe.shape);
        double tMax = -1e300;
        for (int k = 0; k < 8; ++k) {
            const Point3 ck = pb.corner(static_cast<BBox3::CornerType>(k));
            tMax = std::max(tMax, (q - ck).dot(m) / d.dot(m));
        }
        if (tMax <= 0) return behind();
        const double L = tMax + std::max(1.0, 0.1 * tMax);
        const ToolBuild prism = prismOf(L);
        if (!prism.ok) return false;
        const BBox3 b = kernel::measure(c.k).bbox(prism.shape);
        const double R = 2 * (b.max() - b.min()).norm() + 1;
        const Point3 bc = b.center();
        Plane hp;
        hp.normal = mp;
        hp.origin = bc - (bc - q).dot(mp) * mp;
        hp.x = (std::abs(mp.x()) < 0.9 ? Vec3::UnitX() : Vec3::UnitY()).cross(mp).normalized();
        hp.y = mp.cross(hp.x).normalized();
        kernel::Profile hprof;
        hprof.plane = hp;
        const Point2 sq[4] = {{-R, -R}, {R, -R}, {R, R}, {-R, R}};
        for (int i = 0; i < 4; ++i) {
            kernel::Segment3 s;
            s.id = "upto" + std::to_string(i);
            s.kind = kernel::Segment3::Kind::Line;
            s.p1 = hp.toWorld(sq[i]);
            s.p2 = hp.toWorld(sq[(i + 1) % 4]);
            hprof.outer.segments.push_back(s);
        }
        kernel::Extent he;
        he.kind = kernel::Extent::Kind::Blind;
        he.depth = 2 * R;
        auto h = kernel::build(c.k).extrude(hprof, he, false, c.cancel);
        if (!h) {
            c.kernelError(h.error());
            return false;
        }
        std::vector<std::string> hb;
        for (const auto& origins : h->history.faceOrigins) {
            bool cap = false;
            for (const auto& o : origins) cap = cap || (o.kind == kernel::Origin::Kind::Profile && o.role == kernel::ProfileRole::CapStart);
            hb.push_back(naming::upToBase(c.f.id(), cap));
        }
        std::vector<std::string> rb;
        auto r = upToBoolean(c, kernel::BoolKind::Subtract, prism, h->shape, hb, rb);
        if (!r) return false;
        if (!startComponents(c, *r, rb, F, d, 0, tool, reachedEnd)) return behind();
        return true;
    }
    auto badOffset = [&] {
        c.badValue("end.offset", offset, "/end/offset");
        return false;
    };
    if (offset != 0 && !target->face) return badOffset();
    if (target->param) {
        const approx::Surface3& sf = *target->param;
        double hMin = 1e300, hMax = -1e300;
        BBox3 pb;
        for (const auto& q : sf.P) {
            const double h = (q - F.origin).dot(d);
            hMin = std::min(hMin, h), hMax = std::max(hMax, h);
            pb.extend(q);
        }
        if (sf.P.empty() || hMax <= 0) return behind();
        const double diag = (pb.max() - pb.min()).norm();
        const double L = hMax + std::max(1.0, 0.1 * (hMax + diag));
        const ToolBuild prism = prismOf(L);
        if (!prism.ok) return false;
        const double sweep = L - std::min(hMin, 0.0) + 1.0;
        kernel::BSplineSurfaceSpec spec{sf.pu, sf.pv, sf.nu, sf.nv, sf.Uu, sf.Uv, sf.P};
        auto beyond = kernel::build(c.k).prismFromSurface(spec, sweep * d, c.cancel);
        if (!beyond) {
            c.kernelError(beyond.error());
            return false;
        }
        const int nf = kernel::topology(c.k).counts(*beyond).faces;
        int startFace = -1;
        double startH = 1e300;
        for (int fi = 0; fi < nf; ++fi) {
            const Point3 g = kernel::measure(c.k).faceCentroid(*beyond, fi);
            const Point3 q = kernel::geometry(c.k).closestPointOnFace(*beyond, fi, g);
            if (std::abs(kernel::geometry(c.k).faceNormalAt(*beyond, fi, q).normalized().dot(d)) <= UP_TO_SIDE_SIN) continue;
            const double h = (g - F.origin).dot(d);
            if (h < startH) startH = h, startFace = fi;
        }
        std::vector<std::string> sb;
        for (int fi = 0; fi < nf; ++fi) sb.push_back(naming::upToBase(c.f.id(), fi == startFace));
        std::vector<std::string> rb;
        auto r = upToBoolean(c, kernel::BoolKind::Subtract, prism, *beyond, sb, rb);
        if (!r) return false;
        if (!startComponents(c, *r, rb, F, d, L, tool, reachedEnd)) return behind();
        if (reachedEnd) {
            c.error(Error("REGEN_UP_TO_NOT_REACHED"), "/end");
            return false;
        }
        return true;
    }
    BBox3 cover;
    if (target->face) {
        const ToolBuild probe = prismOf(1.0);
        if (!probe.ok) return false;
        cover = kernel::measure(c.k).bbox(probe.shape);
        cover.extend(kernel::measure(c.k).bbox(target->faceBody));
        std::vector<std::string> sb;
        if (auto solid = surfaceSolid(c, *target->face, target->facePoint, cover, target->faceBase, sb)) {
            target->surface = solid->shape;
            target->bases = std::move(sb);
        } else if (offset != 0) {
            return badOffset();
        }
    }
    bool inside = false;
    auto upToSolid = [&](const kernel::Shape& S, const std::vector<std::string>& sb, bool sideKnown) {
        const double L = kernel::throughAllDepth(c.k, S, F.origin, d);
        const ToolBuild prism = prismOf(L);
        if (!prism.ok) return false;
        std::vector<std::string> rb;
        auto r = upToBoolean(c, inside ? kernel::BoolKind::Intersect : kernel::BoolKind::Subtract, prism, S, sb, rb);
        if (!r) return false;
        if (!startComponents(c, *r, rb, F, d, L, tool, reachedEnd)) {
            if (inside || sideKnown) return behind();
            inside = true;
            r = upToBoolean(c, kernel::BoolKind::Intersect, prism, S, sb, rb);
            if (!r) return false;
            if (!startComponents(c, *r, rb, F, d, L, tool, reachedEnd)) return behind();
        }
        return true;
    };
    if (!upToSolid(target->surface, target->bases, false)) return false;
    if (offset != 0) {
        std::vector<std::string> sb;
        auto solid = surfaceSolid(c, *target->face, target->facePoint, cover, target->faceBase, sb, inside ? -offset : offset);
        if (!solid) return badOffset();
        if (!upToSolid(solid->shape, sb, true)) return false;
    }
    if (reachedEnd) {
        c.error(Error("REGEN_UP_TO_NOT_REACHED"), "/end");
        return false;
    }
    return true;
}

static bool thinBands(Ctx& c, bool sheetPart, const SketchEntry& se, const std::string& sketch, const std::string& thickness,
                      const std::string& side, std::vector<kernel::Profile>& out) {
    if (sheetPart) {
        c.error(Error("REGEN_RIB_SHEET"));
        return false;
    }
    auto profileError = [&](const std::string& detail, const std::vector<std::string>& ids) {
        c.error(Error("REGEN_THIN_PROFILE").with("detail", detail).with("ids", ids), "/sketch");
        return false;
    };
    if (const auto skf = c.d.active().find(sketch); skf && skf->sketchData()) {
        std::vector<std::string> unsupported;
        for (const auto& e : skf->sketchData()->entities)
            if (!e.construction && (sketch::isSplineType(e.type) || sketch::isEllipseType(e.type))) unsupported.push_back(e.id);
        if (!unsupported.empty()) return profileError("curve", unsupported);
    }
    thin::Failure fl;
    const auto chains = thin::chainsOf(se.curves, se.frame, fl);
    if (!chains) return profileError(fl.detail, fl.ids);
    if (chains->empty()) return profileError("empty", {});
    const auto t = c.field(thickness, expr::LENGTH, "/thin/thickness");
    if (!t) return false;
    if (*t <= 0) {
        c.badValue("thin.thickness", *t, "/thin/thickness");
        return false;
    }
    const double left = side == "first" ? *t : side == "second" ? 0.0 : *t / 2;
    const double right = *t - left;
    for (const auto& ch : *chains) {
        auto band = thin::bandProfile(ch, left, right, se.frame, fl);
        if (!band) return profileError(fl.detail, fl.ids);
        out.push_back(*band);
    }
    return true;
}

namespace {

kernel::History composedHistory(const kernel::History& second, const std::vector<const kernel::History*>& ins) {
    kernel::History out;
    for (const auto& origins : second.faceOrigins) {
        std::vector<kernel::Origin> o;
        for (const auto& x : origins) {
            if (x.kind != kernel::Origin::Kind::FromFace) continue;
            const size_t op = size_t(x.input.operand), g = size_t(x.input.face);
            if (op < ins.size() && g < ins[op]->faceOrigins.size())
                for (const auto& y : ins[op]->faceOrigins[g]) o.push_back(y);
        }
        out.faceOrigins.push_back(std::move(o));
    }
    return out;
}

}

namespace detail {

kernel::Profile translatedProfile(kernel::Profile p, const Vec3& v) {
    if (v.isZero()) return p;
    p.plane.origin += v;
    auto loop = [&](kernel::Loop3& l) {
        for (auto& sg : l.segments) {
            sg.p1 += v;
            sg.p2 += v;
            sg.center += v;
            sg.start += v;
            sg.end += v;
            for (auto& q : sg.poles) q += v;
        }
    };
    loop(p.outer);
    for (auto& h : p.holes) loop(h);
    if (p.start) *p.start += v;
    return p;
}

}

EvalPtr RegenEngine::evalExtrude(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut, const doc::ExtrudeData* x) {
    [[maybe_unused]] const doc::Feature& f = c.f;
    const SketchEntry* se = detail::sketchOf(c, *input, x->sketch());
    if (!se) return finish(c, input);
    const bool upTo = x->endType() == "upTo" || x->endType() == "upToNext";
    const bool extended = !x->startFrom().is_null() || !x->startOffset().empty() || !x->end2Type().empty() || !x->draftAngle().empty() ||
                          !x->draft2Angle().empty();
    const Vec3 n = se->frame.normal.normalized();
    const Vec3 d1 = x->reverse() ? Vec3(-n) : n;
    Plane F = se->frame;
    if (!x->startFrom().is_null()) {
        const auto S = refPlane(c, *input, x->startFrom(), "/start/from");
        if (!S) return finish(c, input);
        const Vec3 m = S->normal.normalized();
        if (m.cross(n).norm() > EXTRUDE_PARALLEL_TOL) {
            c.error(Error("REGEN_EXTRUDE_START_NOT_PARALLEL"), "/start/from");
            return finish(c, input);
        }
        F.origin += (S->origin - F.origin).dot(n) * n;
    }
    if (!x->startOffset().empty()) {
        const auto o = c.field(x->startOffset(), expr::LENGTH, "/start/offset");
        if (!o) return finish(c, input);
        F.origin += *o * d1;
    }
    const Vec3 shift = F.origin - se->frame.origin;
    double draft = 0;
    if (!x->draftAngle().empty()) {
        const auto a = c.field(x->draftAngle(), expr::ANGLE, "/draft/angle");
        if (!a) return finish(c, input);
        if (!(*a > 0 && *a < PI / 2)) {
            c.badValue("draft.angle", *a, "/draft/angle");
            return finish(c, input);
        }
        draft = *a;
    }
    double draft2 = draft;
    bool outward2 = x->draftOutward();
    if (!x->draft2Angle().empty()) {
        if (x->end2Type().empty() || x->endType() == "symmetric" || x->endType() == "throughAllBoth") {
            c.badValue("draft2", "/draft2");
            return finish(c, input);
        }
        const auto a = c.field(x->draft2Angle(), expr::ANGLE, "/draft2/angle");
        if (!a) return finish(c, input);
        if (!(*a >= 0 && *a < PI / 2)) {
            c.badValue("draft2.angle", *a, "/draft2/angle");
            return finish(c, input);
        }
        draft2 = *a;
        outward2 = x->draft2Outward();
    }
    if (!x->end2Type().empty() && (x->endType() == "symmetric" || x->endType() == "throughAllBoth")) {
        c.badValue("end2.type", "/end2/type");
        return finish(c, input);
    }
    std::function<Result<kernel::OpResult>(const kernel::Profile&, const kernel::Extent&, bool, double, bool)> prism =
        [&](const kernel::Profile& p, const kernel::Extent& e, bool rev, double angle, bool outward) -> Result<kernel::OpResult> {
        if (angle <= 0) return kernel::build(k_).extrude(p, e, rev, c.cancel);
        if (e.kind == kernel::Extent::Kind::Symmetric || e.kind == kernel::Extent::Kind::ThroughAllBoth) {
            kernel::Extent half = e;
            half.kind = e.kind == kernel::Extent::Kind::Symmetric ? kernel::Extent::Kind::Blind : kernel::Extent::Kind::ThroughAll;
            if (e.kind == kernel::Extent::Kind::Symmetric) half.depth = e.depth / 2;
            auto a = prism(p, half, false, angle, outward);
            if (!a) return a;
            auto b = prism(p, half, true, angle, outward);
            if (!b) return b;
            auto u = kernel::booleans(k_).boolean(kernel::BoolKind::Union, a->shape, b->shape, c.cancel);
            if (!u) return u;
            kernel::OpResult out{u->shape, composedHistory(u->history, {&a->history, &b->history}), a->warnings};
            for (const auto& w : b->warnings) out.warnings.push_back(w);
            for (const auto& w : u->warnings) out.warnings.push_back(w);
            return out;
        }
        auto r = kernel::build(k_).extrude(p, e, rev, c.cancel);
        if (!r) return r;
        std::vector<int> sides;
        for (size_t i = 0; i < r->history.faceOrigins.size(); ++i)
            for (const auto& o : r->history.faceOrigins[i])
                if (o.kind == kernel::Origin::Kind::Profile && o.role == kernel::ProfileRole::Side) {
                    sides.push_back(int(i));
                    break;
                }
        const Vec3 d = rev ? Vec3(-n) : n;
        auto dr = kernel::build(k_).draft(r->shape, sides, p.plane.origin, outward ? Vec3(-d) : d, angle, c.cancel);
        if (!dr) return dr;
        kernel::OpResult out{dr->shape, composedHistory(dr->history, {&r->history}), r->warnings};
        for (const auto& w : dr->warnings) out.warnings.push_back(w);
        return out;
    };
    auto cachedPrism = [&](const kernel::Profile& p, const kernel::Extent& e, bool rev, double angle, bool outward) -> Result<kernel::OpResult> {
        if (e.kind != kernel::Extent::Kind::Blind && e.kind != kernel::Extent::Kind::Symmetric) return prism(p, e, rev, angle, outward);
        KeyBytes kb;
        kb.add(std::string_view("prism")).add(static_cast<long long>(REGEN_ALGO_VERSION));
        addProfile(kb, p);
        kb.add(static_cast<long long>(e.kind)).add(e.depth).add(static_cast<long long>(rev)).add(angle).add(static_cast<long long>(outward));
        kb.add(n.x()).add(n.y()).add(n.z());
        Error failed;
        auto r = subResult<kernel::OpResult>("prism", kb.hash(), [&]() -> std::shared_ptr<const kernel::OpResult> {
            auto x = prism(p, e, rev, angle, outward);
            if (!x) {
                failed = x.error();
                return nullptr;
            }
            return std::make_shared<const kernel::OpResult>(std::move(x.value()));
        });
        if (!r) return failed;
        return *r;
    };
    std::vector<kernel::Profile> bands;
    const bool thin = !x->thinThickness().empty();
    std::vector<const sketch::Region*> regions;
    if (thin) {
        if (!thinBands(c, sheetIntact(*input) && x->targets().empty(), *se, x->sketch(), x->thinThickness(), x->thinSide(), bands)) return finish(c, input);
        for (auto& b : bands) b = translatedProfile(b, shift);
    } else {
        regions = detail::selectRegions(c, *se, x->profiles(), x->sketch());
        if (regions.empty()) return finish(c, input);
        const bool sheetPart = !upTo && !extended && sheetIntact(*input) && x->targets().empty() && st->assemblyParts.empty();
        if (sheetPart) {
            bool handled = false;
            auto r = evalSheetExtrude(c, input, st, cancelledOut, x, *se, regions, handled);
            if (handled || cancelledOut) return r;
        }
    }
    auto makeFor = [&](bool rev, double angle, bool outward) {
        return [&, rev, angle, outward](const kernel::Extent& e) {
            if (!thin) return buildTool(c, regions, [&](const sketch::Region& r) { return cachedPrism(toKernelProfile(r, F), e, rev, angle, outward); });
            ToolBuild tb;
            std::vector<kernel::Shape> shapes;
            std::vector<std::vector<std::string>> bases;
            for (const auto& b : bands) {
                auto res = cachedPrism(b, e, rev, angle, outward);
                if (!res) {
                    c.kernelError(res.error());
                    return tb;
                }
                ToolBuild one = generatedTool(c, *res);
                bases.push_back(std::move(one.bases));
                shapes.push_back(one.shape);
            }
            if (shapes.empty() || !uniteTool(c, shapes, bases, tb)) return tb;
            tb.ok = !tb.shape.null();
            return tb;
        };
    };
    auto directionTool = [&](const doc::ExtrudeData& ex, double angle, bool outward, ToolBuild& tool, const char* anglePath) {
        const bool ut = ex.endType() == "upTo" || ex.endType() == "upToNext";
        if (ut) return upToTool(c, *input, *st, ex, F, makeFor(ex.reverse(), angle, outward), tool);
        ExtentOptions opt;
        opt.bothAllowed = x->operation() == "cut" || x->operation() == "intersect";
        const auto ext = resolveExtent(c, *st, ex.endType(), ex.depth(), opt);
        if (!ext) return false;
        if (thin && angle > 0 && !outward && (ext->kind == kernel::Extent::Kind::Blind || ext->kind == kernel::Extent::Kind::Symmetric)) {
            const auto tt = c.field(x->thinThickness(), expr::LENGTH, "/thin/thickness");
            if (tt && *tt > 0) {
                const double depth = ext->kind == kernel::Extent::Kind::Symmetric ? ext->depth / 2 : ext->depth;
                const double maxDepth = *tt / (2 * std::tan(angle));
                if (depth > maxDepth * (1 + REGEN_THIN_DRAFT_REL_TOL)) {
                    c.error(Error("REGEN_THIN_DRAFT_CLOSES")
                                .with("thickness", *tt)
                                .with("angle", angle * 180 / PI)
                                .with("depth", depth)
                                .with("maxDepth", maxDepth),
                            anglePath);
                    return false;
                }
            }
        }
        tool = makeFor(ex.reverse(), angle, outward)(*ext);
        return true;
    };
    if (x->endType() == "blind" && x->end2Type() == "blind" && x->draftAngle().empty() && x->draft2Angle().empty()) {
        ExtentOptions opt;
        const auto e1 = resolveExtent(c, *st, x->endType(), x->depth(), opt);
        if (!e1) return finish(c, input);
        const auto e2 = resolveExtent(c, *st, x->end2Type(), x->end2Depth(), opt);
        if (!e2) return finish(c, input);
        kernel::Extent both;
        both.kind = kernel::Extent::Kind::Blind;
        both.depth = e1->depth + e2->depth;
        const Vec3 v = -e2->depth * d1;
        F.origin += v;
        for (auto& b : bands) b = translatedProfile(b, v);
        ToolBuild one = makeFor(x->reverse(), 0, false)(both);
        F.origin -= v;
        for (auto& b : bands) b = translatedProfile(b, Vec3(-v));
        if (!one.ok) return fail(c, input, cancelledOut, one.shape);
        const std::string startCap = c.f.id() + ".cap(start)", endCap = c.f.id() + ".cap(end)";
        for (auto& b : one.bases)
            if (b == startCap) b = endCap;
        return commitTool(c, input, st, x->operation(), one, cancelledOut);
    }
    ToolBuild tool;
    if (!directionTool(*x, draft, x->draftOutward(), tool, "/draft/angle")) return upTo ? fail(c, input, cancelledOut, tool.shape) : finish(c, input);
    if (!x->end2Type().empty() && tool.ok) {
        doc::ExtrudeData x2 = *x;
        x2.reverse() = !x->reverse();
        x2.endType() = x->end2Type();
        x2.depth() = x->end2Depth();
        x2.upTo() = x->end2UpTo();
        x2.upToOffset() = x->end2Offset();
        ToolBuild tool2;
        if (!directionTool(x2, draft2, outward2, tool2, x->draft2Angle().empty() ? "/draft/angle" : "/draft2/angle")) return x2.endType() == "upTo" || x2.endType() == "upToNext" ? fail(c, input, cancelledOut, tool2.shape) : finish(c, input);
        if (!tool2.ok) return fail(c, input, cancelledOut, tool.shape);
        ToolBuild both;
        if (!uniteTool(c, {tool.shape, tool2.shape}, {tool.bases, tool2.bases}, both)) return fail(c, input, cancelledOut, tool.shape);
        both.ok = !both.shape.null();
        tool = both;
    }
    return commitTool(c, input, st, x->operation(), tool, cancelledOut);
}

namespace {

kernel::Profile rotatedProfile(kernel::Profile p, const kernel::Axis& axis, double angle) {
    const Eigen::AngleAxisd rot(angle, axis.direction.normalized());
    const Eigen::Matrix3d R = rot.toRotationMatrix();
    auto pt = [&](Point3& q) { q = axis.origin + R * (q - axis.origin); };
    auto vec = [&](Vec3& v) { v = R * v; };
    pt(p.plane.origin);
    vec(p.plane.x);
    vec(p.plane.y);
    vec(p.plane.normal);
    auto loop = [&](kernel::Loop3& l) {
        for (auto& sg : l.segments) {
            pt(sg.p1);
            pt(sg.p2);
            pt(sg.center);
            pt(sg.start);
            pt(sg.end);
            vec(sg.xDir);
            for (auto& q : sg.poles) pt(q);
        }
    };
    loop(p.outer);
    for (auto& h : p.holes) loop(h);
    if (p.start) pt(*p.start);
    return p;
}

}

EvalPtr RegenEngine::evalRevolve(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut, const doc::RevolveData* rv) {
    [[maybe_unused]] const doc::Feature& f = c.f;
    [[maybe_unused]] const doc::Document& d = c.d;
    const SketchEntry* se = detail::sketchOf(c, *input, rv->sketch());
    if (!se) return finish(c, input);
    const auto ra = resolveAxis(c, *input, doc::revolveAxisJson(*rv), "/axis", profileAxisField(rv->sketch()));
    if (!ra) return finish(c, input);
    const kernel::Axis axis{ra->point, ra->dir};
    const bool thin = !rv->thinThickness().empty();
    std::vector<kernel::Profile> bands;
    std::vector<const sketch::Region*> regions;
    if (thin) {
        if (!thinBands(c, sheetIntact(*input) && rv->targets().empty(), *se, rv->sketch(), rv->thinThickness(), rv->thinSide(), bands))
            return finish(c, input);
    } else {
        regions = detail::selectRegions(c, *se, rv->profiles(), rv->sketch());
        if (regions.empty()) return finish(c, input);
    }
    kernel::RevolveExtent ext;
    if (rv->angleType() == "full") {
        ext.kind = kernel::RevolveExtent::Kind::Full;
    } else {
        const auto a = c.field(rv->angleValue(), expr::ANGLE, "/angle/value");
        if (!a) return finish(c, input);
        if (*a <= 0 || *a > 2 * PI) {
            c.badValue("angle.value", *a, "/angle/value");
            return finish(c, input);
        }
        ext.kind = rv->angleType() == "symmetric" ? kernel::RevolveExtent::Kind::Symmetric : kernel::RevolveExtent::Kind::Angle;
        ext.value = *a;
    }
    kernel::Axis kAxis = axis;
    if (rv->reverse()) kAxis.direction = -kAxis.direction;
    double back = 0;
    if (rv->angleType() == "angle" && !rv->angleValue2().empty()) {
        const auto a2 = c.field(rv->angleValue2(), expr::ANGLE, "/angle/value2");
        if (!a2) return finish(c, input);
        if (*a2 <= 0 || ext.value + *a2 > 2 * PI + kernel::KERNEL_FULL_TURN_TOL) {
            c.badValue("angle.value2", *a2 <= 0 ? *a2 : ext.value + *a2, "/angle/value2");
            return finish(c, input);
        }
        back = *a2;
        ext.value += back;
    }
    auto turn = [&](kernel::Profile prof) {
        if (back > 0) prof = rotatedProfile(prof, kAxis, -back);
        return kernel::build(k_).revolve(prof, kAxis, ext, c.cancel);
    };
    if (thin) {
        ToolBuild tb;
        std::vector<kernel::Shape> shapes;
        std::vector<std::vector<std::string>> bases;
        for (const auto& b : bands) {
            auto res = turn(b);
            if (!res) {
                c.kernelError(res.error());
                return fail(c, input, cancelledOut, kernel::Shape{});
            }
            ToolBuild one = generatedTool(c, *res);
            bases.push_back(std::move(one.bases));
            shapes.push_back(one.shape);
        }
        if (shapes.empty() || !uniteTool(c, shapes, bases, tb)) return fail(c, input, cancelledOut, tb.shape);
        tb.ok = !tb.shape.null();
        return commitTool(c, input, st, rv->operation(), tb, cancelledOut);
    }
    const ToolBuild tool = buildTool(c, regions, [&](const sketch::Region& r) { return turn(toKernelProfile(r, se->frame)); });
    return commitTool(c, input, st, rv->operation(), tool, cancelledOut);
}

namespace detail {

std::optional<std::vector<double>> holeUpToDepths(Ctx& c, const PartState& in, const PartState& st, const Json& end,
                                                  const std::vector<Point3>& points, const Vec3& d, const Vec3& n) {
    doc::ExtrudeData x;
    x.endType() = end.value("type", std::string());
    if (end.contains("to")) x.upTo() = end["to"];
    if (end.contains("offset")) x.upToOffset() = end["offset"].get<std::string>();
    x.reverse() = d.dot(n) < 0;
    const std::vector<kernel::Shape> bounds = operationBounds(c, st);
    auto target = upToTarget(c, in, x, n, bounds);
    if (!target) return std::nullopt;
    double offset = 0;
    if (x.endType() == "upTo" && !x.upToOffset().empty()) {
        const auto o = c.field(x.upToOffset(), expr::LENGTH, "/end/offset");
        if (!o) return std::nullopt;
        offset = *o;
    }
    auto behind = [&] {
        c.error(Error("REGEN_UP_TO_BEHIND"), "/end");
        return std::nullopt;
    };
    auto notReached = [&] {
        c.error(Error("REGEN_UP_TO_NOT_REACHED"), "/end");
        return std::nullopt;
    };
    std::vector<double> out;
    if (target->plane) {
        const Vec3 m = target->m;
        const double md = m.dot(d);
        if (std::abs(md) <= EXTRUDE_PARALLEL_TOL) {
            c.error(refGeometry("to", "plane parallel to direction"), "/end/to");
            return std::nullopt;
        }
        const Vec3 mp = md > 0 ? m : Vec3(-m);
        const Point3 q = target->q - offset * mp;
        for (const Point3& P : points) {
            const double D = (q - P).dot(m) / md;
            if (D <= 0) return behind();
            out.push_back(D);
        }
        return out;
    }
    auto probe = [&](const Point3& P, double L) -> std::optional<kernel::Shape> {
        Plane pl;
        pl.origin = P;
        pl.x = d.unitOrthogonal();
        pl.y = d;
        pl.normal = pl.x.cross(pl.y);
        const Point2 q[4] = {{0, 0}, {HOLE_PROBE_RADIUS, 0}, {HOLE_PROBE_RADIUS, L}, {0, L}};
        kernel::Profile prof;
        prof.plane = pl;
        for (int i = 0; i < 4; ++i) {
            kernel::Segment3 sg;
            sg.id = "probe" + std::to_string(i);
            sg.kind = kernel::Segment3::Kind::Line;
            sg.p1 = pl.toWorld(q[i]);
            sg.p2 = pl.toWorld(q[(i + 1) % 4]);
            prof.outer.segments.push_back(sg);
        }
        auto r = kernel::build(c.k).revolve(prof, kernel::Axis{P, d}, kernel::RevolveExtent{kernel::RevolveExtent::Kind::Full, 0}, c.cancel);
        if (!r) {
            c.kernelError(r.error());
            return std::nullopt;
        }
        return r->shape;
    };
    struct Span {
        double t0 = 0, t1 = 0;
    };
    auto first = [&](const kernel::Shape& S, const Point3& P, kernel::BoolKind kind, double L, std::optional<Span>& span) {
        span.reset();
        const auto pr = probe(P, L);
        if (!pr) return false;
        auto r = kernel::booleans(c.k).boolean(kind, *pr, S, c.cancel);
        if (!r) {
            c.kernelError(r.error());
            return false;
        }
        std::vector<Span> spans;
        for (const auto& [piece, faces] : kernel::booleans(c.k).components(r->shape)) {
            (void)faces;
            Span sp{1e300, -1e300};
            const int nf = kernel::topology(c.k).counts(piece).faces;
            for (int fi = 0; fi < nf; ++fi) {
                const Point3 g = kernel::measure(c.k).faceCentroid(piece, fi);
                const Point3 on = kernel::geometry(c.k).closestPointOnFace(piece, fi, g);
                if (std::abs(kernel::geometry(c.k).faceNormalAt(piece, fi, on).normalized().dot(d)) <= UP_TO_SIDE_SIN) continue;
                const double t = (g - P).dot(d);
                sp.t0 = std::min(sp.t0, t), sp.t1 = std::max(sp.t1, t);
            }
            if (sp.t1 >= sp.t0) spans.push_back(sp);
        }
        std::sort(spans.begin(), spans.end(), [](const Span& a, const Span& b) { return a.t0 < b.t0; });
        for (const Span& sp : spans) {
            if (!span) span = sp;
            else if (sp.t0 <= span->t1 + UP_TO_TOL) span->t1 = std::max(span->t1, sp.t1);
            else break;
        }
        return true;
    };
    if (x.endType() == "upToNext") {
        const kernel::Shape S = kernel::booleans(c.k).combine(bounds).shape;
        for (const Point3& P : points) {
            const double L = kernel::throughAllDepth(c.k, S, P, d);
            std::optional<Span> sp;
            if (!first(S, P, kernel::BoolKind::Intersect, L, sp)) return std::nullopt;
            if (!sp) return notReached();
            if (sp->t1 <= 0) return behind();
            out.push_back(sp->t1);
        }
        return out;
    }
    auto badOffset = [&] {
        c.badValue("end.offset", offset, "/end/offset");
        return std::nullopt;
    };
    if (offset != 0 && !target->face) return badOffset();
    kernel::Shape S = target->surface;
    BBox3 cover;
    for (const Point3& P : points) cover.extend(P), cover.extend(P + d);
    if (target->param) {
        const approx::Surface3& sf = *target->param;
        double hMax = -1e300, hMin = 1e300;
        for (const auto& q : sf.P)
            for (const Point3& P : points) hMax = std::max(hMax, (q - P).dot(d)), hMin = std::min(hMin, (q - P).dot(d));
        if (sf.P.empty() || hMax <= 0) return behind();
        kernel::BSplineSurfaceSpec spec{sf.pu, sf.pv, sf.nu, sf.nv, sf.Uu, sf.Uv, sf.P};
        auto beyond = kernel::build(c.k).prismFromSurface(spec, (hMax - std::min(hMin, 0.0) + 1.0) * d, c.cancel);
        if (!beyond) {
            c.kernelError(beyond.error());
            return std::nullopt;
        }
        S = *beyond;
    } else if (target->face) {
        cover.extend(kernel::measure(c.k).bbox(target->faceBody));
        std::vector<std::string> sb;
        if (auto solid = surfaceSolid(c, *target->face, target->facePoint, cover, target->faceBase, sb)) S = solid->shape;
        else if (offset != 0) return badOffset();
    }
    std::map<int, kernel::Shape> grown;
    for (const Point3& P : points) {
        if (cancelled(c.cancel)) return std::nullopt;
        double L = kernel::throughAllDepth(c.k, S, P, d);
        std::optional<Span> sp;
        if (!first(S, P, kernel::BoolKind::Subtract, L, sp)) return std::nullopt;
        const bool inside = !sp || sp->t0 > UP_TO_TOL;
        const kernel::Shape* solid = &S;
        if (offset != 0) {
            const int sign = inside ? -1 : 1;
            if (!grown.count(sign)) {
                std::vector<std::string> sb;
                auto g = surfaceSolid(c, *target->face, target->facePoint, cover, target->faceBase, sb, sign * offset);
                if (!g) return badOffset();
                grown[sign] = g->shape;
            }
            solid = &grown[sign];
            L = kernel::throughAllDepth(c.k, *solid, P, d);
        }
        if (inside || offset != 0)
            if (!first(*solid, P, inside ? kernel::BoolKind::Intersect : kernel::BoolKind::Subtract, L, sp)) return std::nullopt;
        if (!sp || sp->t0 > UP_TO_TOL || sp->t1 <= 0) return behind();
        if (sp->t1 >= L - UP_TO_TOL) return notReached();
        out.push_back(sp->t1);
    }
    return out;
}

}

}
