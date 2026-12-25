// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_analysis/analysis_internal.h"

#include "api/errors.h"
#include "api/theme_host.h"
#include "doc/model.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "kernel/kernel_boolean.h"
#include "kernel/kernel_build.h"
#include "kernel/kernel_exchange.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_mass.h"
#include "kernel/kernel_measure.h"
#include "kernel/queries.h"
#include "kernel/surface_axis.h"
#include "regen/assembly_model.h"
#include "regen/names.h"
#include "regen/part_model.h"
#include "regen/part_queries.h"
#include "regen/tables.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <set>

namespace construe::api_analysis::detail {

namespace {

struct Hash {
    uint64_t h = 1469598103934665603ULL;
    void bytes(const void* p, size_t n) {
        const auto* c = static_cast<const unsigned char*>(p);
        for (size_t i = 0; i < n; ++i) h = (h ^ c[i]) * 1099511628211ULL;
    }
    void str(const std::string& s) {
        const uint64_t n = s.size();
        bytes(&n, sizeof n);
        bytes(s.data(), s.size());
    }
    void num(double v) { bytes(&v, sizeof v); }
};

constexpr expr::Dim TORQUE{2, 0, 1, -2};

Error badValue(const std::string& field, const Error& cause) {
    return Error("STUDY_BAD_VALUE").with("field", field).with("cause", cause.code);
}

struct Entity {
    int part = -1, index = -1;
};

struct Builder {
    api::ThemeHost host;
    const kernel::Kernel& k;
    const doc::Document& d;
    const doc::Element& el;
    const Json& study;
    Input in;
    expr::VariableTable vars;
    expr::DocumentUnits units;
    struct Source {
        std::shared_ptr<const regen::PartState> state;
        int body = 0;
        std::string path;
    };
    std::vector<Source> sources;

    Builder(api::Session& s, const doc::Document& doc, const doc::Element& e, const Json& st)
        : host(s), k(host.kernel()), d(doc), el(e), study(st) {}

    Result<double> value(const Json& text, expr::Dim dim, const std::string& field) {
        if (!text.is_string()) return badValue(field, Error("EXPR_SYNTAX"));
        auto q = expr::evaluateField(text.get<std::string>(), expr::Expected(dim), vars.env(), units);
        if (!q) return badValue(field, q.error());
        return q->value;
    }
    Result<Vec3> vector(const Json& v, expr::Dim dim, const std::string& field) {
        if (!v.is_array() || v.size() != 3) return badValue(field, Error("EXPR_SYNTAX"));
        Vec3 out;
        for (int i = 0; i < 3; ++i) {
            auto x = value(v[size_t(i)], dim, field + "/" + std::to_string(i));
            if (!x) return x.error();
            out[i] = *x;
        }
        return out;
    }

    Result<std::vector<Entity>> resolve(const std::string& name, naming::EntityKind kind) {
        std::vector<Entity> out;
        const naming::PathName pn = naming::splitPath(name);
        std::string path = pn.path;
        if (!path.empty() && path.back() == '/') path.pop_back();
        for (size_t p = 0; p < sources.size(); ++p) {
            const auto& src = sources[p];
            if (src.path != path) continue;
            const auto& t = src.state->names;
            for (int i : naming::resolvedIndices(pn.leaf, kind, t, true)) {
                const int body = kind == naming::EntityKind::Face ? t.faces[size_t(i)].body
                                 : kind == naming::EntityKind::Edge ? t.edges[size_t(i)].body
                                                                   : t.vertices[size_t(i)].body;
                if (body != src.body) continue;
                const int index = kind == naming::EntityKind::Face ? t.faces[size_t(i)].face
                                  : kind == naming::EntityKind::Edge ? t.edges[size_t(i)].logical
                                                                    : t.vertices[size_t(i)].vertex;
                out.push_back({int(p), index});
            }
        }
        if (out.empty()) return Error("STUDY_REF_LOST").with("name", name);
        return out;
    }
    Result<std::vector<Entity>> faces(const Json& refs) {
        std::vector<Entity> out;
        if (!refs.is_array()) return out;
        for (const auto& r : refs) {
            auto e = resolve(r.get<std::string>(), naming::EntityKind::Face);
            if (!e) return e.error();
            out.insert(out.end(), e->begin(), e->end());
        }
        return out;
    }
    std::vector<fea::Where> where(const std::vector<Entity>& es) {
        std::map<int, std::vector<int>> by;
        for (const auto& e : es) by[e.part].push_back(e.index);
        std::vector<fea::Where> out;
        for (auto& [p, f] : by) {
            std::sort(f.begin(), f.end());
            f.erase(std::unique(f.begin(), f.end()), f.end());
            out.push_back({p, f, {}});
        }
        return out;
    }

    Status collect() {
        doc::Document copy = d;
        copy.activeElement() = el.id();
        auto r = host.elementResult(copy);
        if (!r) return r.error();
        const auto& res = **r;
        auto materialOf = [&](const std::string& element, const std::string& file) -> const doc::Element* {
            if (file.empty()) {
                const int i = d.elementIndex(element);
                return i < 0 ? nullptr : &d.elements()[size_t(i)];
            }
            const auto& links = host.links();
            const auto it = links.find(file);
            if (it == links.end() || !it->second.doc) return nullptr;
            const auto* ld = static_cast<const doc::Document*>(it->second.doc);
            const int i = ld->elementIndex(element);
            return i < 0 ? nullptr : &ld->elements()[size_t(i)];
        };
        auto add = [&](const doc::Element* part, const std::shared_ptr<const regen::PartState>& st, const std::string& path,
                       const std::string& title, const regen::Motion3* world) -> Status {
            if (!part) return Error("STUDY_NO_MATERIAL").with("part", title);
            for (size_t b = 0; b < st->bodies.size(); ++b) {
                InputPart ip;
                ip.name = st->bodies.size() > 1 ? title + " / " + std::to_string(b + 1) : title;
                ip.element = part->id();
                ip.path = path;
                ip.shape = st->bodies[b].shape;
                if (world) {
                    kernel::Motion m;
                    for (int i = 0; i < 3; ++i)
                        for (int j = 0; j < 3; ++j) m.r[size_t(3 * i + j)] = world->R(i, j);
                    m.t = world->t;
                    auto moved = kernel::build(k).transform(ip.shape, m);
                    if (!moved) return moved.error();
                    ip.shape = moved->shape;
                }
                if (part->material()) {
                    const Json& mt = *part->material();
                    auto number = [&](const char* key, double none) {
                        return mt.contains(key) && mt[key].is_number() ? mt[key].get<double>() : none;
                    };
                    ip.material.youngModulus = number("youngModulus", 0.0);
                    ip.material.poisson = number("poisson", -1.0);
                    ip.material.density = number("density", 0.0);
                    ip.material.yieldStrength = number("yieldStrength", 0.0);
                    if (auto a = regen::materialStrengthAnalog(mt)) ip.approximate = true, ip.analog = *a;
                }
                if (!(ip.material.youngModulus > 0) || !(ip.material.poisson >= 0 && ip.material.poisson < 0.5))
                    return Error("STUDY_NO_MATERIAL").with("part", ip.name);
                for (const auto& fe : st->names.faces)
                    if (fe.body == int(b)) {
                        if (ip.faceNames.size() <= size_t(fe.face)) ip.faceNames.resize(size_t(fe.face) + 1);
                        ip.faceNames[size_t(fe.face)] = path.empty() ? fe.full : path + "/" + fe.full;
                    }
                sources.push_back({st, int(b), path});
                in.parts.push_back(std::move(ip));
            }
            return okStatus();
        };
        if (el.isAssembly()) {
            if (!res.assembly) return Error("API_STATE_UNAVAILABLE");
            std::set<std::string> off;
            for (const auto& e : res.assembly->instances) {
                const std::string parent = e.path.find('/') == std::string::npos ? std::string() : e.path.substr(0, e.path.rfind('/'));
                if (e.hidden || e.suppressed || (!parent.empty() && off.count(parent))) {
                    off.insert(e.path);
                    continue;
                }
                if (e.kind != "part" || !e.state) continue;
                if (auto s = add(materialOf(e.element, e.file), e.state, e.path, e.name, &e.world); !s) return s;
            }
        } else {
            if (!res.final) return Error("API_STATE_UNAVAILABLE");
            if (auto s = add(&el, res.final, {}, el.name(), nullptr); !s) return s;
        }
        if (in.parts.empty()) return Error("STUDY_UNSUPPORTED_BODY").with("part", el.name());
        return okStatus();
    }

    Status mesh() {
        BBox3 box;
        for (const auto& p : in.parts) box.extend(kernel::measure(k).bbox(p.shape));
        const double diag = box.isEmpty() ? 1.0 : box.diagonal().norm();
        const Json& m = study["mesh"];
        const std::string size = m.value("size", std::string("medium"));
        if (size == "coarse") in.size = STUDY_SIZE_COARSE * diag;
        else if (size == "medium") in.size = STUDY_SIZE_MEDIUM * diag;
        else if (size == "fine") in.size = STUDY_SIZE_FINE * diag;
        else {
            auto v = value(m["size"], expr::LENGTH, "mesh/size");
            if (!v) return v.error();
            in.size = *v;
        }
        if (!(in.size > 0)) return badValue("mesh/size", Error("EXPR_DOMAIN"));
        double growth = STUDY_DEFAULT_GROWTH;
        if (m.contains("growth")) {
            auto g = value(m["growth"], expr::DIMLESS, "mesh/growth");
            if (!g) return g.error();
            growth = *g;
        }
        for (auto& p : in.parts) p.mesh.size = in.size, p.mesh.growth = growth;
        if (m.contains("local"))
            for (size_t i = 0; i < m["local"].size(); ++i) {
                const Json& l = m["local"][i];
                auto h = value(l["size"], expr::LENGTH, "mesh/local/" + std::to_string(i) + "/size");
                if (!h) return h.error();
                for (const auto& r : l["refs"]) {
                    const std::string name = r.get<std::string>();
                    bool found = false;
                    for (auto kind : {naming::EntityKind::Face, naming::EntityKind::Edge, naming::EntityKind::Vertex}) {
                        auto es = resolve(name, kind);
                        if (!es) continue;
                        found = true;
                        for (const auto& e : *es)
                            in.parts[size_t(e.part)].mesh.local.push_back(
                                {kind == naming::EntityKind::Face ? femesh::LocalSize::Kind::Face
                                 : kind == naming::EntityKind::Edge ? femesh::LocalSize::Kind::Edge
                                                                   : femesh::LocalSize::Kind::Vertex,
                                 e.index, *h});
                        break;
                    }
                    if (!found) return Error("STUDY_REF_LOST").with("name", name);
                }
            }
        return okStatus();
    }

    Result<Vec3> refDirection(const std::string& name, const std::string& kind) {
        if (kind == "face" || kind == "axis") {
            if (auto f = resolve(name, naming::EntityKind::Face); f) {
                const auto si = kernel::geometry(k).faceSurface(in.parts[size_t(f->front().part)].shape, f->front().index);
                if (kind == "face" && si.kind == kernel::SurfaceInfo::Kind::Plane) return Vec3(si.dir.normalized());
                if (kind == "axis")
                    if (auto ax = kernel::revolutionAxis(si)) return ax->dir;
            }
        }
        if (auto e = resolve(name, naming::EntityKind::Edge); e) {
            const auto ci = kernel::geometry(k).edgeCurve(in.parts[size_t(e->front().part)].shape, e->front().index);
            if (ci.kind == kernel::CurveInfo::Kind::Line && (ci.p2 - ci.p1).norm() > 0) return Vec3((ci.p2 - ci.p1).normalized());
            if (auto ax = kernel::circleAxis(ci)) return ax->dir;
        }
        return Error("STUDY_BAD_LOAD").with("name", name);
    }

    Status fixtures() {
        for (const auto& fx : study["fixtures"]) {
            const std::string kind = fx["kind"];
            auto fs = faces(fx["refs"]);
            if (!fs) return fs.error();
            fea::Fixture f;
            f.where = where(*fs);
            if (kind == "fixed") {
                f.kind = fea::FixtureKind::Fixed;
            } else if (kind == "slider") {
                f.kind = fea::FixtureKind::Slider;
                for (const auto& e : *fs) {
                    const auto si = kernel::geometry(k).faceSurface(in.parts[size_t(e.part)].shape, e.index);
                    if (si.kind != kernel::SurfaceInfo::Kind::Plane) return Error("STUDY_BAD_FIXTURE").with("fixture", fx["id"].get<std::string>());
                    if (f.normal.norm() == 0) f.normal = si.dir.normalized();
                    else if (std::fabs(std::fabs(f.normal.dot(si.dir.normalized())) - 1) > 1e-6)
                        return Error("STUDY_BAD_FIXTURE").with("fixture", fx["id"].get<std::string>());
                }
            } else {
                f.kind = fea::FixtureKind::Pin;
                f.axial = fx.value("axial", false), f.rotation = fx.value("rotation", false);
                for (const auto& e : *fs) {
                    const auto si = kernel::geometry(k).faceSurface(in.parts[size_t(e.part)].shape, e.index);
                    const auto ax = si.kind == kernel::SurfaceInfo::Kind::Cylinder ? kernel::revolutionAxis(si) : std::nullopt;
                    if (!ax) return Error("STUDY_BAD_FIXTURE").with("fixture", fx["id"].get<std::string>());
                    if (f.axisDir.norm() == 0) f.axisPoint = ax->point, f.axisDir = ax->dir;
                    else if (std::fabs(std::fabs(f.axisDir.dot(ax->dir)) - 1) > 1e-6 || Vec3(ax->point - f.axisPoint).cross(f.axisDir).norm() > 1e-6)
                        return Error("STUDY_BAD_FIXTURE").with("fixture", fx["id"].get<std::string>());
                }
            }
            in.model.fixtures.push_back(f);
            in.fixtureIds.push_back(fx["id"]);
            in.fixtureKinds.push_back(kind);
        }
        return okStatus();
    }

    Status loads() {
        for (const auto& ld : study["loads"]) {
            const std::string kind = ld["kind"], id = ld["id"];
            fea::Load l;
            std::vector<Entity> fs;
            if (ld.contains("refs")) {
                auto r = faces(ld["refs"]);
                if (!r) return r.error();
                fs = *r;
            }
            l.where = where(fs);
            const Json dir = ld.value("dir", Json());
            const bool reverse = dir.is_object() && dir.value("reverse", false);
            auto direction = [&](const Vec3& fallback, bool& normal) -> Result<Vec3> {
                normal = false;
                Vec3 v = fallback;
                if (dir.is_object()) {
                    const std::string dk = dir["kind"];
                    if (dk == "normal") normal = true;
                    else if (dk == "vector") {
                        auto x = vector(dir["vector"], expr::DIMLESS, "loads/" + id + "/dir");
                        if (!x) return x.error();
                        v = *x;
                    } else {
                        auto x = refDirection(dir.value("ref", std::string()), dk);
                        if (!x) return x.error();
                        v = *x;
                    }
                }
                if (!normal && !(v.norm() > 0)) return Error("STUDY_BAD_LOAD").with("load", id);
                if (!normal) v.normalize();
                return reverse ? Vec3(-v) : v;
            };
            if (kind == "force" || kind == "remote") {
                l.kind = kind == "force" ? fea::LoadKind::Force : fea::LoadKind::Remote;
                auto F = value(ld.value("value", Json("0 N")), expr::FORCE, "loads/" + id + "/value");
                if (!F) return F.error();
                bool normal = false;
                auto v = direction(Vec3::Zero(), normal);
                if (!dir.is_object()) normal = true;
                else if (!v) return v.error();
                const double N = *F / 1000;
                if (normal) in.normals.push_back({int(in.model.loads.size()), N, reverse});
                else l.force = *v * N;
                if (kind == "remote") {
                    if (ld.contains("moment")) {
                        auto M = vector(ld["moment"], TORQUE, "loads/" + id + "/moment");
                        if (!M) return M.error();
                        l.moment = *M / 1000;
                    }
                    const Json pt = ld.value("point", Json::object());
                    if (pt.contains("xyz")) {
                        auto P = vector(pt["xyz"], expr::LENGTH, "loads/" + id + "/point");
                        if (!P) return P.error();
                        l.point = *P;
                    } else if (pt.contains("ref")) {
                        auto vtx = resolve(pt["ref"].get<std::string>(), naming::EntityKind::Vertex);
                        if (!vtx) return vtx.error();
                        l.point = kernel::measure(k).vertexPoint(in.parts[size_t(vtx->front().part)].shape, vtx->front().index);
                    } else {
                        return Error("STUDY_BAD_LOAD").with("load", id);
                    }
                }
            } else if (kind == "pressure") {
                l.kind = fea::LoadKind::Pressure;
                auto p = value(ld.value("value", Json("0 MPa")), expr::PRESSURE, "loads/" + id + "/value");
                if (!p) return p.error();
                l.pressure = *p / 1000 * (reverse ? -1 : 1);
            } else if (kind == "torque") {
                l.kind = fea::LoadKind::Torque;
                auto T = value(ld.value("value", Json("0 N*m")), TORQUE, "loads/" + id + "/value");
                if (!T) return T.error();
                l.torque = *T / 1000 * (reverse ? -1 : 1);
                if (ld.contains("axis")) {
                    auto a = refDirection(ld["axis"].get<std::string>(), "axis");
                    if (!a) return a.error();
                    l.axisDir = *a;
                    if (auto f = resolve(ld["axis"].get<std::string>(), naming::EntityKind::Face); f) {
                        if (auto ax = kernel::revolutionAxis(kernel::geometry(k).faceSurface(in.parts[size_t(f->front().part)].shape, f->front().index)))
                            l.axisPoint = ax->point;
                    } else if (auto e = resolve(ld["axis"].get<std::string>(), naming::EntityKind::Edge); e) {
                        const auto ci = kernel::geometry(k).edgeCurve(in.parts[size_t(e->front().part)].shape, e->front().index);
                        if (auto ax = kernel::circleAxis(ci)) l.axisPoint = ax->point;
                        else l.axisPoint = kernel::measure(k).edgeMidpoint(in.parts[size_t(e->front().part)].shape, e->front().index);
                    }
                } else {
                    for (const auto& e : fs) {
                        const auto si = kernel::geometry(k).faceSurface(in.parts[size_t(e.part)].shape, e.index);
                        const auto ax = kernel::revolutionAxis(si);
                        if (!ax) return Error("STUDY_BAD_LOAD").with("load", id);
                        if (l.axisDir.norm() == 0) l.axisPoint = ax->point, l.axisDir = ax->dir;
                        else if (std::fabs(std::fabs(l.axisDir.dot(ax->dir)) - 1) > 1e-6) return Error("STUDY_BAD_LOAD").with("load", id);
                    }
                    if (!(l.axisDir.norm() > 0)) return Error("STUDY_BAD_LOAD").with("load", id);
                }
            } else {
                l.kind = fea::LoadKind::Gravity;
                auto g = value(ld.value("value", Json("1")), expr::DIMLESS, "loads/" + id + "/value");
                if (!g) return g.error();
                bool normal = false;
                auto v = direction(Vec3(0, 0, -1), normal);
                if (!v || normal) return v ? Status(Error("STUDY_BAD_LOAD").with("load", id)) : Status(v.error());
                l.acceleration = *v * (*g * fea::standardGravity());
                for (size_t p = 0; p < in.parts.size(); ++p)
                    if (!(in.parts[p].material.density > 0)) return Error("STUDY_NO_DENSITY").with("part", in.parts[p].name);
            }
            in.model.loads.push_back(l);
            in.loadIds.push_back(id);
            in.loadKinds.push_back(kind);
        }
        return okStatus();
    }

    Status contacts() {
        double tol = fea::contactTolerance();
        const Json c = study.value("contacts", Json::object());
        if (c.contains("tolerance")) {
            auto t = value(c["tolerance"], expr::LENGTH, "contacts/tolerance");
            if (!t) return t.error();
            tol = *t;
        }
        std::set<std::pair<std::string, std::string>> excluded;
        if (c.contains("exclude"))
            for (const auto& x : c["exclude"]) {
                excluded.insert({x[0].get<std::string>(), x[1].get<std::string>()});
                excluded.insert({x[1].get<std::string>(), x[0].get<std::string>()});
            }
        std::vector<BBox3> boxes;
        std::vector<double> volumes;
        for (const auto& p : in.parts) boxes.push_back(kernel::measure(k).bbox(p.shape)), volumes.push_back(kernel::mass(k).volume(p.shape));
        for (size_t a = 0; a < in.parts.size(); ++a)
            for (size_t b = a + 1; b < in.parts.size(); ++b) {
                BBox3 ea = boxes[a];
                ea.min() -= Vec3::Constant(tol), ea.max() += Vec3::Constant(tol);
                if (!ea.intersects(boxes[b])) continue;
                if (boxes[a].intersection(boxes[b]).volume() > 0) {
                    auto common = kernel::booleans(k).boolean(kernel::BoolKind::Intersect, in.parts[a].shape, in.parts[b].shape);
                    if (common && !common->shape.null() && kernel::mass(k).volume(common->shape) > STUDY_INTERFERENCE_REL * std::min(volumes[a], volumes[b]))
                        return Error("FEA_INTERFERENCE").with("a", in.parts[a].name).with("b", in.parts[b].name);
                }
                auto pairs = femesh::contactPairs(k, in.parts[a].shape, in.parts[b].shape, tol);
                if (!pairs) return pairs.error();
                for (const auto& pr : *pairs) {
                    Input::Contact ct;
                    ct.partA = int(a), ct.faceA = pr.faceA, ct.partB = int(b), ct.faceB = pr.faceB, ct.area = pr.area;
                    ct.a = size_t(pr.faceA) < in.parts[a].faceNames.size() ? in.parts[a].faceNames[size_t(pr.faceA)] : std::string();
                    ct.b = size_t(pr.faceB) < in.parts[b].faceNames.size() ? in.parts[b].faceNames[size_t(pr.faceB)] : std::string();
                    ct.excluded = excluded.count({ct.a, ct.b}) > 0;
                    in.contacts.push_back(ct);
                }
            }
        if (c.contains("add"))
            for (const auto& x : c["add"]) {
                auto A = faces(x["a"]);
                if (!A) return A.error();
                auto B = faces(x["b"]);
                if (!B) return B.error();
                fea::Tie t;
                t.a = where(*A), t.b = where(*B), t.tolerance = tol;
                in.model.ties.push_back(t);
                Input::Contact ct;
                ct.a = x["a"][0], ct.b = x["b"][0], ct.added = true;
                ct.partA = A->front().part, ct.faceA = A->front().index, ct.partB = B->front().part, ct.faceB = B->front().index;
                in.contacts.push_back(ct);
            }
        for (const auto& ct : in.contacts) {
            if (ct.excluded || ct.added) continue;
            fea::Tie t;
            t.a = {{ct.partA, {ct.faceA}, {}}}, t.b = {{ct.partB, {ct.faceB}, {}}}, t.tolerance = tol;
            in.model.ties.push_back(t);
        }
        return okStatus();
    }

    Status rest() {
        if (study.contains("requiredSafety")) {
            auto r = value(study["requiredSafety"], expr::DIMLESS, "requiredSafety");
            if (!r) return r.error();
            in.requiredSafety = *r;
        }
        for (size_t p = 0; p < in.parts.size(); ++p) {
            const auto& ip = in.parts[p];
            fea::Part part;
            part.material = ip.material;
            in.model.parts.push_back(part);
            if (!(ip.material.yieldStrength > 0)) in.warnings.push_back({"STUDY_NO_YIELD", int(p), 0});
            if (ip.approximate) in.warnings.push_back({"STUDY_APPROXIMATE_MATERIAL", int(p), 0});
        }
        return okStatus();
    }

    Status key() {
        Hash h;
        h.num(femesh::algoVersion()), h.num(fea::solverVersion()), h.num(STUDY_CACHE_FORMAT);
        for (const auto& p : in.parts) {
            auto brep = kernel::exchange(k).shapeToBrep(p.shape);
            if (!brep) return brep.error();
            h.str(*brep);
            h.num(p.material.youngModulus), h.num(p.material.poisson), h.num(p.material.density), h.num(p.material.yieldStrength);
            h.num(p.mesh.size), h.num(p.mesh.growth);
            for (const auto& l : p.mesh.local) h.num(double(int(l.kind))), h.num(l.index), h.num(l.size);
        }
        auto whereHash = [&](const std::vector<fea::Where>& ws) {
            for (const auto& w : ws) {
                h.num(w.part);
                for (int f : w.faces) h.num(f);
            }
        };
        for (const auto& f : in.model.fixtures) {
            h.num(double(int(f.kind))), whereHash(f.where);
            for (int i = 0; i < 3; ++i) h.num(f.normal[i]), h.num(f.axisPoint[i]), h.num(f.axisDir[i]);
            h.num(f.axial), h.num(f.rotation);
        }
        for (const auto& l : in.model.loads) {
            h.num(double(int(l.kind))), whereHash(l.where);
            for (int i = 0; i < 3; ++i)
                h.num(l.force[i]), h.num(l.axisPoint[i]), h.num(l.axisDir[i]), h.num(l.acceleration[i]), h.num(l.point[i]), h.num(l.moment[i]);
            h.num(l.pressure), h.num(l.torque);
        }
        for (const auto& n : in.normals) h.num(n.load), h.num(n.magnitude), h.num(n.reverse);
        h.str(study.value("contacts", Json::object()).dump());
        h.num(in.requiredSafety);
        in.key = h.h;
        return okStatus();
    }
};

}

bool findStudy(const doc::Document& d, const std::string& id, int& element, int& study) {
    for (size_t e = 0; e < d.elements().size(); ++e)
        for (size_t s = 0; s < d.elements()[e].studies().size(); ++s)
            if (d.elements()[e].studies()[s].value("id", std::string()) == id) {
                element = int(e), study = int(s);
                return true;
            }
    return false;
}

Result<Input> buildInput(api::Session& s, const std::string& studyId, bool withContacts) {
    api::ThemeHost host(s);
    const auto d = host.document();
    int ei = -1, si = -1;
    if (!findStudy(*d, studyId, ei, si)) return api::notFound(studyId);
    const doc::Element& el = d->elements()[size_t(ei)];
    return buildInputOf(s, *d, el, el.studies()[size_t(si)], studyId, withContacts);
}

Result<Input> buildInputOf(api::Session& s, const doc::Document& doc, const doc::Element& el, const Json& st,
                           const std::string& studyId, bool withContacts) {
    api::ThemeHost host(s);
    const doc::Document* d = &doc;
    Builder b(s, *d, el, st);
    b.in.studyId = studyId;
    b.in.studyName = st.value("name", std::string());
    b.in.element = el.id();
    b.vars = regen::documentVariables(*d, &host.links(), host.selfPath());
    b.units = regen::documentUnits(*d);
    if (auto r = b.collect(); !r) return r.error();
    if (auto r = b.mesh(); !r) return r.error();
    if (auto r = b.fixtures(); !r) return r.error();
    if (auto r = b.loads(); !r) return r.error();
    if (withContacts)
        if (auto r = b.contacts(); !r) return r.error();
    if (auto r = b.rest(); !r) return r.error();
    if (auto r = b.key(); !r) return r.error();
    return std::move(b.in);
}

}
