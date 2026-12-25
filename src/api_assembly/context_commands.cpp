// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api/core.h"
#include "api/theme_host.h"
#include "api_assembly/assembly.h"

#include "api/body_mesh.h"

#include "api/errors.h"
#include "base_util/number_format.h"
#include "regen/assembly_model.h"
#include "regen/part_model.h"
#include "regen/refs.h"
#include "regen/names.h"
#include "regen/tables.h"
#include "regen/results.h"
#include "regen/part_queries.h"
#include "regen_assembly/assembly_solve.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_exchange.h"
#include "kernel/kernel_face_copy.h"
#include "regen/rebuild.h"
#include "regen/public_constants.h"
#include "regen/connections.h"
#include "regen/frame_profile.h"
#include "doc/document_io.h"

#include <Eigen/Geometry>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace construe::api {

Result<Json> AssemblyApi::insertPartInContext() {
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (auto s = self().requireAssembly(); !s) return s.error();
    self().syncAssemblyPositions();
    doc::Document nd = self().doc();
    const std::string asmId = nd.active().id();
    doc::Element p;
    p.id() = doc::allocate(nd, doc::IdKind::Element);
    p.name() = doc::defaultElementName(nd, "part");
    doc::Instance in;
    in.id() = doc::allocate(nd, doc::IdKind::Instance);
    in.name() = p.name() + " <1>";
    in.refElement() = p.id();
    in.fixed() = true;
    p.context() = doc::PartContext();
    p.context()->assembly() = asmId;
    p.context()->instance() = in.id();
    const std::string pid = p.id(), iid = in.id();
    nd.elements().push_back(std::move(p));
    nd.elements()[size_t(nd.elementIndex(asmId))].instances().push_back(in);
    if (auto s = self().commit(std::move(nd), "undo.insertPartInContext", {}, pid); !s) return s.error();
    return Json{{"element", pid}, {"instance", iid}};
}

Status AssemblyApi::setPartContext(const std::string& part, const Json& context) {
    if (auto s = self().checkNoDrag(); !s) return s;
    doc::Document nd = self().doc();
    const int pi = nd.elementIndex(part);
    if (pi < 0 || nd.elements()[size_t(pi)].isAssembly()) return notFound(part);
    if (!context.is_object() || !context.contains("assembly") || !context["assembly"].is_string() || !context.contains("instance") ||
        !context["instance"].is_string())
        return badArg("context");
    const std::string a = context["assembly"], i = context["instance"];
    const int ai = nd.elementIndex(a);
    if (ai < 0 || !nd.elements()[size_t(ai)].isAssembly()) return badArg("context.assembly");
    const auto& ins = nd.elements()[size_t(ai)].instances();
    const auto it = std::find_if(ins.begin(), ins.end(), [&](const doc::Instance& x) { return x.id() == i; });
    if (it == ins.end() || it->refElement() != part || !it->refFile().empty()) return badArg("context.instance");
    doc::Element& p = nd.elements()[size_t(pi)];
    if (p.context() && p.context()->assembly() == a && p.context()->instance() == i) return okStatus();
    if (p.context() && !regen::contextRefs(p).empty()) return Error("API_CONTEXT_IN_USE").with("id", part);
    p.context() = doc::PartContext();
    p.context()->assembly() = a;
    p.context()->instance() = i;
    for (auto& e : nd.elements())
        if (e.id() != part && e.context() && e.context()->assembly() == a && !e.context()->frozen() && regen::contextRefs(e).empty()) e.context().reset();
    return self().commit(std::move(nd), "undo.partContext", {}, part);
}

std::optional<std::vector<doc::FrozenInstance>> contextSnapshot(const doc::Document& nd, const doc::Element& p) {
    if (!p.context() || p.context()->detached()) return std::nullopt;
    std::vector<doc::FrozenInstance> snap;
    const int ai = nd.elementIndex(p.context()->assembly());
    if (ai < 0 || !nd.elements()[size_t(ai)].isAssembly()) return std::nullopt;
    const auto& ins = nd.elements()[size_t(ai)].instances();
    const auto ctxIt = std::find_if(ins.begin(), ins.end(), [&](const doc::Instance& x) { return x.id() == p.context()->instance(); });
    if (ctxIt == ins.end()) return std::nullopt;
    const regen::Motion3 mc = regen::motionOf(ctxIt->position(), ctxIt->rotation());
    const regen::Motion3 inv = regen::inverse(mc);
    for (const auto& path : regen::usedContextPaths(p)) {
        const auto it = std::find_if(ins.begin(), ins.end(), [&](const doc::Instance& x) { return x.id() == path; });
        if (it == ins.end() || !it->refFile().empty()) continue;
        const int ei = nd.elementIndex(it->refElement());
        if (ei < 0 || nd.elements()[size_t(ei)].isAssembly()) continue;
        doc::Element e = nd.elements()[size_t(ei)];
        e.context().reset();
        const regen::Motion3 M = inv * regen::motionOf(it->position(), it->rotation());
        const Eigen::Quaterniond q(M.R);
        doc::FrozenInstance fi;
        fi.instance = path;
        fi.position = {M.t.x(), M.t.y(), M.t.z()};
        fi.rotation = {q.w(), q.x(), q.y(), q.z()};
        fi.element = doc::elementToJsonValue(e);
        fi.variantRows = it->variantRows();
        fi.overrides = it->overrides();
        snap.push_back(std::move(fi));
    }
    return snap;
}

Status AssemblyApi::freezeContext(const std::string& part, bool frozen) {
    if (auto s = self().checkNoDrag(); !s) return s;
    self().syncAssemblyPositions();
    doc::Document nd = self().doc();
    const int pi = nd.elementIndex(part);
    if (pi < 0 || nd.elements()[size_t(pi)].isAssembly()) return notFound(part);
    doc::Element& p = nd.elements()[size_t(pi)];
    if (!p.context()) return Error("API_NO_CONTEXT").with("id", part);
    if (!frozen) {
        if (p.context()->detached()) return Error("API_INVALID_ARGUMENT").with("name", std::string("frozen"));
        p.context()->frozen().reset();
        return self().commit(std::move(nd), "undo.freezeContext", {}, part);
    }
    if (p.context()->frozen()) return okStatus();
    auto snap = contextSnapshot(nd, p);
    if (!snap) snap.emplace();
    p.context()->frozen() = std::move(*snap);
    return self().commit(std::move(nd), "undo.freezeContext", {}, part);
}

Status AssemblyApi::breakContext(const std::string& part) {
    if (auto s = self().checkNoDrag(); !s) return s;
    doc::Document nd = self().doc();
    const int pi = nd.elementIndex(part);
    if (pi < 0 || nd.elements()[size_t(pi)].isAssembly()) return notFound(part);
    if (!nd.elements()[size_t(pi)].context()) return Error("API_NO_CONTEXT").with("id", part);
    std::optional<regen::PartResult> own;
    PartResultPtr pr;
    if (self().doc().activeElement() == part) pr = self().regenResult();
    if (!pr) {
        doc::Document pd = self().doc();
        pd.activeElement() = part;
        regen::Rebuild rg(self().k_);
        own = rg.regenerate(pd, 0);
        if (!own) return Error("API_STATE_UNAVAILABLE");
    }
    const regen::PartResult& res = pr ? *pr : *own;
    doc::Element& p = nd.elements()[size_t(pi)];
    auto hasSlash = [](const std::string& s) { return naming::hasPath(s); };
    struct FixedPlane {
        std::string extrude;
        std::vector<Point3> points;
        std::string plane;
    };
    std::vector<FixedPlane> fixedPlanes;
    struct FixedCopy {
        std::string extrude;
        std::string brep;
    };
    std::vector<FixedCopy> fixedCopies;
    for (auto& fp : p.features()) {
        if (const auto* x0 = fp->extrude(); x0 && x0->endType() == "upTo" && x0->upTo().size() == 1 && x0->upTo()[0].contains("face") &&
                                             hasSlash(x0->upTo()[0]["face"].get<std::string>())) {
            const auto sk = res.after.find(x0->sketch());
            const auto own = res.after.find(fp->id());
            if (sk != res.after.end() && sk->second && sk->second->context && own != res.after.end() && own->second) {
                const regen::PartState& ctx = *sk->second->context;
                const auto sit = sk->second->sketches.find(x0->sketch());
                const auto one = regen::resolveOneEntity(self().k_, ctx, x0->upTo()[0]["face"].get<std::string>(), naming::EntityKind::Face);
                if (sit != sk->second->sketches.end() && one) {
                    const auto& fe = ctx.names.faces.at(size_t(one->index));
                    const auto si = kernel::geometry(self().k_).faceSurface(ctx.bodies.at(size_t(fe.body)).shape, fe.face);
                    const Plane& fr = sit->second.frame;
                    const Vec3 n = fr.normal.normalized() * (x0->reverse() ? -1.0 : 1.0);
                    if (si.kind == kernel::SurfaceInfo::Kind::Plane && si.dir.normalized().cross(n).norm() <= 1e-9) {
                        const double depth = (si.point - fr.origin).dot(n);
                        if (depth > 0) {
                            auto f = std::make_shared<doc::Feature>(*fp);
                            auto& x = std::get<doc::ExtrudeData>(f->data());
                            x.endType() = "blind";
                            x.depth() = roundTrip(depth) + " mm" + (x0->upToOffset().empty() ? std::string() : " - (" + x0->upToOffset() + ")");
                            x.upTo() = Json::array();
                            x.upToOffset().clear();
                            fp = f;
                        }
                    } else if (si.kind == kernel::SurfaceInfo::Kind::Plane) {
                        const Vec3 m = si.dir.normalized();
                        const Vec3 e1 = m.unitOrthogonal(), e2 = m.cross(e1);
                        std::vector<Point3> pts = {si.point, si.point + 10 * e1, si.point + 10 * e2};
                        fixedPlanes.push_back({fp->id(), pts, {}});
                    } else if (const auto* fc = kernel::faceCopies(self().k_)) {
                        if (auto face = fc->faceCopy(ctx.bodies.at(size_t(fe.body)).shape, fe.face))
                            if (auto brep = kernel::exchange(self().k_).shapeToBrep(*face)) fixedCopies.push_back({fp->id(), *brep});
                    }
                }
            }
            continue;
        }
        const auto* sd0 = fp->sketchData();
        if (!sd0) continue;
        regen::StatePtr after;
        if (auto a = res.after.find(fp->id()); a != res.after.end()) after = a->second;
        const regen::SketchEntry* se = nullptr;
        if (after)
            if (auto it = after->sketches.find(fp->id()); it != after->sketches.end()) se = &it->second;
        if (!se) continue;
        auto f = std::make_shared<doc::Feature>(*fp);
        auto* sd = f->sketchData();
        if (hasSlash(sd->plane.face)) {
            const Plane& fr = se->frame;
            sd->plane.face.clear();
            sd->plane.frame = std::array<double, 9>{fr.origin.x(), fr.origin.y(), fr.origin.z(), fr.x.x(), fr.x.y(), fr.x.z(),
                                                    fr.y.x(), fr.y.y(), fr.y.z()};
        }
        std::vector<sketch::Entity> extra;
        std::vector<sketch::Constraint> cons;
        auto newPoint = [&](double x, double y, bool constr) {
            sketch::Entity pt;
            pt.id = doc::allocate(nd, doc::IdKind::Entity);
            pt.type = sketch::EntityType::Point;
            pt.x = x, pt.y = y, pt.construction = constr;
            extra.push_back(pt);
            return pt.id;
        };
        auto fixPoint = [&](const std::string& id, double x, double y) {
            sketch::Constraint c;
            c.id = doc::allocate(nd, doc::IdKind::Constraint);
            c.type = "fix";
            c.refs = {id};
            c.target = {x, y};
            cons.push_back(c);
        };
        for (auto& e : sd->entities) {
            if (e.type != sketch::EntityType::Projected) continue;
            const std::string src = sketch::projectionSourceRef(e.source);
            if (!hasSlash(src)) continue;
            const auto g = se->projections.find(e.id);
            if (g == se->projections.end()) continue;
            const sketch::Projection& q = g->second;
            const bool constr = e.construction;
            e.source.clear();
            switch (q.kind) {
                case sketch::Projection::Kind::Point:
                    e.type = sketch::EntityType::Point;
                    e.x = q.px, e.y = q.py;
                    fixPoint(e.id, q.px, q.py);
                    break;
                case sketch::Projection::Kind::Line: {
                    e.type = sketch::EntityType::Line;
                    e.p1 = newPoint(q.x1, q.y1, constr), e.p2 = newPoint(q.x2, q.y2, constr);
                    fixPoint(e.p1, q.x1, q.y1);
                    fixPoint(e.p2, q.x2, q.y2);
                    break;
                }
                case sketch::Projection::Kind::Circle: {
                    e.type = sketch::EntityType::Circle;
                    e.center = newPoint(q.cx, q.cy, constr);
                    e.r = q.r;
                    sketch::Constraint c;
                    c.id = doc::allocate(nd, doc::IdKind::Constraint);
                    c.type = "fix";
                    c.refs = {e.id};
                    c.target = {q.cx, q.cy, q.r};
                    cons.push_back(c);
                    break;
                }
                case sketch::Projection::Kind::Arc: {
                    e.type = sketch::EntityType::Arc;
                    e.center = newPoint(q.cx, q.cy, constr);
                    e.start = newPoint(q.sx, q.sy, constr);
                    e.end = newPoint(q.ex, q.ey, constr);
                    fixPoint(e.center, q.cx, q.cy);
                    fixPoint(e.start, q.sx, q.sy);
                    sketch::Constraint c;
                    c.id = doc::allocate(nd, doc::IdKind::Constraint);
                    c.type = "distance";
                    c.refs = {e.start, e.end};
                    c.value = roundTrip(std::hypot(q.ex - q.sx, q.ey - q.sy)) + " mm";
                    c.driving = true;
                    cons.push_back(c);
                    break;
                }
                case sketch::Projection::Kind::Ellipse: {
                    e.type = sketch::EntityType::Ellipse;
                    e.center = newPoint(q.cx, q.cy, constr);
                    e.rx = q.rx, e.ry = q.ry, e.angle = q.angle;
                    sketch::Constraint c;
                    c.id = doc::allocate(nd, doc::IdKind::Constraint);
                    c.type = "fix";
                    c.refs = {e.id};
                    c.target = {q.cx, q.cy, q.rx * std::cos(q.angle), q.rx * std::sin(q.angle), q.ry};
                    cons.push_back(c);
                    break;
                }
                case sketch::Projection::Kind::EllipseArc: {
                    e.type = sketch::EntityType::EllipseArc;
                    e.rx = q.rx, e.ry = q.ry, e.angle = q.angle;
                    e.center = newPoint(q.cx, q.cy, constr);
                    e.start = newPoint(q.sx, q.sy, constr);
                    e.end = newPoint(q.ex, q.ey, constr);
                    fixPoint(e.center, q.cx, q.cy);
                    fixPoint(e.start, q.sx, q.sy);
                    fixPoint(e.end, q.ex, q.ey);
                    sketch::Constraint c;
                    c.id = doc::allocate(nd, doc::IdKind::Constraint);
                    c.type = "semiMajor";
                    c.refs = {e.id};
                    c.value = roundTrip(q.rx) + " mm";
                    c.driving = true;
                    cons.push_back(c);
                    break;
                }
                case sketch::Projection::Kind::Spline: {
                    e.type = sketch::EntityType::BSpline;
                    e.poles.clear();
                    for (const Point2& pole : q.spline.poles) {
                        e.poles.push_back(newPoint(pole.x(), pole.y(), constr));
                        fixPoint(e.poles.back(), pole.x(), pole.y());
                    }
                    e.degree = q.spline.degree, e.knots = q.spline.knots, e.mults = q.spline.mults, e.periodic = q.spline.periodic;
                    e.weights = q.spline.weights;
                    if (std::all_of(e.weights.begin(), e.weights.end(), [](double w) { return w == 1.0; })) e.weights.clear();
                    break;
                }
            }
        }
        sd->entities.insert(sd->entities.begin(), extra.begin(), extra.end());
        for (auto& c : cons) sd->constraints.push_back(std::move(c));
        fp = f;
    }
    if (res.final && res.final->context) {
        const regen::PartState& ctx = *res.final->context;
        doc::Element& pe = nd.elements()[size_t(pi)];
        const std::vector<doc::FeaturePtr> snapshot = pe.features();
        for (const auto& fp : snapshot) {
            if (fp->sketchData() || fp->refGeom()) continue;
            Json def = doc::featureToJsonValue(*fp);
            bool changed = false;
            auto insertBefore = [&](doc::FeatureType type, Json g) {
                auto nf = std::make_shared<doc::Feature>();
                nf->id() = doc::allocate(nd, doc::IdKind::Feature);
                nf->type() = type;
                nf->name() = doc::defaultFeatureName(pe, type);
                doc::RefGeomData rg;
                rg.def() = std::move(g);
                nf->data() = std::move(rg);
                pe.features().insert(pe.features().begin() + std::ptrdiff_t(pe.indexOf(fp->id())), nf);
                return nf->id();
            };
            auto point = [&](const Point3& q) {
                return insertBefore(doc::FeatureType::Point, Json{{"mode", "coords"}, {"x", roundTrip(q.x()) + " mm"}, {"y", roundTrip(q.y()) + " mm"},
                                                                  {"z", roundTrip(q.z()) + " mm"}});
            };
            auto axis = [&](const Point3& a, const Point3& b) {
                const std::string pa = point(a), pb = point(b);
                return insertBefore(doc::FeatureType::Axis, Json{{"mode", "twoPoints"}, {"points", {{{"feature", pa}}, {{"feature", pb}}}}});
            };
            auto plane = [&](const Point3& q, const Vec3& m) {
                const Vec3 e1 = m.unitOrthogonal(), e2 = m.cross(e1);
                const std::string a = point(q), b = point(q + 10 * e1), c = point(q + 10 * e2);
                return insertBefore(doc::FeatureType::Plane, Json{{"mode", "threePoints"}, {"points", {{{"feature", a}}, {{"feature", b}}, {{"feature", c}}}}});
            };
            auto fixed = [&](const Json& o) -> std::string {
                for (const auto& [key, kind] : std::vector<std::pair<std::string, naming::EntityKind>>{
                         {"face", naming::EntityKind::Face}, {"edge", naming::EntityKind::Edge}, {"vertex", naming::EntityKind::Vertex}}) {
                    if (!o.contains(key) || !o[key].is_string() || !hasSlash(o[key].get<std::string>())) continue;
                    const auto one = regen::resolveOneEntity(self().k_, ctx, o[key].get<std::string>(), kind);
                    if (!one) return {};
                    if (kind == naming::EntityKind::Vertex) {
                        const auto& ve = ctx.names.vertices.at(size_t(one->index));
                        return point(kernel::measure(self().k_).vertexPoint(ctx.bodies.at(size_t(ve.body)).shape, ve.vertex));
                    }
                    if (kind == naming::EntityKind::Edge) {
                        const auto& ee = ctx.names.edges.at(size_t(one->index));
                        const auto cv = kernel::geometry(self().k_).edgeCurve(ctx.bodies.at(size_t(ee.body)).shape, ee.logical);
                        if (cv.kind == kernel::CurveInfo::Kind::Line && (cv.p2 - cv.p1).norm() > 0) return axis(cv.p1, cv.p2);
                        if (cv.kind == kernel::CurveInfo::Kind::Circle) return axis(cv.center, cv.center + 10 * cv.axis.normalized());
                        return {};
                    }
                    const auto& fe = ctx.names.faces.at(size_t(one->index));
                    const auto si = kernel::geometry(self().k_).faceSurface(ctx.bodies.at(size_t(fe.body)).shape, fe.face);
                    if (si.kind == kernel::SurfaceInfo::Kind::Plane) return plane(si.point, si.dir.normalized());
                    if (si.kind == kernel::SurfaceInfo::Kind::Cylinder || si.kind == kernel::SurfaceInfo::Kind::Cone)
                        return axis(si.point, si.point + 10 * si.dir.normalized());
                    return {};
                }
                return {};
            };
            auto walk = [&](auto&& self, Json& j, const std::string& key) -> void {
                if (key == "to") return;
                if (j.is_array()) {
                    for (auto& x : j) self(self, x, key);
                    return;
                }
                if (!j.is_object()) return;
                if (const std::string id = fixed(j); !id.empty()) {
                    j = Json{{"feature", id}};
                    changed = true;
                    return;
                }
                for (auto it = j.begin(); it != j.end(); ++it) self(self, *it, it.key());
            };
            walk(walk, def, {});
            if (!changed) continue;
            Json ej = doc::elementToJsonValue(pe);
            ej["features"] = Json::array({def});
            const doc::Element one = doc::elementFromJsonValue(ej);
            pe.features()[size_t(pe.indexOf(fp->id()))] = one.features().at(0);
        }
    }
    for (auto& fx : fixedPlanes) {
        doc::Element& pe = nd.elements()[size_t(pi)];
        const int at = pe.indexOf(fx.extrude);
        if (at < 0) continue;
        std::vector<doc::FeaturePtr> added;
        Json refs = Json::array();
        auto addFeature = [&](doc::FeatureType type, Json def) {
            auto nf = std::make_shared<doc::Feature>();
            nf->id() = doc::allocate(nd, doc::IdKind::Feature);
            nf->type() = type;
            nf->name() = doc::defaultFeatureName(pe, type);
            doc::RefGeomData g;
            g.def() = std::move(def);
            nf->data() = std::move(g);
            pe.features().insert(pe.features().begin() + std::ptrdiff_t(pe.indexOf(fx.extrude)), nf);
            return nf->id();
        };
        for (const Point3& q : fx.points)
            refs.push_back({{"feature", addFeature(doc::FeatureType::Point, Json{{"mode", "coords"},
                                                                                     {"x", roundTrip(q.x()) + " mm"},
                                                                                     {"y", roundTrip(q.y()) + " mm"},
                                                                                     {"z", roundTrip(q.z()) + " mm"}})}});
        fx.plane = addFeature(doc::FeatureType::Plane, Json{{"mode", "threePoints"}, {"points", refs}});
        const int xi = pe.indexOf(fx.extrude);
        auto f = std::make_shared<doc::Feature>(*pe.features()[size_t(xi)]);
        std::get<doc::ExtrudeData>(f->data()).upTo() = Json::array({{{"feature", fx.plane}}});
        pe.features()[size_t(xi)] = f;
    }
    for (const auto& fc : fixedCopies) {
        doc::Element& pe = nd.elements()[size_t(pi)];
        const int at = pe.indexOf(fc.extrude);
        if (at < 0) continue;
        auto nf = std::make_shared<doc::Feature>();
        nf->id() = doc::allocate(nd, doc::IdKind::Feature);
        nf->type() = doc::FeatureType::SurfaceCopy;
        nf->name() = doc::defaultFeatureName(pe, nf->type());
        doc::PatternData g;
        g.def() = Json{{"brep", fc.brep}};
        nf->data() = std::move(g);
        pe.features().insert(pe.features().begin() + std::ptrdiff_t(at), nf);
        const int xi = pe.indexOf(fc.extrude);
        auto f = std::make_shared<doc::Feature>(*pe.features()[size_t(xi)]);
        std::get<doc::ExtrudeData>(f->data()).upTo() = Json::array({{{"feature", nf->id()}}});
        pe.features()[size_t(xi)] = f;
    }
    nd.elements()[size_t(pi)].context().reset();
    return self().commit(std::move(nd), "undo.breakContext", {}, part);
}

Result<std::optional<ContextInfo>> AssemblyApi::contextInfo(const std::string& part) const {
    const auto info = self().document();
    const int pi = info.document->elementIndex(part);
    if (pi < 0) return notFound(part);
    const doc::Element& p = info.document->elements()[size_t(pi)];
    if (!p.context()) return std::optional<ContextInfo>{};
    ContextInfo ci;
    ci.assembly = p.context()->assembly();
    ci.instance = p.context()->instance();
    ci.frozen = p.context()->frozen().has_value();
    ci.used = regen::usedContextPaths(p);
    for (const auto& f : p.features()) {
        doc::Element one;
        one.features().push_back(f);
        if (!regen::contextRefs(one).empty()) ci.features.push_back(f->id());
    }
    return std::optional<ContextInfo>{ci};
}

Result<std::vector<exchange::BodyMesh>> AssemblyApi::contextTessellation(const kernel::TessParams& params, double acceptChordTol) {
    if (auto s = checkChordTol(params.chordTol); !s) return s.error();
    PartResultPtr pr = self().regenResult();
    if (!pr || !pr->initial) return Error("API_STATE_UNAVAILABLE");
    std::vector<exchange::BodyMesh> out;
    const regen::StatePtr ctx = pr->initial->context;
    if (!ctx) return out;
    for (size_t i = 0; i < ctx->bodies.size(); ++i) {
        const SessionMeshCache::Key key{ctx, ctx->bodies[i].id, params.chordTol, params.angleTol};
        if (auto cached = self().tessCache_.get(key, acceptChordTol)) {
            out.push_back(*cached);
            continue;
        }
        auto m = bodyMesh(self().k_, *ctx, static_cast<int>(i), params);
        if (!m) return m.error();
        self().tessCache_.counted();
        self().tessCache_.put(key, *m);
        out.push_back(*m);
    }
    return out;
}

}
