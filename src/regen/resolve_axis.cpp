// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/resolve_axis.h"

#include "kernel/kernel_geometry.h"
#include "kernel/surface_axis.h"
#include "sketch/sketch.h"
#include "sketch/sketch3d.h"
#include "kernel/kernel_fwd.h"
#include "kernel/tolerances.h"
#include "regen/regen.h"

namespace construe::regen::detail {

namespace {

std::optional<RefAxis> lineAxis(Ctx& c, const Point3& a, const Point3& b, const AxisField& f, const std::string& sub) {
    if ((b - a).norm() < kernel::KERNEL_MIN_DIMENSION) {
        c.error(refGeometry(f.name, "not a sketch line"), sub);
        return std::nullopt;
    }
    return RefAxis{a, (b - a).normalized()};
}

std::optional<RefAxis> sketchLineAxis(Ctx& c, const PartState& in, const std::string& sk, const std::string& ent, const AxisField& f,
                                      const std::string& sub) {
    const doc::FeaturePtr sf = c.d.active().find(sk);
    auto it = in.sketches.find(sk);
    if (it != in.sketches.end() && it->second.space) {
        const sketch3d::Solution& sol = *it->second.space;
        for (const auto& cv : sol.curves)
            if (cv.id == ent) {
                if (cv.type == sketch3d::EntityType::Line) return lineAxis(c, cv.a, cv.b, f, sub);
                break;
            }
        if (std::none_of(sol.curves.begin(), sol.curves.end(), [&](const auto& cv) { return cv.id == ent; }) && !sol.points.count(ent)) {
            c.error(Error("REGEN_INPUT_ERROR").with("id", ent), sub);
            return std::nullopt;
        }
        c.error(refGeometry(f.name, "not a sketch line"), sub);
        return std::nullopt;
    }
    const sketch::Entity* e = sf && sf->sketchData() ? sf->sketchData()->findEntity(ent) : nullptr;
    if (it == in.sketches.end() || !e) {
        c.error(Error("REGEN_INPUT_ERROR").with("id", it == in.sketches.end() ? sk : ent), sub);
        return std::nullopt;
    }
    const SketchEntry& se = it->second;
    const auto& P = se.result.state.points;
    if (e->type == sketch::EntityType::Line) {
        if (!P.count(e->p1) || !P.count(e->p2)) {
            c.error(Error("REGEN_INPUT_ERROR").with("id", ent), sub);
            return std::nullopt;
        }
        return lineAxis(c, se.frame.toWorld(P.at(e->p1)), se.frame.toWorld(P.at(e->p2)), f, sub);
    }
    if (e->type == sketch::EntityType::Projected) {
        auto pj = se.projections.find(ent);
        if (pj == se.projections.end()) {
            c.error(Error("REGEN_INPUT_ERROR").with("id", ent), sub);
            return std::nullopt;
        }
        if (pj->second.kind == sketch::Projection::Kind::Line)
            return lineAxis(c, se.frame.toWorld(Point2(pj->second.x1, pj->second.y1)), se.frame.toWorld(Point2(pj->second.x2, pj->second.y2)), f, sub);
    }
    c.error(refGeometry(f.name, "not a sketch line"), sub);
    return std::nullopt;
}

}

std::optional<RefAxis> resolveAxis(Ctx& c, const PartState& part, const Json& r, const std::string& sub, const AxisField& f) {
    const PartState& in = refStateOf(part, r);
    auto unsupported = [&]() -> std::optional<RefAxis> {
        c.error(refGeometry(f.name, "unsupported axis"), sub);
        return std::nullopt;
    };
    auto allowed = [&](unsigned k) { return (f.kinds & k) != 0; };
    if (!r.is_object()) return unsupported();
    if (r.contains("datum")) {
        if (!allowed(AXIS_DATUM)) return unsupported();
        return RefAxis{Point3::Zero(), sketch::datumAxis(r["datum"].get<std::string>()).value_or(Vec3::UnitZ())};
    }
    if (r.contains("csys")) {
        if (!allowed(AXIS_CSYS)) return unsupported();
        const auto cs = csysRecord(c, in, r, sub);
        if (!cs) return std::nullopt;
        const auto dir = csysAxisDir(*cs, r.value("axis", std::string()));
        if (!dir) return unsupported();
        return RefAxis{cs->origin, dir->normalized()};
    }
    if (r.contains("curveTangent") && r["curveTangent"].is_object()) {
        if (!allowed(AXIS_CURVE)) return unsupported();
        const Json& t = r["curveTangent"];
        const auto cf = paramCurveRef(c, in, t.value("feature", std::string()), sub + "/curveTangent/feature");
        if (!cf) return std::nullopt;
        Point3 p;
        Vec3 d1, d2;
        if (!cf->eval(t.value("at", std::string()) == "end" ? cf->s1 : cf->s0, p, d1, d2) || d1.norm() <= 1e-12) {
            c.error(refGeometry(f.name, "curve degenerate"), sub);
            return std::nullopt;
        }
        return RefAxis{p, d1.normalized()};
    }
    if (r.contains("feature")) {
        if (!allowed(AXIS_FEATURE)) return unsupported();
        const std::string id = r["feature"];
        auto it = in.axes.find(id);
        if (it == in.axes.end()) {
            c.error(Error("REGEN_INPUT_ERROR").with("id", id), sub + "/feature");
            return std::nullopt;
        }
        return RefAxis{it->second.point, it->second.dir.normalized()};
    }
    if (r.contains("edge")) {
        if (!allowed(AXIS_EDGE | AXIS_CIRCLE_EDGE)) return unsupported();
        auto e = resolveOne(c, in, r["edge"].get<std::string>(), naming::EntityKind::Edge, sub + "/edge");
        if (!e) return std::nullopt;
        const auto& ee = in.names.edges.at(e->index);
        const auto cv = kernel::geometry(c.k).edgeCurve(in.bodies.at(ee.body).shape, ee.logical);
        if (allowed(AXIS_EDGE) && cv.kind == kernel::CurveInfo::Kind::Line && (cv.p2 - cv.p1).norm() > 0)
            return RefAxis{cv.p1, (cv.p2 - cv.p1).normalized()};
        if (allowed(AXIS_CIRCLE_EDGE))
            if (const auto ax = kernel::circleAxis(cv)) return RefAxis{ax->point, ax->dir};
        c.error(refGeometry(f.name, allowed(AXIS_CIRCLE_EDGE) ? "edge has no axis" : "edge not straight")
                    .with("ids", std::vector<std::string>{r["edge"].get<std::string>()}),
                sub + "/edge");
        return std::nullopt;
    }
    if (r.contains("face")) {
        if (!allowed(AXIS_FACE)) return unsupported();
        auto fr = resolveOne(c, in, r["face"].get<std::string>(), naming::EntityKind::Face, sub + "/face", SplitPolicy::SameSurface);
        if (!fr) return std::nullopt;
        const auto& fe = in.names.faces.at(fr->index);
        const auto si = kernel::geometry(c.k).faceSurface(in.bodies.at(fe.body).shape, fe.face);
        if (const auto ax = kernel::revolutionAxis(si)) return RefAxis{ax->point, ax->dir};
        c.error(refGeometry(f.name, kernel::noAxisDetail(si)).with("ids", std::vector<std::string>{r["face"].get<std::string>()}), sub + "/face");
        return std::nullopt;
    }
    if (r.contains("normal")) {
        if (!allowed(AXIS_NORMAL)) return unsupported();
        auto pl = refPlane(c, in, r["normal"], sub + "/normal");
        if (!pl) return std::nullopt;
        return RefAxis{pl->origin, pl->normal.normalized()};
    }
    if (r.contains("sketchLine")) {
        const Json& sl = r["sketchLine"];
        if (sl.is_string()) {
            if (!allowed(AXIS_PROFILE_LINE)) return unsupported();
            return sketchLineAxis(c, in, f.profileSketch, sl.get<std::string>(), f, sub + "/sketchLine");
        }
        if (!allowed(AXIS_SKETCH_LINE) || !sl.is_object()) return unsupported();
        return sketchLineAxis(c, in, sl.value("sketch", std::string()), sl.value("entity", std::string()), f, sub + "/sketchLine");
    }
    if (r.contains("revolveAxis")) {
        if (!allowed(AXIS_REVOLVE)) return unsupported();
        return revolveAxisOf(c, in, r["revolveAxis"].get<std::string>(), sub + "/revolveAxis");
    }
    return unsupported();
}

std::optional<RefAxis> revolveAxisOf(Ctx& c, const PartState& in, const std::string& id, const std::string& sub) {
    const doc::FeaturePtr f = c.d.active().find(id);
    const doc::RevolveData* rv = f ? f->revolve() : nullptr;
    if (!rv || !in.sketches.count(rv->sketch())) {
        c.error(Error("REGEN_INPUT_ERROR").with("id", id), sub);
        return std::nullopt;
    }
    Ctx inner{c.k, c.d, *f, std::string(), c.vars, c.units, c.cancel, {}, false};
    AxisField af = profileAxisField(rv->sketch());
    af.kinds &= ~unsigned(AXIS_REVOLVE);
    const auto ax = resolveAxis(inner, in, doc::revolveAxisJson(*rv), "/axis", af);
    if (!ax) {
        c.error(Error("REGEN_INPUT_ERROR").with("id", id), sub);
        return std::nullopt;
    }
    return ax;
}

}
