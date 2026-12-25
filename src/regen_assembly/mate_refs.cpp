// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen_assembly/mate_detail.h"
#include "regen/assembly_model.h"

#include "regen/names.h"
#include "regen/part_queries.h"
#include "regen/refs.h"
#include "sketch/sketch.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_measure.h"
#include "kernel/tolerances.h"

#include <Eigen/Geometry>

#include <algorithm>

namespace construe::regen {

using namespace mate_detail;

std::optional<int> mateFace(const kernel::Kernel& k, const PartState& state, const std::string& name) {
    const auto r = resolveRef(k, state, name, naming::EntityKind::Face, SplitPolicy::SameSurface);
    if (r.fate != naming::RefFate::Resolved) return std::nullopt;
    return r.entities.front().index;
}

namespace {

Vec3 datumCircleNormal(const DatumSketch& ds, const std::string& ent) {
    const auto it = ds.normals.find(ent);
    return (it != ds.normals.end() ? it->second : ds.frame.normal).normalized();
}

Prim circlePrim(const Vec3& centre, const Vec3& normal, double r) {
    Prim p{Prim::Kind::Axis, centre, normal, r};
    p.surface = Prim::Surface::Circle;
    p.R = r;
    return p;
}

std::optional<Prim> freeCurvePrim(const std::shared_ptr<const kernel::GeometryEvaluator>& ev, const Motion3& place) {
    if (!ev) return std::nullopt;
    const double tm = (ev->lo[0] + ev->hi[0]) / 2;
    Point3 mid;
    std::array<Vec3, 2> d1;
    std::array<Vec3, 3> d2;
    if (!ev->eval(&tm, mid, d1, d2)) return std::nullopt;
    Prim p;
    p.p = place.apply(mid);
    p.surface = Prim::Surface::FreeCurve;
    p.freeform = std::make_shared<const MateFreeform>(MateFreeform{ev, place});
    return p;
}

std::optional<Prim> datumCurvePrim(const DatumSketch& ds, const std::string& ent, std::optional<Error>& err, const std::string& ref) {
    const auto it = ds.curves.find(ent);
    if (it == ds.curves.end()) return std::nullopt;
    auto p = freeCurvePrim(it->second.eval, it->second.place);
    if (!p) err = Error("ASM_MATE_BAD_REF").with("ref", ref);
    return p;
}

std::optional<Prim> primitiveOf(const kernel::Kernel& k, const PartState& state, const std::string& name, std::optional<Error>& err,
                                const std::string& ref) {
    if (const DerivedName dn = parseDerivedName(name); dn.kind != DerivedName::Kind::None) {
        const auto base = primitiveOf(k, state, dn.base, err, ref);
        if (!base) return std::nullopt;
        using Surf = Prim::Surface;
        const Surf sf = base->surface;
        const bool ok = dn.kind == DerivedName::Kind::Axis
                            ? (sf == Surf::Cylinder || sf == Surf::Cone || sf == Surf::Torus || sf == Surf::Revolution || sf == Surf::Circle)
                            : dn.kind == DerivedName::Kind::Center ? (sf == Surf::Sphere || sf == Surf::Torus || sf == Surf::Revolution)
                                                                   : sf == Surf::Cone;
        if (!ok) {
            err = Error("ASM_MATE_BAD_REF").with("ref", ref);
            if (dn.kind == DerivedName::Kind::Axis && sf == Surf::Sphere) err->with("detail", "sphere has no axis");
            return std::nullopt;
        }
        if (dn.kind == DerivedName::Kind::Axis) return Prim{Prim::Kind::Axis, base->p, base->w, 0};
        return Prim{Prim::Kind::Point, base->p, Vec3::UnitZ(), 0};
    }
    auto pn = naming::parse(name);
    if (!pn) return std::nullopt;
    int idx = -1;
    if (pn->kind == naming::EntityKind::Face) {
        const auto f = mateFace(k, state, name);
        if (!f) return std::nullopt;
        idx = *f;
    } else {
        const auto r = resolveRef(k, state, name, pn->kind, SplitPolicy::None);
        if (r.fate != naming::RefFate::Resolved) return std::nullopt;
        idx = r.entities.front().index;
    }
    Prim local;
    using Surf = Prim::Surface;
    if (pn->kind == naming::EntityKind::Face) {
        const auto& fe = state.names.faces.at(size_t(idx));
        const kernel::Shape& body = state.bodies.at(size_t(fe.body)).shape;
        const auto si = kernel::geometry(k).faceSurface(body, fe.face);
        using SK = kernel::SurfaceInfo::Kind;
        if (si.kind == SK::Plane) {
            const Point3 c = kernel::measure(k).faceCentroid(body, fe.face);
            local = {Prim::Kind::Plane, c, kernel::geometry(k).faceNormalAt(body, fe.face, c).normalized(), 0};
        } else if (si.kind == SK::Cylinder) {
            local = {Prim::Kind::Axis, si.point, si.dir.normalized(), si.radius};
            local.surface = Surf::Cylinder;
            local.R = si.radius;
        } else if (si.kind == SK::Cone) {
            local = {Prim::Kind::Axis, si.point, si.dir.normalized(), 0};
            local.surface = Surf::Cone;
            local.alpha = si.halfAngle;
        } else if (si.kind == SK::Sphere) {
            local = {Prim::Kind::Point, si.point, Vec3::UnitZ(), 0};
            local.surface = Surf::Sphere;
            local.R = si.radius;
        } else if (si.kind == SK::Torus) {
            local = {Prim::Kind::Axis, si.point, si.dir.normalized(), 0};
            local.surface = Surf::Torus;
            local.R = si.radius;
            local.rho = si.minorRadius;
        } else {
            auto ev = kernel::geometry(k).faceEvaluator(body, fe.face);
            if (!ev) {
                err = Error("ASM_MATE_BAD_REF").with("ref", ref);
                return std::nullopt;
            }
            if (si.kind == SK::Other && si.otherKind == "revolution") {
                local = {Prim::Kind::Axis, si.point, si.dir.normalized(), 0};
                local.surface = Surf::Revolution;
            } else {
                local = {Prim::Kind::Point, kernel::measure(k).faceCentroid(body, fe.face), Vec3::UnitZ(), 0};
                local.surface = Surf::Freeform;
            }
            local.freeform = std::make_shared<const MateFreeform>(MateFreeform{*ev, Motion3{}});
        }
        local.convex = si.convex;
    } else if (pn->kind == naming::EntityKind::Edge) {
        const auto& ee = state.names.edges.at(size_t(idx));
        const auto ci = kernel::geometry(k).edgeCurve(state.bodies.at(size_t(ee.body)).shape, ee.logical);
        if (ci.kind == kernel::CurveInfo::Kind::Line) local = {Prim::Kind::Line, ci.p1, (ci.p2 - ci.p1).normalized(), 0};
        else if (ci.kind == kernel::CurveInfo::Kind::Circle) {
            local = {Prim::Kind::Axis, ci.center, ci.axis.normalized(), 0};
            local.surface = Surf::Circle;
            local.R = ci.radius;
        } else {
            auto ev = kernel::geometry(k).edgeEvaluator(state.bodies.at(size_t(ee.body)).shape, ee.logical);
            Point3 mid = Point3::Zero();
            std::array<Vec3, 2> d1;
            std::array<Vec3, 3> d2;
            const double tm = ev ? ((*ev)->lo[0] + (*ev)->hi[0]) / 2 : 0.0;
            if (!ev || !(*ev)->eval(&tm, mid, d1, d2)) {
                err = Error("ASM_MATE_BAD_REF").with("ref", ref);
                return std::nullopt;
            }
            local = {Prim::Kind::Point, mid, Vec3::UnitZ(), 0};
            local.surface = Surf::FreeCurve;
            local.freeform = std::make_shared<const MateFreeform>(MateFreeform{*ev, Motion3{}});
        }
    } else {
        const auto& ve = state.names.vertices.at(size_t(idx));
        local = {Prim::Kind::Point, kernel::measure(k).vertexPoint(state.bodies.at(size_t(ve.body)).shape, ve.vertex), Vec3::UnitZ(), 0};
    }
    return local;
}

Prim csysPrim(const Plane& cs) {
    Prim p;
    p.p = cs.origin;
    p.w = cs.normal.normalized();
    p.frame = true;
    p.x = cs.x.normalized();
    return p;
}

std::optional<Prim> constructionPrimitive(const InstanceEntry& leaf, const std::string& name, std::optional<Error>& err, const std::string& ref) {
    const PartState& state = *leaf.state;
    if (name == "origin") return Prim{Prim::Kind::Point, Vec3::Zero(), Vec3::UnitZ(), 0};
    if (name.rfind("plane:", 0) == 0) {
        auto pl = sketch::datumPlane(name);
        if (!pl) return std::nullopt;
        return Prim{Prim::Kind::Plane, pl->origin, pl->normal, 0};
    }
    if (name.rfind("axis:", 0) == 0) {
        if (name != "axis:x" && name != "axis:y" && name != "axis:z") return std::nullopt;
        return Prim{Prim::Kind::Axis, Vec3::Zero(), sketch::datumAxis(name).value_or(Vec3::UnitZ()), 0};
    }
    if (auto it = state.planes.find(name); it != state.planes.end()) return Prim{Prim::Kind::Plane, it->second.origin, it->second.normal.normalized(), 0};
    if (auto it = state.axes.find(name); it != state.axes.end()) return Prim{Prim::Kind::Axis, it->second.point, it->second.dir.normalized(), 0};
    if (auto it = state.csys.find(name); it != state.csys.end()) return csysPrim(it->second);
    if (auto it = state.points.find(name); it != state.points.end()) {
        Prim p;
        p.p = it->second;
        return p;
    }
    for (const auto& g : state.gears)
        if (g.feature == name && g.form == "rack") {
            Prim p{Prim::Kind::Line, g.origin, g.dir.normalized(), 0};
            p.gear = std::make_shared<const GearEntry>(g);
            return p;
        } else if (g.feature == name) {
            Prim p{Prim::Kind::Axis, g.origin, g.dir.normalized(), g.internal ? -g.d / 2 : g.d / 2};
            p.gear = std::make_shared<const GearEntry>(g);
            p.teeth = g.teeth;
            p.surface = Prim::Surface::Cylinder;
            p.R = g.d / 2;
            p.convex = !g.internal;
            return p;
        }
    for (const auto& g : state.sprockets)
        if (g.feature == name) {
            Prim p{Prim::Kind::Axis, g.origin, g.dir.normalized(), g.dd / 2};
            p.teeth = g.teeth;
            p.surface = Prim::Surface::Cylinder;
            p.R = g.dd / 2;
            p.convex = true;
            return p;
        }
    for (const auto& g : state.pulleys)
        if (g.feature == name && !g.steps.empty()) {
            Prim p{Prim::Kind::Axis, g.origin + g.steps[0].offset * g.dir, g.dir.normalized(), g.steps[0].dp / 2};
            p.teeth = g.teeth;
            p.surface = Prim::Surface::Cylinder;
            p.R = g.steps[0].dp / 2;
            p.convex = true;
            return p;
        }
    const size_t colon = name.find(':');
    const auto sk = state.sketches.find(name.substr(0, colon));
    if (sk == state.sketches.end()) return std::nullopt;
    const Plane& fr = sk->second.frame;
    if (colon == std::string::npos) return Prim{Prim::Kind::Plane, fr.origin, fr.normal.normalized(), 0};
    const std::string ent = name.substr(colon + 1);
    const auto& P = sk->second.result.state.points;
    if (auto it = P.find(ent); it != P.end()) return Prim{Prim::Kind::Point, fr.toWorld(it->second), Vec3::UnitZ(), 0};
    if (!leaf.sketchEntities) return std::nullopt;
    const auto es = leaf.sketchEntities->find(sk->first);
    if (es == leaf.sketchEntities->end()) return std::nullopt;
    const auto en = es->second.find(ent);
    if (en == es->second.end()) return std::nullopt;
    const auto& v = en->second;
    for (size_t q = 1; q < v.size(); ++q)
        if (!P.count(v[q])) return std::nullopt;
    if (v[0] == "ellipse" || v[0] == "ellipseArc" || v[0] == "spline") {
        const SketchCurve3* c = nullptr;
        if (leaf.sketchCurves)
            if (const auto fs = leaf.sketchCurves->find(sk->first); fs != leaf.sketchCurves->end())
                if (const auto fc = fs->second.find(ent); fc != fs->second.end()) c = &fc->second;
        auto p = c ? freeCurvePrim(c->eval, c->place) : std::nullopt;
        if (!p) err = Error("ASM_MATE_BAD_REF").with("ref", ref);
        return p;
    }
    if (v[0] == "line") {
        const Point3 a = fr.toWorld(P.at(v[1])), b = fr.toWorld(P.at(v[2]));
        if ((b - a).norm() < kernel::KERNEL_MIN_DIMENSION) {
            err = Error("ASM_MATE_BAD_REF").with("ref", ref);
            return std::nullopt;
        }
        return Prim{Prim::Kind::Line, a, (b - a).normalized(), 0};
    }
    const auto& radii = sk->second.result.state.radii;
    const auto rit = radii.find(ent);
    const double r = rit != radii.end() ? rit->second : v[0] == "arc" ? (P.at(v[2]) - P.at(v[1])).norm() : 0;
    return circlePrim(fr.toWorld(P.at(v[1])), fr.normal.normalized(), r);
}

std::optional<Prim> nestedDatumPrimitive(const AssemblyState& st, const std::string& node, const std::string& name,
                                         std::optional<Error>& err, const std::string& ref) {
    const size_t colon = name.find(':');
    const std::string fid = name.substr(0, colon);
    for (const auto& d : st.datums) {
        if (d.node != node || d.id != fid) continue;
        if (d.kind == AssemblyDatum::Kind::Plane && colon == std::string::npos)
            return Prim{Prim::Kind::Plane, d.plane.origin, d.plane.normal.normalized(), 0};
        if (d.kind == AssemblyDatum::Kind::Axis && colon == std::string::npos) return Prim{Prim::Kind::Axis, d.point, d.dir.normalized(), 0};
        if (d.kind == AssemblyDatum::Kind::Point && colon == std::string::npos) return Prim{Prim::Kind::Point, d.point, Vec3::UnitZ(), 0};
        if (d.kind == AssemblyDatum::Kind::Csys && colon == std::string::npos) return csysPrim(d.plane);
        if (d.kind != AssemblyDatum::Kind::Sketch) return std::nullopt;
        const DatumSketch& ds = d.entities;
        if (colon == std::string::npos) return Prim{Prim::Kind::Plane, ds.frame.origin, ds.frame.normal.normalized(), 0};
        const std::string ent = name.substr(colon + 1);
        if (auto it = ds.points.find(ent); it != ds.points.end()) return Prim{Prim::Kind::Point, it->second, Vec3::UnitZ(), 0};
        if (auto it = ds.lines.find(ent); it != ds.lines.end()) {
            const Vec3 dl = it->second.second - it->second.first;
            if (dl.norm() < kernel::KERNEL_MIN_DIMENSION) {
                err = Error("ASM_MATE_BAD_REF").with("ref", ref);
                return std::nullopt;
            }
            return Prim{Prim::Kind::Line, it->second.first, dl.normalized(), 0};
        }
        if (auto it = ds.circles.find(ent); it != ds.circles.end()) return circlePrim(it->second.first, datumCircleNormal(ds, ent), it->second.second);
        return datumCurvePrim(ds, ent, err, ref);
    }
    return std::nullopt;
}

}

std::optional<std::string> mateRefUnit(const kernel::Kernel& k, const AssemblyState& st, const std::string& ref) {
    std::optional<Error> err;
    const auto r = resolveRef(k, st, ref, err);
    if (!r) return std::nullopt;
    return r->top;
}

std::string mateUnitOf(const AssemblyState& st, const std::string& path, const std::set<std::string>* rigid) {
    const std::string top = topInstanceOf(path);
    const auto* e = st.find(top);
    if (!e && top.size() > 2 && top.compare(0, 2, "ip") == 0) {
        for (size_t p = path.find('/'); p != std::string::npos; p = path.find('/', p + 1))
            if (st.find(path.substr(0, p))) return path.substr(0, p);
        return st.find(path) ? path : top;
    }
    if (path == top || !e || !e->flex || (rigid && rigid->count(top))) return top;
    const std::string rel = path.substr(top.size() + 1);
    std::string best;
    for (const auto& u : e->flex->flexUnits)
        if ((rel == u || rel.rfind(u + "/", 0) == 0) && u.size() > best.size()) best = u;
    return best.empty() ? top : top + "/" + best;
}

namespace {

std::optional<Ref> resolveRefIn(const kernel::Kernel& k, const AssemblyState& st, const std::string& ref, std::optional<Error>& err,
                                const std::set<std::string>* rigid) {
    Ref out;
    if (ref == "origin") {
        out.prim.kind = Prim::Kind::Point;
        return out;
    }
    if (ref.rfind("plane:", 0) == 0) {
        auto pl = sketch::datumPlane(ref);
        if (!pl) return std::nullopt;
        out.prim = {Prim::Kind::Plane, pl->origin, pl->normal, 0};
        return out;
    }
    if (ref.rfind("axis:", 0) == 0) {
        const Vec3 d = sketch::datumAxis(ref).value_or(Vec3::UnitZ());
        out.prim = {Prim::Kind::Axis, Vec3::Zero(), d, 0};
        return out;
    }
    const AssemblyRef ar = parseAssemblyRef(st, ref);
    if (ar.kind == AssemblyRef::Kind::Own) {
        if (auto it = st.datumPlanes.find(ref); it != st.datumPlanes.end()) {
            out.prim = {Prim::Kind::Plane, it->second.origin, it->second.normal, 0};
            return out;
        }
        if (auto it = st.datumAxes.find(ref); it != st.datumAxes.end()) {
            out.prim = {Prim::Kind::Axis, it->second.first, it->second.second.normalized(), 0};
            return out;
        }
        if (auto it = st.datumPoints.find(ref); it != st.datumPoints.end()) {
            out.prim = Prim{};
            out.prim.p = it->second;
            return out;
        }
        if (auto it = st.datumCsys.find(ref); it != st.datumCsys.end()) {
            out.prim = csysPrim(it->second);
            return out;
        }
        const size_t colon = ref.find(':');
        auto sk = st.datumSketches.find(ref.substr(0, colon));
        if (sk == st.datumSketches.end()) return std::nullopt;
        const DatumSketch& ds = sk->second;
        if (colon == std::string::npos) {
            out.prim = {Prim::Kind::Plane, ds.frame.origin, ds.frame.normal.normalized(), 0};
            return out;
        }
        const std::string ent = ref.substr(colon + 1);
        if (auto it = ds.points.find(ent); it != ds.points.end()) {
            out.prim = {Prim::Kind::Point, it->second, Vec3::UnitZ(), 0};
            return out;
        }
        if (auto it = ds.lines.find(ent); it != ds.lines.end()) {
            const Vec3 d = it->second.second - it->second.first;
            if (d.norm() < kernel::KERNEL_MIN_DIMENSION) {
                err = Error("ASM_MATE_BAD_REF").with("ref", ref);
                return std::nullopt;
            }
            out.prim = {Prim::Kind::Line, it->second.first, d.normalized(), 0};
            return out;
        }
        if (auto it = ds.circles.find(ent); it != ds.circles.end()) {
            out.prim = circlePrim(it->second.first, datumCircleNormal(ds, ent), it->second.second);
            return out;
        }
        auto fc = datumCurvePrim(ds, ent, err, ref);
        if (!fc) return std::nullopt;
        out.prim = *fc;
        return out;
    }
    if (ar.kind == AssemblyRef::Kind::Invalid) return std::nullopt;
    const InstanceEntry* leaf = ar.entry;
    std::optional<Prim> local;
    if (ar.kind == AssemblyRef::Kind::Nested) {
        local = nestedDatumPrimitive(st, ar.path, ar.leaf, err, ref);
        if (!local) return std::nullopt;
    }
    const std::string top = mateUnitOf(st, leaf->path, rigid);
    const auto* topEntry = st.find(top);
    if (!topEntry) return std::nullopt;
    if (!local)
        local = ar.construction ? constructionPrimitive(*leaf, ar.leaf, err, ref) : primitiveOf(k, *leaf->state, ar.leaf, err, ref);
    if (!local) return std::nullopt;
    const Motion3 rel = inverse(topEntry->world) * leaf->world;
    out.top = top;
    out.prim = movedPrimitive(*local, rel);
    out.leaf = leaf->path;
    out.local = *local;
    return out;
}

}

namespace mate_detail {

std::optional<Ref> resolveRef(const kernel::Kernel& k, const AssemblyState& st, const std::string& ref, std::optional<Error>& err,
                              const std::set<std::string>* rigid) {
    auto r = resolveRefIn(k, st, ref, err, rigid);
    if (r && r->top.empty()) r->local = r->prim;
    return r;
}

std::optional<Ref> resolveCamRef(const kernel::Kernel& k, const AssemblyState& st, const std::string& ref, std::optional<Error>& err,
                                 const std::set<std::string>* rigid) {
    auto r = resolveRef(k, st, ref, err, rigid);
    if (!r) return r;
    const InstanceEntry* leaf = r->leaf.empty() ? nullptr : st.find(r->leaf);
    const auto* topEntry = r->top.empty() ? nullptr : st.find(r->top);
    std::optional<int> face;
    if (leaf && leaf->state && topEntry && ref.size() > r->leaf.size() + 1 && ref.compare(0, r->leaf.size() + 1, r->leaf + "/") == 0) {
        const std::string name = ref.substr(r->leaf.size() + 1);
        if (auto pn = naming::parse(name); pn && pn->kind == naming::EntityKind::Face) face = mateFace(k, *leaf->state, name);
    }
    if (!face) {
        err = Error("ASM_MATE_BAD_REF").with("ref", ref);
        return std::nullopt;
    }
    const auto& fe = leaf->state->names.faces.at(size_t(*face));
    auto local = camChainPrim(k, leaf->state->bodies.at(size_t(fe.body)).shape, fe.face, err, ref);
    if (!local) return std::nullopt;
    r->local = *local;
    r->prim = movedPrimitive(*local, inverse(topEntry->world) * leaf->world);
    return r;
}

}

MateSideKind mateSideKind(const kernel::Kernel& k, const AssemblyState& st, const std::string& type, const std::array<std::string, 2>& refs,
                          const MateRefModes& modes, const MateOptions& o) {
    std::optional<Error> err;
    const auto a = resolveRef(k, st, refs[0], err);
    const auto b = a ? resolveRef(k, st, refs[1], err) : std::nullopt;
    if (!a || !b) return MateSideKind::None;
    if (!mateReadingSupported(type, a->prim, modes[0], b->prim, modes[1])) return MateSideKind::None;
    if (const GeneralPair gp = generalPair(type, a->prim, modes[0], b->prim, modes[1]); gp.general)
        return gp.usesSide ? MateSideKind::Side : MateSideKind::None;
    if (const DistPair dp = distancePair(type, a->prim, modes[0], b->prim, modes[1], o); dp.handled) {
        if (!dp.supported) return MateSideKind::None;
        return dp.usesSide ? MateSideKind::Side : dp.turn ? MateSideKind::Turn : MateSideKind::None;
    }
    if (a->prim.kind == Prim::Kind::Point || b->prim.kind == Prim::Kind::Point) return MateSideKind::None;
    if (type == "angle" || type == "parallel") return MateSideKind::Turn;
    if (type == "coincident" && ((mateRefHasMode(type, a->prim) && modes[0] == "surface") || (mateRefHasMode(type, b->prim) && modes[1] == "surface")))
        return coincidentHasSide(a->prim, modes[0], b->prim, modes[1]) ? MateSideKind::Turn : MateSideKind::None;
    const auto axial = [](Prim::Kind kk) { return kk == Prim::Kind::Axis || kk == Prim::Kind::Line; };
    const bool planes = a->prim.kind == Prim::Kind::Plane && b->prim.kind == Prim::Kind::Plane;
    using Surf = Prim::Surface;
    const auto generalPrim = [](const Prim& p) { return p.surface == Surf::Freeform || p.surface == Surf::FreeCurve || p.frame; };
    if (type == "symmetric" || type == "width") {
        if (generalPrim(a->prim) || generalPrim(b->prim)) return MateSideKind::None;
        if (type == "width") return b->prim.kind == Prim::Kind::Plane || axial(b->prim.kind) ? MateSideKind::Turn : MateSideKind::None;
        return planes || (axial(a->prim.kind) && axial(b->prim.kind)) ? MateSideKind::Turn : MateSideKind::None;
    }
    return (type == "coincident" || type == "concentric") && (planes || (axial(a->prim.kind) && axial(b->prim.kind))) ? MateSideKind::Turn
                                                                                                                     : MateSideKind::None;
}

bool mateSideInsideOutside(const kernel::Kernel& k, const AssemblyState& st, const std::string& type, const std::array<std::string, 2>& refs,
                           const MateRefModes& modes, const MateOptions& o) {
    std::optional<Error> err;
    const auto a = resolveRef(k, st, refs[0], err);
    const auto b = a ? resolveRef(k, st, refs[1], err) : std::nullopt;
    if (!a || !b) return false;
    if (generalPair(type, a->prim, modes[0], b->prim, modes[1]).general) return false;
    const DistPair dp = distancePair(type, a->prim, modes[0], b->prim, modes[1], o);
    return dp.handled && dp.supported && dp.insideOutside;
}

bool mateHasSide(const kernel::Kernel& k, const AssemblyState& st, const std::string& type, const std::array<std::string, 2>& refs,
                 const MateRefModes& modes, const MateOptions& o) {
    return mateSideKind(k, st, type, refs, modes, o) != MateSideKind::None;
}

std::optional<int> mateCurrentSide(const kernel::Kernel& k, const AssemblyState& st, const std::string& type, const std::array<std::string, 2>& refs,
                                   const MateRefModes& modes, const MateOptions& o) {
    auto a = worldMatePrimitive(k, st, refs[0]);
    auto b = a ? worldMatePrimitive(k, st, refs[1]) : std::nullopt;
    if (!a || !b || !mateReadingSupported(type, *a, modes[0], *b, modes[1])) return std::nullopt;
    if (const GeneralPair gp = generalPair(type, *a, modes[0], *b, modes[1]); gp.general) {
        if (!gp.usesSide) return std::nullopt;
        const auto sv = generalSideValue(type, *a, modes[0], *b, modes[1]);
        return sv ? std::optional<int>(sv->first) : std::nullopt;
    }
    if (const DistPair dp = distancePair(type, *a, modes[0], *b, modes[1], o); !dp.usesSide && !dp.planes) return std::nullopt;
    const auto sv = distanceSideValue(type, *a, modes[0], *b, modes[1], o);
    if (!sv) return std::nullopt;
    return sv->first;
}

MateOptionsOffered mateOptionsOffered(const kernel::Kernel& k, const AssemblyState& st, const std::string& type,
                                      const std::array<std::string, 2>& refs, const MateRefModes& modes) {
    std::optional<Error> err;
    const auto a = resolveRef(k, st, refs[0], err);
    const auto b = a ? resolveRef(k, st, refs[1], err) : std::nullopt;
    if (!a || !b) return {};
    if (generalPair(type, a->prim, modes[0], b->prim, modes[1]).general) return {};
    const DistPair dp = distancePair(type, a->prim, modes[0], b->prim, modes[1], {});
    if (!dp.supported) return {};
    return {dp.nonParallelOption, dp.contactOption};
}

std::optional<double> mateCurrentValue(const kernel::Kernel& k, const AssemblyState& st, const std::string& type,
                                       const std::array<std::string, 2>& refs, const MateRefModes& modes, const MateOptions& o) {
    auto a = worldMatePrimitive(k, st, refs[0]);
    auto b = a ? worldMatePrimitive(k, st, refs[1]) : std::nullopt;
    if (!a || !b || !mateReadingSupported(type, *a, modes[0], *b, modes[1])) return std::nullopt;
    if (type == "angle") {
        if (a->kind == Prim::Kind::Point || b->kind == Prim::Kind::Point) return std::nullopt;
        return std::acos(std::clamp(a->w.normalized().dot(b->w.normalized()), -1.0, 1.0));
    }
    if (type != "distance") return std::nullopt;
    if (generalPair(type, *a, modes[0], *b, modes[1]).general) {
        const auto sv = generalSideValue(type, *a, modes[0], *b, modes[1]);
        return sv ? std::optional<double>(sv->second) : std::nullopt;
    }
    const auto sv = distanceSideValue(type, *a, modes[0], *b, modes[1], o);
    if (!sv) return std::nullopt;
    return sv->second;
}

std::optional<std::pair<std::string, Motion3>> mateTurn(const kernel::Kernel& k, const AssemblyState& st, const std::string& type,
                                                        const std::array<std::string, 2>& refs, const MateRefModes& modes, const MateOptions& o) {
    if (mateSideKind(k, st, type, refs, modes, o) != MateSideKind::Turn) return std::nullopt;
    std::optional<Error> err;
    std::optional<Ref> rs[2];
    const InstanceEntry* es[2] = {nullptr, nullptr};
    for (const int side : {1, 0}) {
        rs[side] = resolveRef(k, st, refs[size_t(side)], err);
        es[side] = rs[side] && !rs[side]->top.empty() ? st.find(rs[side]->top) : nullptr;
    }
    int pick = -1;
    for (const bool needMove : {true, false})
        for (const int side : {1, 0})
            if (pick < 0 && es[side] && !es[side]->fixed && (!needMove || es[side]->freeDof != 0)) pick = side;
    if (pick < 0) return std::nullopt;
    const Ref& r = *rs[pick];
    const InstanceEntry* e = es[pick];
    const Vec3 p = e->world.apply(r.prim.p), w = e->world.applyDir(r.prim.w).normalized();
    const Eigen::Matrix3d R = Eigen::AngleAxisd(PI, orthoPair(w).first).toRotationMatrix();
    return std::make_pair(e->path, Motion3{R, p - R * p} * e->world);
}

MateRefModes mateDefaultRefModes(const kernel::Kernel& k, const AssemblyState& st, const std::string& type, const std::array<std::string, 2>& refs) {
    std::optional<Error> err;
    const auto a = resolveRef(k, st, refs[0], err);
    const auto b = a ? resolveRef(k, st, refs[1], err) : std::nullopt;
    if (!a || !b) return MATE_AXIS_MODES;
    const bool ha = mateRefHasMode(type, a->prim), hb = mateRefHasMode(type, b->prim);
    const std::string sa = ha ? "surface" : "axis", sb = hb ? "surface" : "axis";
    for (const MateRefModes& m : {MateRefModes{sa, sb}, MateRefModes{sa, "axis"}, MateRefModes{"axis", sb}})
        if (mateReadingSupported(type, a->prim, m[0], b->prim, m[1])) return m;
    return MATE_AXIS_MODES;
}

std::optional<MatePrimitive> partPrimitive(const kernel::Kernel& k, const PartState& st, const std::string& name) {
    std::optional<Error> e;
    return primitiveOf(k, st, name, e, name);
}

std::optional<std::pair<std::string, MatePrimitive>> matePrimitive(const kernel::Kernel& k, const AssemblyState& st, const std::string& ref) {
    std::optional<Error> e;
    auto r = resolveRef(k, st, ref, e);
    if (!r) return std::nullopt;
    return std::make_pair(r->top, r->prim);
}

std::optional<MatePrimitive> worldMatePrimitive(const kernel::Kernel& k, const AssemblyState& st, const std::string& ref) {
    std::optional<Error> e;
    auto r = resolveRef(k, st, ref, e);
    if (!r) return std::nullopt;
    if (r->top.empty()) return r->prim;
    return movedPrimitive(r->prim, st.find(r->top)->world);
}

doc::Element explodedMateElement(const doc::Element& asmEl) {
    doc::Element el = asmEl;
    if (const doc::Exploded* x = el.explodedView())
        for (auto& m : el.mates())
            if (std::find(x->suppressedMates().begin(), x->suppressedMates().end(), m.id()) != x->suppressedMates().end()) m.suppressed() = true;
    return el;
}

std::optional<std::array<double, 7>> mateRelative(const kernel::Kernel& k, const AssemblyState& st, const std::string& refA, const std::string& refB) {
    std::optional<Error> e;
    auto a = resolveRef(k, st, refA, e), b = resolveRef(k, st, refB, e);
    if (!a || !b) return std::nullopt;
    const Motion3 Ma = a->top.empty() ? Motion3{} : st.find(a->top)->world;
    const Motion3 Mb = b->top.empty() ? Motion3{} : st.find(b->top)->world;
    const Motion3 rel = inverse(Ma) * Mb;
    const Eigen::Quaterniond q(rel.R);
    return std::array<double, 7>{q.w(), q.x(), q.y(), q.z(), rel.t.x(), rel.t.y(), rel.t.z()};
}

std::optional<std::array<double, 2>> mateScrewAngles(const kernel::Kernel& k, const AssemblyState& st, const std::string& refA, const std::string& refB) {
    std::optional<Error> e;
    auto a = resolveRef(k, st, refA, e), b = a ? resolveRef(k, st, refB, e) : std::nullopt;
    auto axial = [](const Prim& p) { return p.kind == Prim::Kind::Axis || p.kind == Prim::Kind::Line; };
    if (!a || !b || !axial(a->prim) || !axial(b->prim)) return std::nullopt;
    auto world = [&](const Ref& r, const Vec3& v, bool dir) {
        const Motion3 M = r.top.empty() ? Motion3{} : st.find(r.top)->world;
        return vec(dir ? Vec3(M.applyDir(v)) : Vec3(M.apply(v)));
    };
    const V PA = world(*a, a->prim.p, false), WA = world(*a, a->prim.w.normalized(), true), UA = world(*a, rimReference(a->prim.w), true);
    const V PB = world(*b, b->prim.p, false), UB = world(*b, rimReference(b->prim.w), true);
    const auto g = screwAnglesD(PA, WA, UA, PB, UB);
    return std::array<double, 2>{g[0].v, g[1].v};
}

std::optional<std::array<double, 2>> mateGearAngles(const kernel::Kernel& k, const AssemblyState& st, const std::string& refA, const std::string& refB) {
    std::optional<Error> e;
    auto a = resolveRef(k, st, refA, e), b = a ? resolveRef(k, st, refB, e) : std::nullopt;
    if (!a || !b || a->prim.kind != Prim::Kind::Axis || b->prim.kind != Prim::Kind::Axis || a->prim.teeth <= 0 || b->prim.teeth <= 0 ||
        (a->prim.r < 0 && b->prim.r < 0))
        return std::nullopt;
    auto world = [&](const Ref& r, const Vec3& v, bool dir) {
        const Motion3 M = r.top.empty() ? Motion3{} : st.find(r.top)->world;
        return vec(dir ? Vec3(M.applyDir(v)) : Vec3(M.apply(v)));
    };
    const V PA = world(*a, a->prim.p, false), WA = world(*a, a->prim.w.normalized(), true), UA = world(*a, rimReference(a->prim.w), true);
    const V PB = world(*b, b->prim.p, false), UB = world(*b, rimReference(b->prim.w), true);
    const auto g = gearAnglesD(PA, WA, UA, PB, UB);
    return std::array<double, 2>{g[0].v, g[1].v};
}

}
