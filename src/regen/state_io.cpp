// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/state_io.h"

#include "regen/elastic_part.h"

#include "sketch/sketch3d.h"
#include "kernel/kernel_exchange.h"
#include "kernel/kernel_fwd.h"
#include "sheet/bodies.h"
#include "sheet/features.h"
#include "sheet/layouts.h"
#include "sheet/model.h"
#include "sheet/sheet_fwd.h"

#include <cstring>
#include <map>
#include <memory>
#include <unordered_map>

namespace construe::regen {

namespace {

Json p3json(const Point3& p) { return Json::array({p.x(), p.y(), p.z()}); }
Point3 p3from(const Json& j) { return Point3(j[0].get<double>(), j[1].get<double>(), j[2].get<double>()); }

Json freeformJson(const FreeformEntry& e) {
    Json j = {{"level", e.level}};
    for (const auto& [n, p] : e.nodes) j["nodes"][n] = p3json(p);
    j["sides"] = Json::array();
    for (const auto& [k, q] : e.sides) j["sides"].push_back({k, q[0], q[1], q[2], q[3]});
    j["sharp"] = Json::array();
    for (const auto& [a, b] : e.sharp) j["sharp"].push_back({a, b});
    j["mirrored"] = e.mirrored;
    j["faceNames"] = e.faceNames;
    j["bindings"] = e.bindings;
    for (const auto& [k, v] : e.seams) j["seams"][k] = {v.first, v.second};
    return j;
}

FreeformEntry freeformFrom(const Json& j) {
    FreeformEntry e;
    e.level = j.value("level", 0);
    if (j.contains("nodes"))
        for (auto it = j["nodes"].begin(); it != j["nodes"].end(); ++it) e.nodes[it.key()] = p3from(it.value());
    for (const auto& s : j.value("sides", Json::array()))
        e.sides.push_back({s[0].get<std::string>(), {s[1].get<std::string>(), s[2].get<std::string>(), s[3].get<std::string>(), s[4].get<std::string>()}});
    for (const auto& s : j.value("sharp", Json::array())) e.sharp.push_back({s[0].get<std::string>(), s[1].get<std::string>()});
    e.mirrored = j.value("mirrored", std::vector<std::string>{});
    e.faceNames = j.value("faceNames", std::map<std::string, std::string>{});
    e.bindings = j.value("bindings", std::map<std::string, std::string>{});
    if (j.contains("seams"))
        for (auto it = j["seams"].begin(); it != j["seams"].end(); ++it) e.seams[it.key()] = {it.value()[0].get<double>(), it.value()[1].get<double>()};
    return e;
}

struct Out {
    std::string b;
    void u8(uint8_t v) { b.push_back(char(v)); }
    void u32(uint32_t v) {
        for (int i = 0; i < 4; ++i) b.push_back(char((v >> (8 * i)) & 0xFF));
    }
    void i32(int32_t v) { u32(uint32_t(v)); }
    void u64(uint64_t v) {
        for (int i = 0; i < 8; ++i) b.push_back(char((v >> (8 * i)) & 0xFF));
    }
    void f64(double v) {
        uint64_t u;
        std::memcpy(&u, &v, 8);
        u64(u);
    }
    void flag(bool v) { u8(v ? 1 : 0); }
    void str(std::string_view s) {
        u32(uint32_t(s.size()));
        b.append(s.data(), s.size());
    }
    void p2(const Point2& p) { f64(p.x()), f64(p.y()); }
    void p3(const Vec3& p) { f64(p.x()), f64(p.y()), f64(p.z()); }
    template <typename C>
    void strs(const C& c) {
        u32(uint32_t(c.size()));
        for (const auto& s : c) str(s);
    }
    void ints(const std::vector<int>& v) {
        u32(uint32_t(v.size()));
        for (int x : v) i32(x);
    }
    void plane(const Plane& p) { p3(p.origin), p3(p.x), p3(p.y), p3(p.normal); }
    void error(const Error& e) {
        str(e.code);
        u32(uint32_t(e.params.size()));
        for (const auto& [k, v] : e.params) {
            str(k);
            if (const auto* s = std::get_if<std::string>(&v)) u8(0), str(*s);
            else if (const auto* d = std::get_if<double>(&v)) u8(1), f64(*d);
            else u8(2), strs(std::get<std::vector<std::string>>(v));
        }
        flag(e.path.has_value());
        if (e.path) str(*e.path);
    }
    void errors(const std::vector<Error>& v) {
        u32(uint32_t(v.size()));
        for (const auto& e : v) error(e);
    }
};

class Encoder {
public:
    explicit Encoder(const kernel::Kernel& k) : k_(k) {}

    int32_t shape(const kernel::Shape& s) {
        if (s.null()) return -1;
        auto [it, fresh] = shapeIdx_.try_emplace(s.data(), int32_t(shapes_.size()));
        if (fresh) shapes_.push_back(s);
        return it->second;
    }
    uint32_t intern(std::string bytes) {
        if (auto it = poolIdx_.find(bytes); it != poolIdx_.end()) return it->second;
        const uint32_t i = uint32_t(pool_.size());
        poolIdx_.emplace(bytes, i);
        pool_.push_back(std::move(bytes));
        return i;
    }

    uint32_t table(const naming::NameTable& t) {
        Out o;
        o.u32(uint32_t(t.faces.size()));
        for (const auto& f : t.faces) {
            o.i32(f.body), o.i32(f.face), o.str(f.base), o.str(f.full), o.strs(f.nb), o.p3(f.key), o.f64(f.measure);
        }
        o.u32(uint32_t(t.edges.size()));
        for (const auto& e : t.edges) {
            o.i32(e.body), o.i32(e.logical), o.ints(e.kernelEdges), o.i32(e.f1), o.i32(e.f2), o.strs(e.ends), o.str(e.full);
            o.p3(e.key), o.f64(e.measure);
        }
        o.u32(uint32_t(t.vertices.size()));
        for (const auto& v : t.vertices) o.i32(v.body), o.i32(v.vertex), o.ints(v.faces), o.str(v.full), o.p3(v.key);
        o.u32(uint32_t(t.byName.size()));
        for (const auto& [n, r] : t.byName) o.str(n), o.u8(uint8_t(r.kind)), o.i32(r.index);
        o.errors(t.warnings);
        std::vector<std::pair<bool, uint32_t>> subIdx;
        for (const auto& [p, sub] : t.subs) subIdx.push_back({bool(sub.table), sub.table ? table(*sub.table) : 0});
        o.u32(uint32_t(t.subs.size()));
        size_t i = 0;
        for (const auto& [p, sub] : t.subs) {
            o.str(p), o.flag(subIdx[i].first), o.u32(subIdx[i].second), o.i32(sub.face0), o.i32(sub.edge0), o.i32(sub.vertex0);
            ++i;
        }
        return intern(std::move(o.b));
    }

    static void loop(Out& o, const sketch::Loop& l) {
        o.u32(uint32_t(l.segments.size()));
        for (const auto& s : l.segments) {
            o.str(s.id), o.u8(uint8_t(s.kind)), o.p2(s.p1), o.p2(s.p2), o.p2(s.center), o.f64(s.radius), o.f64(s.minorRadius);
            o.f64(s.angle), o.p2(s.start), o.p2(s.end), o.flag(s.reversed);
        }
    }

    uint32_t sketchEntry(const SketchEntry& e) {
        Out o;
        const sketch::SketchResult& r = e.result;
        o.u8(uint8_t(r.status));
        o.flag(r.dof.has_value());
        o.i32(r.dof.value_or(0));
        o.u32(uint32_t(r.entityState.size()));
        for (const auto& [id, st] : r.entityState) o.str(id), o.u8(uint8_t(st));
        o.u32(uint32_t(r.conflicts.size()));
        for (const auto& c : r.conflicts) o.strs(c.ids), o.str(c.suggested), o.flag(c.undetermined), o.strs(c.arcs), o.str(c.explanation);
        o.strs(r.redundant);
        o.u32(uint32_t(r.redundantGroups.size()));
        for (const auto& c : r.redundantGroups) o.strs(c.ids), o.str(c.suggested), o.strs(c.arcs), o.str(c.explanation);
        o.strs(r.unsatisfied);
        o.u32(uint32_t(r.state.points.size()));
        for (const auto& [id, p] : r.state.points) o.str(id), o.p2(p);
        o.u32(uint32_t(r.state.radii.size()));
        for (const auto& [id, v] : r.state.radii) o.str(id), o.f64(v);
        o.u32(uint32_t(r.state.ellipses.size()));
        for (const auto& [id, el] : r.state.ellipses) o.str(id), o.f64(el.rx), o.f64(el.ry), o.f64(el.angle);
        o.u32(uint32_t(r.reference.size()));
        for (const auto& [id, v] : r.reference) o.str(id), o.f64(v);
        o.errors(r.errors);
        o.errors(r.messages);
        o.u32(uint32_t(r.profiles.regions.size()));
        for (const auto& g : r.profiles.regions) {
            o.str(g.regionId), o.i32(g.depth);
            loop(o, g.outer);
            o.u32(uint32_t(g.holes.size()));
            for (const auto& h : g.holes) loop(o, h);
            o.f64(g.area), o.p2(g.interiorPoint);
        }
        o.errors(r.profiles.messages);
        o.plane(e.frame);
        o.u32(uint32_t(e.projections.size()));
        for (const auto& [id, p] : e.projections) {
            o.str(id), o.u8(uint8_t(p.kind));
            for (double v : {p.px, p.py, p.x1, p.y1, p.x2, p.y2, p.cx, p.cy, p.r, p.sx, p.sy, p.ex, p.ey, p.rx, p.ry, p.angle}) o.f64(v);
            if (p.kind != sketch::Projection::Kind::Spline) continue;
            const spline::Curve& c = p.spline;
            o.i32(c.degree), o.u32(uint32_t(c.poles.size()));
            for (const auto& q : c.poles) o.p2(q);
            o.u32(uint32_t(c.weights.size()));
            for (double w : c.weights) o.f64(w);
            o.u32(uint32_t(c.knots.size()));
            for (double k : c.knots) o.f64(k);
            o.ints(c.mults), o.flag(c.periodic);
        }
        for (const auto* list : {&e.curves, &e.constructionCurves}) {
            o.u32(uint32_t(list->size()));
            for (const auto& c : *list) o.str(c.id), o.u8(uint8_t(c.kind)), o.p3(c.a), o.p3(c.b), o.p3(c.center), o.p3(c.axis), o.f64(c.radius);
        }
        o.u32(uint32_t(e.points.size()));
        for (const auto& [id, p] : e.points) o.str(id), o.p3(p);
        o.flag(e.space != nullptr);
        if (e.space) {
            const sketch3d::Solution& sp = *e.space;
            o.u8(uint8_t(sp.status)), o.i32(sp.dof);
            o.u32(uint32_t(sp.points.size()));
            for (const auto& [id, p] : sp.points) o.str(id), o.p3(p);
            o.u32(uint32_t(sp.curves.size()));
            for (const auto& c : sp.curves) {
                o.str(c.id), o.u8(uint8_t(c.type)), o.flag(c.construction), o.p3(c.a), o.p3(c.b), o.p3(c.center), o.p3(c.normal), o.f64(c.radius);
                o.i32(c.spline.p), o.u32(uint32_t(c.spline.U.size()));
                for (double u : c.spline.U) o.f64(u);
                o.u32(uint32_t(c.spline.P.size()));
                for (const auto& q : c.spline.P) o.p3(q);
            }
            o.u32(uint32_t(sp.conflicts.size()));
            for (const auto& c : sp.conflicts) o.strs(c.ids), o.str(c.suggested), o.flag(c.undetermined);
            o.strs(sp.redundant);
            o.errors(sp.messages);
        }
        return intern(std::move(o.b));
    }

    static void region(Out& o, const sheet::Region& r) {
        auto loopOut = [&](const sheet::Loop& l) {
            o.u32(uint32_t(l.size()));
            for (const auto& g : l) {
                o.u8(uint8_t(g.kind)), o.p2(g.a), o.p2(g.b), o.p2(g.c), o.f64(g.r), o.flag(g.rev), o.str(g.label);
                if (g.kind != sheet::Seg::Kind::Spline) continue;
                const spline::Curve& c = g.curve;
                o.i32(c.degree), o.u32(uint32_t(c.poles.size()));
                for (const auto& p : c.poles) o.p2(p);
                o.u32(uint32_t(c.weights.size()));
                for (double w : c.weights) o.f64(w);
                o.u32(uint32_t(c.knots.size()));
                for (double k : c.knots) o.f64(k);
                o.ints(c.mults);
            }
        };
        loopOut(r.outer);
        o.u32(uint32_t(r.holes.size()));
        for (const auto& h : r.holes) loopOut(h);
    }

    static void perf(Out& o, const sheet::Perforation& p) {
        o.flag(p.on), o.f64(p.slot), o.f64(p.bridge);
    }
    static void relief(Out& o, const sheet::BendRelief& r) {
        o.flag(r.on), o.f64(r.width), o.flag(r.straight), o.f64(r.depth), o.flag(r.bottom), o.f64(r.bottomRadius);
        o.flag(r.edge), o.f64(r.edgeRadius);
    }
    static void edge(Out& o, const sheet::EdgeRelief& r) {
        o.flag(r.on), o.f64(r.width), o.flag(r.overrun), o.f64(r.gap), o.flag(r.inner), o.f64(r.innerRadius);
        o.flag(r.edge), o.f64(r.edgeRadius);
    }
    static void trim(Out& o, const sheet::NeighbourTrim& t) { o.flag(t.on), o.f64(t.gap); }

    static void elasticState(Out& o, const elastic::State& st) {
        o.f64(st.deformation), o.f64(st.value), o.f64(st.force), o.f64(st.stiffness), o.f64(st.stress);
        o.flag(st.free), o.flag(st.beyond);
    }
    static void elasticEntry(Out& o, const ElasticEntry& e) {
        const elastic::Params& p = e.params;
        o.i32(int32_t(p.kind));
        for (double v : {p.d, p.D, p.n, p.n1, p.n3, p.c1, p.d1, p.L0, p.F0, p.hook}) o.f64(v);
        o.i32(p.springClass), o.i32(p.grade), o.i32(int32_t(p.wire)), o.i32(int32_t(p.ends));
        o.f64(p.vmax), o.flag(p.leftHand), o.f64(p.leg1), o.f64(p.leg2), o.f64(p.gap);
        for (double v : {p.De, p.Di, p.t, p.h0}) o.f64(v);
        o.i32(p.series), o.i32(p.parallel);
        for (double v : {p.flat, p.edgeRadius, p.width, p.thickness, p.length, p.efficiency, p.allowStress}) o.f64(v);
        o.u32(uint32_t(p.table.size()));
        for (const auto& t : p.table) o.f64(t.deformation), o.f64(t.force);
        o.f64(p.stiffness), o.f64(p.stressPerForce), o.flag(p.stretch), o.f64(p.limit);
        const elastic::Material& m = e.material;
        o.str(m.name), o.f64(m.E), o.f64(m.nu), o.f64(m.G), o.f64(m.Rm), o.f64(m.density);
        o.flag(e.spring.has_value());
        if (e.spring) {
            const elastic::Spring& sp = *e.spring;
            o.i32(int32_t(sp.kind));
            for (double v : {sp.c, sp.c1, sp.G, sp.index, sp.k, sp.free, sp.limitDeformation, sp.limitValue, sp.F3, sp.tau3,
                             sp.allowed, sp.pitch, sp.developed, sp.mass})
                o.f64(v);
            o.u32(uint32_t(sp.checks.size()));
            for (const auto& c : sp.checks) o.str(c.code), o.flag(c.ok), o.f64(c.value), o.f64(c.limit);
        }
        o.flag(e.working.has_value());
        if (e.working) elasticState(o, e.working->p1), elasticState(o, e.working->p2), elasticState(o, e.working->p3);
        o.u32(uint32_t(e.points.size()));
        for (double v : e.points) o.f64(v);
        o.str(e.state);
        o.flag(e.value.has_value());
        if (e.value) o.f64(*e.value);
        o.flag(e.current.has_value());
        if (e.current) elasticState(o, *e.current);
        o.u32(uint32_t(e.messages.size()));
        for (const auto& m2 : e.messages) o.flag(m2.error), o.error(m2.e);
    }
    void sheetEntry(Out& o, const SheetEntry& e) {
        const sheet::Model& m = *e.model;
        o.f64(m.params.thickness), o.f64(m.params.radius), o.f64(m.params.kFactor);
        relief(o, m.params.relief), edge(o, m.params.edge), trim(o, m.params.trim);
        perf(o, m.params.perf);
        for (int i = 0; i < 9; ++i) o.f64(m.root.linear()(i / 3, i % 3));
        o.p3(m.root.translation());
        o.u32(uint32_t(m.pieces.size()));
        for (const auto& p : m.pieces) {
            o.u8(uint8_t(p.kind)), o.str(p.feature), o.i32(p.parent);
            region(o, p.region);
            o.u32(uint32_t(p.ops.size()));
            for (const auto& op : p.ops) {
                o.u8(uint8_t(op.kind)), region(o, op.region);
                o.u32(uint32_t(op.minus.size()));
                for (const auto& r : op.minus) region(o, r);
            }
            o.str(p.faceA), o.str(p.faceB), o.p2(p.origin), o.p2(p.axis), o.p2(p.out);
            for (double v : {p.w0, p.w1, p.ba, p.angle, p.radius}) o.f64(v);
            o.flag(p.up);
            for (const auto* l : {&p.faceIn, &p.faceOut, &p.faceL, &p.faceR, &p.faceS, &p.faceE}) o.str(*l);
            o.flag(p.perf.has_value());
            if (p.perf) perf(o, *p.perf);
            o.flag(p.edge.has_value());
            if (p.edge) edge(o, *p.edge);
            o.flag(p.trim.has_value());
            if (p.trim) trim(o, *p.trim);
            o.str(p.perfSlot), o.str(p.perfEdge);
            o.i32(p.steps);
            o.f64(p.radius2);
            o.u8(uint8_t(p.roll.kind)), o.p3(p.roll.origin), o.p3(p.roll.axis), o.p3(p.roll.xRef);
            o.f64(p.roll.radius), o.f64(p.roll.halfAngle);
            o.p3(p.ruled.ca), o.p3(p.ruled.cb), o.p3(p.ruled.normal), o.p3(p.ruled.xRef), o.f64(p.ruled.ra), o.f64(p.ruled.rb);
            o.u32(uint32_t(p.ruled.pa.size()));
            for (size_t k = 0; k < p.ruled.pa.size(); ++k) o.p3(p.ruled.pa[k]), o.p3(p.ruled.pb[k]), o.p3(p.ruled.nk[k]);
            o.u8(p.ruled.open ? 1 : 0);
        }
        o.u32(uint32_t(m.cuts.size()));
        for (const auto& c : m.cuts) region(o, c.region), o.str(c.feature), o.i32(c.wall);
        o.u32(uint32_t(m.corners.size()));
        for (const auto& c : m.corners) {
            o.i32(c.piece), o.p2(c.at), o.u8(uint8_t(c.kind)), o.f64(c.size), o.f64(c.size2), o.f64(c.angle), o.flag(c.flip);
            o.p2(c.ref), o.str(c.label), o.str(c.edge), o.str(c.feature);
        }
        o.u32(uint32_t(m.flanges.size()));
        for (const auto& r : m.flanges) {
            const auto& f = r.spec;
            o.str(r.feature);
            for (double v : {f.length, f.angle, f.radius, f.offsetStart, f.offsetEnd, f.gap}) o.f64(v);
            o.u8(uint8_t(f.position)), o.flag(f.reverse), o.u8(uint8_t(f.hem));
            relief(o, f.relief);
            o.u32(uint32_t(r.edges.size()));
            for (const auto& e : r.edges) o.i32(e.piece), o.flag(e.onB), o.p2(e.q1), o.p2(e.q2), o.p2(e.out), o.str(e.name);
        }
        o.u32(uint32_t(m.holeForms.size()));
        for (const auto& h : m.holeForms) {
            o.i32(h.wall), o.p2(h.at), o.flag(h.fromB), o.u8(uint8_t(h.kind));
            o.f64(h.rHole), o.f64(h.rTop), o.f64(h.depth), o.str(h.feature), o.str(h.side), o.str(h.bottom), o.str(h.inner);
        }
        o.u32(uint32_t(m.forms.size()));
        for (const auto& f : m.forms) {
            o.i32(f.wall), o.p2(f.at), o.f64(f.angle), o.flag(f.up), o.str(f.feature), o.str(f.label);
            const auto& t = f.tool;
            o.u8(uint8_t(t.kind));
            for (double v : {t.diameter, t.topDiameter, t.height, t.length, t.width}) o.f64(v);
            o.str(t.brep), o.i32(t.base), o.u32(uint32_t(t.open.size()));
            for (int x : t.open) o.i32(x);
        }
        o.str(e.body), o.i32(shape(e.folded)), o.i32(shape(e.flat)), o.strs(e.flatBases), o.f64(e.overlap);
        o.f64(e.foldOverlap);
    }

    uint32_t state(const StatePtr& s) {
        if (auto it = stateIdx_.find(s.get()); it != stateIdx_.end()) return it->second;
        const uint32_t names = table(s->names);
        std::vector<uint32_t> sk;
        for (const auto& [id, e] : s->sketches) sk.push_back(sketchEntry(e));
        const bool hasContext = bool(s->context);
        const uint32_t ctx = hasContext ? state(s->context) : 0;
        std::vector<uint32_t> parts;
        for (const auto& p : s->assemblyParts) parts.push_back(state(p.local));
        std::vector<uint32_t> members;
        for (const auto& [id, fe] : s->frames)
            for (const auto& m : fe.members) members.push_back(state(m.second));
        std::vector<uint32_t> driveBodies;
        for (const auto& [id, de] : s->drives)
            if (de.body) driveBodies.push_back(state(de.body));
        Out o;
        o.u32(uint32_t(s->bodies.size()));
        for (const auto& b : s->bodies) o.str(b.id), o.i32(shape(b.shape)), o.strs(b.bases);
        o.u32(names);
        o.u32(uint32_t(s->sketches.size()));
        size_t i = 0;
        for (const auto& [id, e] : s->sketches) o.str(id), o.u32(sk[i++]);
        o.u32(uint32_t(s->planes.size()));
        for (const auto& [id, p] : s->planes) o.str(id), o.plane(p);
        o.u32(uint32_t(s->axes.size()));
        for (const auto& [id, a] : s->axes) o.str(id), o.p3(a.point), o.p3(a.dir);
        o.u32(uint32_t(s->csys.size()));
        for (const auto& [id, p] : s->csys) o.str(id), o.plane(p);
        o.u32(uint32_t(s->points.size()));
        for (const auto& [id, p] : s->points) o.str(id), o.p3(p);
        o.u32(uint32_t(s->curves.size()));
        for (const auto& [id, c] : s->curves) {
            o.str(id), o.i32(c.p), o.u32(uint32_t(c.U.size()));
            for (double u : c.U) o.f64(u);
            o.u32(uint32_t(c.P.size()));
            for (const auto& q : c.P) o.p3(q);
            o.flag(c.closed), o.f64(c.deviation);
        }
        o.u32(uint32_t(s->surfaces.size()));
        for (const auto& [id, f] : s->surfaces) {
            o.str(id), o.i32(f.pu), o.i32(f.pv), o.i32(f.nu), o.i32(f.nv);
            o.u32(uint32_t(f.Uu.size()));
            for (double u : f.Uu) o.f64(u);
            o.u32(uint32_t(f.Uv.size()));
            for (double u : f.Uv) o.f64(u);
            o.u32(uint32_t(f.P.size()));
            for (const auto& q : f.P) o.p3(q);
            o.flag(f.closedU), o.flag(f.closedV), o.f64(f.deviation);
        }
        o.u32(uint32_t(s->freeforms.size()));
        for (const auto& [id, e] : s->freeforms) o.str(id), o.str(freeformJson(e).dump());
        o.u32(uint32_t(s->tools.size()));
        for (const auto& [id, t] : s->tools) {
            o.str(id), o.i32(shape(t.shape)), o.strs(t.bases), o.str(t.operation), o.i32(shape(t.removed)), o.strs(t.removedBases);
            o.str(t.rebuild), o.u32(uint32_t(t.copies.size()));
            for (const auto& cp : t.copies) {
                for (double v : cp.m.r) o.f64(v);
                o.p3(cp.m.t);
                o.u32(uint32_t(cp.names.size()));
                for (const auto& [f, l] : cp.names) o.str(f), o.str(l);
            }
        }
        o.u32(uint32_t(s->threads.size()));
        for (const auto& t : s->threads) {
            o.str(t.feature), o.str(t.designation), o.flag(t.internal), o.p3(t.origin), o.p3(t.dir);
            o.f64(t.radius), o.f64(t.d), o.f64(t.pitch), o.f64(t.length), o.f64(t.height), o.f64(t.taper);
            o.flag(t.left);
        }
        o.u32(uint32_t(s->gears.size()));
        for (const auto& g : s->gears) {
            o.str(g.feature), o.flag(g.internal), o.flag(g.sector), o.f64(g.module), o.f64(g.shift), o.i32(g.teeth), o.i32(g.formed);
            o.str(g.accuracy), o.p3(g.origin), o.p3(g.dir), o.p3(g.ref), o.f64(g.width), o.f64(g.start), o.f64(g.angle);
            o.f64(g.d), o.f64(g.da), o.f64(g.df), o.i32(shape(g.fill));
            o.f64(g.beta), o.flag(g.left), o.str(g.form), o.f64(g.length);
        }
        o.u32(uint32_t(s->springs.size()));
        for (const auto& sp : s->springs) {
            o.str(sp.feature), o.p3(sp.origin), o.p3(sp.dir), o.f64(sp.pitch), o.f64(sp.turns), o.f64(sp.radius), o.f64(sp.wire);
            o.f64(sp.height);
        }
        o.flag(s->elastic != nullptr);
        if (s->elastic) elasticEntry(o, *s->elastic);
        o.flag(hasContext), o.u32(ctx);
        o.flag(s->contextError.has_value());
        if (s->contextError) o.error(*s->contextError);
        o.flag(s->sheet.has_value());
        if (s->sheet) sheetEntry(o, *s->sheet);
        o.u32(uint32_t(s->assemblyParts.size()));
        for (size_t k = 0; k < parts.size(); ++k) {
            const auto& p = s->assemblyParts[k];
            o.str(p.path), o.str(p.element), o.str(p.file);
            for (int r = 0; r < 9; ++r) o.f64(p.world.R(r / 3, r % 3));
            o.p3(p.world.t), o.u32(parts[k]);
        }
        o.u32(uint32_t(s->connections.size()));
        for (const auto& [id, r] : s->connections) o.str(id), o.str(r.dump());
        o.u32(uint32_t(s->patterns.size()));
        for (const auto& [id, list] : s->patterns) {
            o.str(id), o.u32(uint32_t(list.size()));
            for (const auto& [label, m] : list) {
                o.str(label);
                for (double x : m.r) o.f64(x);
                o.p3(m.t);
            }
        }
        o.u32(uint32_t(s->frames.size()));
        size_t mi = 0;
        for (const auto& [id, fe] : s->frames) {
            o.str(id), o.str(fe.report.dump()), o.u32(uint32_t(fe.members.size()));
            for (const auto& m : fe.members) o.str(m.first), o.u32(members[mi++]);
        }
        o.u32(uint32_t(s->dresses.size()));
        for (const auto& [id, d] : s->dresses) {
            o.str(id), o.u8(d.fillet ? 1 : 0), o.f64(d.size), o.u32(uint32_t(d.edges.size()));
            for (const auto& e : d.edges) o.p3(e.key), o.f64(e.size2), o.f64(e.angle), o.u8(e.flip ? 1 : 0);
        }
        o.u32(uint32_t(s->sprockets.size()));
        for (const auto& g : s->sprockets) {
            o.str(g.feature), o.str(g.chain), o.str(g.kind), o.flag(g.plain), o.i32(g.teeth), o.i32(g.rows);
            for (double v : {g.pitch, g.roller, g.innerWidth, g.rowPitch, g.plate, g.dd, g.De, g.Di, g.Lx, g.Dc, g.r, g.r1, g.r2, g.toothWidth, g.crownWidth, g.r3, g.h3})
                o.f64(v);
            o.p3(g.origin), o.p3(g.dir), o.p3(g.ref), o.f64(g.phase), o.i32(shape(g.fill));
        }
        o.u32(uint32_t(s->pulleys.size()));
        for (const auto& g : s->pulleys) {
            o.str(g.feature), o.str(g.kind), o.str(g.section), o.u32(uint32_t(g.steps.size()));
            for (const auto& st : g.steps) o.f64(st.dp), o.f64(st.de), o.i32(st.grooves), o.f64(st.offset), o.f64(st.width);
            for (double v : {g.Wp, g.b, g.h, g.e, g.f, g.r, g.angle, g.crown}) o.f64(v);
            o.i32(g.teeth), o.f64(g.dpMin), o.f64(g.dpMax), o.p3(g.origin), o.p3(g.dir);
        }
        o.u32(uint32_t(s->drives.size()));
        size_t di = 0;
        for (const auto& [id, de] : s->drives) {
            o.str(id), o.str(de.kind), o.plane(de.plane), o.u32(uint32_t(de.wheels.size()));
            for (const auto& w : de.wheels) {
                o.str(w.ref), o.str(w.path), o.str(w.side), o.str(w.role), o.p3(w.center), o.p3(w.axis);
                o.f64(w.radius), o.i32(w.teeth), o.f64(w.wrap), o.f64(w.ratio);
            }
            o.u32(uint32_t(de.path.size()));
            for (const auto& sg : de.path) {
                o.u8(sg.kind == drive::Seg::Kind::Arc ? 1 : 0), o.p2(sg.a), o.p2(sg.b), o.p2(sg.center), o.f64(sg.radius), o.flag(sg.ccw);
            }
            o.f64(de.pathLength), o.f64(de.length), o.i32(de.links), o.i32(de.multiplicity), o.f64(de.pitch), o.str(de.standard), o.str(de.section), o.f64(de.sag);
            o.u32(uint32_t(de.rollers.size()));
            for (const auto& r : de.rollers) o.p3(r);
            o.u32(uint32_t(de.linkPlaces.size()));
            for (const auto& l : de.linkPlaces) {
                o.str(l.id), o.str(l.element), o.str(l.file), o.flag(l.outer);
                for (int r = 0; r < 9; ++r) o.f64(l.world.R(r / 3, r % 3));
                o.p3(l.world.t);
            }
            o.flag(bool(de.body));
            if (de.body) o.u32(driveBodies[di++]);
            o.f64(de.volume), o.f64(de.mass), o.str(de.report.dump());
        }
        o.u32(uint32_t(s->molds.size()));
        for (const auto& [id, r] : s->molds) o.str(id), o.str(r.dump());
        const uint32_t idx = intern(std::move(o.b));
        stateIdx_[s.get()] = idx;
        return idx;
    }

    uint32_t eval(const EvalPtr& r) {
        if (auto it = evalIdx_.find(r.get()); it != evalIdx_.end()) return it->second;
        const bool hasState = bool(r->stateOut);
        const uint32_t st = hasState ? state(r->stateOut) : 0;
        Out o;
        o.u8(uint8_t(r->status));
        o.u32(uint32_t(r->messages.size()));
        for (const auto& m : r->messages) o.flag(m.error), o.error(m.e);
        o.flag(hasState), o.u32(st);
        o.i32(shape(r->tool));
        const uint32_t idx = intern(std::move(o.b));
        evalIdx_[r.get()] = idx;
        return idx;
    }

    Result<std::string> finish(const std::vector<std::pair<uint64_t, uint32_t>>& entries) {
        Out o;
        o.u32(uint32_t(shapes_.size()));
        if (shapes_.empty()) {
            o.str({});
        } else {
            auto blob = kernel::exchange(k_).shapesToBlob(shapes_);
            if (!blob) return blob.error();
            o.str(*blob);
        }
        o.u32(uint32_t(pool_.size()));
        for (const auto& p : pool_) o.str(p);
        o.u32(uint32_t(entries.size()));
        for (const auto& [k, i] : entries) o.u64(k), o.u32(i);
        return std::move(o.b);
    }

private:
    const kernel::Kernel& k_;
    std::vector<kernel::Shape> shapes_;
    std::map<const void*, int32_t> shapeIdx_;
    std::vector<std::string> pool_;
    std::unordered_map<std::string, uint32_t> poolIdx_;
    std::map<const void*, uint32_t> stateIdx_, evalIdx_;
};

struct Bad {
    std::string detail;
};

struct In {
    std::string_view b;
    size_t pos = 0;
    void need(size_t n) {
        if (n > b.size() - pos) throw Bad{"truncated"};
    }
    uint8_t u8() {
        need(1);
        return uint8_t(b[pos++]);
    }
    uint32_t u32() {
        need(4);
        uint32_t v = 0;
        for (int i = 0; i < 4; ++i) v |= uint32_t(uint8_t(b[pos + size_t(i)])) << (8 * i);
        pos += 4;
        return v;
    }
    int32_t i32() { return int32_t(u32()); }
    uint64_t u64() {
        need(8);
        uint64_t v = 0;
        for (int i = 0; i < 8; ++i) v |= uint64_t(uint8_t(b[pos + size_t(i)])) << (8 * i);
        pos += 8;
        return v;
    }
    double f64() {
        const uint64_t u = u64();
        double v;
        std::memcpy(&v, &u, 8);
        return v;
    }
    bool flag() {
        const uint8_t v = u8();
        if (v > 1) throw Bad{"flag"};
        return v == 1;
    }
    std::string_view view() {
        const uint32_t n = u32();
        need(n);
        std::string_view s = b.substr(pos, n);
        pos += n;
        return s;
    }
    std::string str() { return std::string(view()); }
    uint32_t count() {
        const uint32_t n = u32();
        if (n > b.size() - pos) throw Bad{"count"};
        return n;
    }
    template <typename E>
    E enumv(int maxValue) {
        const uint8_t v = u8();
        if (v > maxValue) throw Bad{"enum"};
        return E(v);
    }
    Point2 p2() {
        const double x = f64();
        return {x, f64()};
    }
    Vec3 p3() {
        const double x = f64(), y = f64();
        return {x, y, f64()};
    }
    std::vector<std::string> strs() {
        std::vector<std::string> v(count());
        for (auto& s : v) s = str();
        return v;
    }
    std::set<std::string> strSet() {
        std::set<std::string> out;
        const uint32_t n = count();
        for (uint32_t i = 0; i < n; ++i) out.insert(str());
        return out;
    }
    std::vector<int> ints() {
        std::vector<int> v(count());
        for (auto& x : v) x = i32();
        return v;
    }
    Plane plane() {
        Plane p;
        p.origin = p3(), p.x = p3(), p.y = p3(), p.normal = p3();
        return p;
    }
    Error error() {
        Error e(str());
        const uint32_t n = count();
        for (uint32_t i = 0; i < n; ++i) {
            std::string k = str();
            const uint8_t t = u8();
            if (t == 0) e.params[k] = str();
            else if (t == 1) e.params[k] = f64();
            else if (t == 2) e.params[k] = strs();
            else throw Bad{"param type"};
        }
        if (flag()) e.path = str();
        return e;
    }
    std::vector<Error> errors() {
        std::vector<Error> v(count());
        for (auto& e : v) e = error();
        return v;
    }
    void end() {
        if (pos != b.size()) throw Bad{"trailing bytes"};
    }
};

class Decoder {
public:
    std::vector<kernel::Shape> shapes;
    std::vector<std::string_view> pool;

    kernel::Shape shape(int32_t i) {
        if (i == -1) return {};
        if (i < 0 || size_t(i) >= shapes.size()) throw Bad{"shape index"};
        return shapes[size_t(i)];
    }
    static void ref(uint32_t i, uint32_t self) {
        if (i >= self) throw Bad{"pool reference"};
    }

    std::shared_ptr<const naming::NameTable> table(uint32_t i) {
        if (i >= pool.size()) throw Bad{"pool index"};
        if (auto it = tables_.find(i); it != tables_.end()) return it->second;
        In in{pool[i]};
        auto t = std::make_shared<naming::NameTable>();
        t->faces.resize(in.count());
        for (auto& f : t->faces) {
            f.body = in.i32(), f.face = in.i32(), f.base = in.str(), f.full = in.str(), f.nb = in.strSet(), f.key = in.p3();
            f.measure = in.f64();
        }
        t->edges.resize(in.count());
        for (auto& e : t->edges) {
            e.body = in.i32(), e.logical = in.i32(), e.kernelEdges = in.ints(), e.f1 = in.i32(), e.f2 = in.i32(), e.ends = in.strSet();
            e.full = in.str(), e.key = in.p3(), e.measure = in.f64();
        }
        t->vertices.resize(in.count());
        for (auto& v : t->vertices) {
            v.body = in.i32(), v.vertex = in.i32(), v.faces = in.ints(), v.full = in.str(), v.key = in.p3();
            v.special = v.faces.size() < 3;
        }
        const uint32_t nn = in.count();
        for (uint32_t k = 0; k < nn; ++k) {
            std::string n = in.str();
            naming::EntityRef r;
            r.kind = in.enumv<naming::EntityKind>(2);
            r.index = in.i32();
            t->byName.emplace(std::move(n), r);
        }
        t->warnings = in.errors();
        const uint32_t ns = in.count();
        for (uint32_t k = 0; k < ns; ++k) {
            std::string p = in.str();
            naming::NameTable::Sub sub;
            const bool has = in.flag();
            const uint32_t ti = in.u32();
            if (has) {
                ref(ti, i);
                sub.table = table(ti);
            }
            sub.face0 = in.i32(), sub.edge0 = in.i32(), sub.vertex0 = in.i32();
            t->subs.emplace(std::move(p), std::move(sub));
        }
        in.end();
        tables_[i] = t;
        return t;
    }

    static sketch::Loop loop(In& in) {
        sketch::Loop l;
        l.segments.resize(in.count());
        for (auto& s : l.segments) {
            s.id = in.str(), s.kind = in.enumv<sketch::Segment::Kind>(4), s.p1 = in.p2(), s.p2 = in.p2(), s.center = in.p2();
            s.radius = in.f64(), s.minorRadius = in.f64(), s.angle = in.f64(), s.start = in.p2(), s.end = in.p2();
            s.reversed = in.flag();
        }
        return l;
    }

    const SketchEntry& sketchEntry(uint32_t i) {
        if (i >= pool.size()) throw Bad{"pool index"};
        if (auto it = sketches_.find(i); it != sketches_.end()) return it->second;
        In in{pool[i]};
        SketchEntry e;
        sketch::SketchResult& r = e.result;
        r.status = in.enumv<sketch::SketchStatus>(5);
        const bool hasDof = in.flag();
        const int dof = in.i32();
        if (hasDof) r.dof = dof;
        const uint32_t ne = in.count();
        for (uint32_t k = 0; k < ne; ++k) {
            std::string id = in.str();
            r.entityState[id] = in.enumv<sketch::EntityState>(2);
        }
        r.conflicts.resize(in.count());
        for (auto& c : r.conflicts) c.ids = in.strs(), c.suggested = in.str(), c.undetermined = in.flag(), c.arcs = in.strs(), c.explanation = in.str();
        r.redundant = in.strs();
        r.redundantGroups.resize(in.count());
        for (auto& c : r.redundantGroups) c.ids = in.strs(), c.suggested = in.str(), c.arcs = in.strs(), c.explanation = in.str();
        r.unsatisfied = in.strs();
        for (uint32_t k = 0, n = in.count(); k < n; ++k) {
            std::string id = in.str();
            r.state.points[id] = in.p2();
        }
        for (uint32_t k = 0, n = in.count(); k < n; ++k) {
            std::string id = in.str();
            r.state.radii[id] = in.f64();
        }
        for (uint32_t k = 0, n = in.count(); k < n; ++k) {
            std::string id = in.str();
            sketch::SolvedState::EllipseShape el;
            el.rx = in.f64(), el.ry = in.f64(), el.angle = in.f64();
            r.state.ellipses[id] = el;
        }
        for (uint32_t k = 0, n = in.count(); k < n; ++k) {
            std::string id = in.str();
            r.reference[id] = in.f64();
        }
        r.errors = in.errors();
        r.messages = in.errors();
        r.profiles.regions.resize(in.count());
        for (auto& g : r.profiles.regions) {
            g.regionId = in.str(), g.depth = in.i32();
            g.outer = loop(in);
            g.holes.resize(in.count());
            for (auto& h : g.holes) h = loop(in);
            g.area = in.f64(), g.interiorPoint = in.p2();
        }
        r.profiles.messages = in.errors();
        e.frame = in.plane();
        for (uint32_t k = 0, n = in.count(); k < n; ++k) {
            std::string id = in.str();
            sketch::Projection p;
            p.kind = in.enumv<sketch::Projection::Kind>(6);
            for (double* v : {&p.px, &p.py, &p.x1, &p.y1, &p.x2, &p.y2, &p.cx, &p.cy, &p.r, &p.sx, &p.sy, &p.ex, &p.ey, &p.rx, &p.ry, &p.angle})
                *v = in.f64();
            if (p.kind == sketch::Projection::Kind::Spline) {
                spline::Curve& c = p.spline;
                c.degree = in.i32();
                c.poles.resize(in.count());
                for (auto& q : c.poles) q = in.p2();
                c.weights.resize(in.count());
                for (auto& w : c.weights) w = in.f64();
                c.knots.resize(in.count());
                for (auto& k : c.knots) k = in.f64();
                c.mults = in.ints(), c.periodic = in.flag();
            }
            e.projections[id] = p;
        }
        for (auto* list : {&e.curves, &e.constructionCurves}) {
            list->resize(in.count());
            for (auto& c : *list) {
                c.id = in.str(), c.kind = in.enumv<WorldCurve::Kind>(2), c.a = in.p3(), c.b = in.p3(), c.center = in.p3(), c.axis = in.p3();
                c.radius = in.f64();
            }
        }
        for (size_t n = in.count(); n > 0; --n) {
            std::string id = in.str();
            e.points[id] = in.p3();
        }
        if (in.flag()) {
            auto sp = std::make_shared<sketch3d::Solution>();
            sp->status = in.enumv<sketch::SketchStatus>(5);
            sp->dof = in.i32();
            for (uint32_t k = 0, n = in.count(); k < n; ++k) {
                std::string id = in.str();
                sp->points[id] = in.p3();
            }
            sp->curves.resize(in.count());
            for (auto& c : sp->curves) {
                c.id = in.str(), c.type = in.enumv<sketch3d::EntityType>(3), c.construction = in.flag();
                c.a = in.p3(), c.b = in.p3(), c.center = in.p3(), c.normal = in.p3(), c.radius = in.f64();
                c.spline.p = in.i32();
                c.spline.U.resize(in.count());
                for (auto& u : c.spline.U) u = in.f64();
                c.spline.P.resize(in.count());
                for (auto& q : c.spline.P) q = in.p3();
                if (c.type == sketch3d::EntityType::Spline && (c.spline.p < 1 || c.spline.U.size() != c.spline.P.size() + size_t(c.spline.p) + 1))
                    throw Bad{"sketch3d curve"};
            }
            sp->conflicts.resize(in.count());
            for (auto& c : sp->conflicts) c.ids = in.strs(), c.suggested = in.str(), c.undetermined = in.flag();
            sp->redundant = in.strs();
            sp->messages = in.errors();
            e.space = std::move(sp);
        }
        in.end();
        return sketches_.emplace(i, std::move(e)).first->second;
    }

    static sheet::Region region(In& in) {
        auto loopIn = [&] {
            sheet::Loop l(in.count());
            for (auto& g : l) {
                g.kind = in.enumv<sheet::Seg::Kind>(3), g.a = in.p2(), g.b = in.p2(), g.c = in.p2(), g.r = in.f64();
                g.rev = in.flag(), g.label = in.str();
                if (g.kind != sheet::Seg::Kind::Spline) continue;
                spline::Curve& c = g.curve;
                c.degree = in.i32();
                c.poles.resize(in.count());
                for (auto& p : c.poles) p = in.p2();
                c.weights.resize(in.count());
                for (auto& w : c.weights) w = in.f64();
                c.knots.resize(in.count());
                for (auto& k : c.knots) k = in.f64();
                c.mults = in.ints();
            }
            return l;
        };
        sheet::Region r;
        r.outer = loopIn();
        r.holes.resize(in.count());
        for (auto& h : r.holes) h = loopIn();
        return r;
    }

    sheet::Perforation perf(In& in) {
        sheet::Perforation p;
        p.on = in.flag(), p.slot = in.f64(), p.bridge = in.f64();
        return p;
    }
    sheet::BendRelief relief(In& in) {
        sheet::BendRelief r;
        r.on = in.flag(), r.width = in.f64(), r.straight = in.flag(), r.depth = in.f64(), r.bottom = in.flag(), r.bottomRadius = in.f64();
        r.edge = in.flag(), r.edgeRadius = in.f64();
        return r;
    }
    sheet::EdgeRelief edge(In& in) {
        sheet::EdgeRelief r;
        r.on = in.flag(), r.width = in.f64(), r.overrun = in.flag(), r.gap = in.f64(), r.inner = in.flag(), r.innerRadius = in.f64();
        r.edge = in.flag(), r.edgeRadius = in.f64();
        return r;
    }
    sheet::NeighbourTrim trim(In& in) {
        sheet::NeighbourTrim t;
        t.on = in.flag(), t.gap = in.f64();
        return t;
    }

    static elastic::State elasticState(In& in) {
        elastic::State st;
        st.deformation = in.f64(), st.value = in.f64(), st.force = in.f64(), st.stiffness = in.f64(), st.stress = in.f64();
        st.free = in.flag(), st.beyond = in.flag();
        return st;
    }
    static ElasticEntry elasticEntry(In& in) {
        ElasticEntry e;
        elastic::Params& p = e.params;
        p.kind = elastic::Kind(in.i32());
        for (double* v : {&p.d, &p.D, &p.n, &p.n1, &p.n3, &p.c1, &p.d1, &p.L0, &p.F0, &p.hook}) *v = in.f64();
        p.springClass = in.i32(), p.grade = in.i32(), p.wire = elastic::Wire(in.i32()), p.ends = elastic::Ends(in.i32());
        p.vmax = in.f64(), p.leftHand = in.flag(), p.leg1 = in.f64(), p.leg2 = in.f64(), p.gap = in.f64();
        for (double* v : {&p.De, &p.Di, &p.t, &p.h0}) *v = in.f64();
        p.series = in.i32(), p.parallel = in.i32();
        for (double* v : {&p.flat, &p.edgeRadius, &p.width, &p.thickness, &p.length, &p.efficiency, &p.allowStress}) *v = in.f64();
        p.table.resize(in.count());
        for (auto& t : p.table) t.deformation = in.f64(), t.force = in.f64();
        p.stiffness = in.f64(), p.stressPerForce = in.f64(), p.stretch = in.flag(), p.limit = in.f64();
        elastic::Material& m = e.material;
        m.name = in.str(), m.E = in.f64(), m.nu = in.f64(), m.G = in.f64(), m.Rm = in.f64(), m.density = in.f64();
        if (in.flag()) {
            elastic::Spring sp;
            sp.kind = elastic::Kind(in.i32());
            for (double* v : {&sp.c, &sp.c1, &sp.G, &sp.index, &sp.k, &sp.free, &sp.limitDeformation, &sp.limitValue, &sp.F3,
                              &sp.tau3, &sp.allowed, &sp.pitch, &sp.developed, &sp.mass})
                *v = in.f64();
            sp.checks.resize(in.count());
            for (auto& c : sp.checks) c.code = in.str(), c.ok = in.flag(), c.value = in.f64(), c.limit = in.f64();
            e.spring = std::move(sp);
        }
        if (in.flag()) {
            elastic::Working w;
            w.p1 = elasticState(in), w.p2 = elasticState(in), w.p3 = elasticState(in);
            e.working = w;
        }
        e.points.resize(in.count());
        for (auto& v : e.points) v = in.f64();
        e.state = in.str();
        if (in.flag()) e.value = in.f64();
        if (in.flag()) e.current = elasticState(in);
        e.messages.resize(in.count());
        for (auto& m2 : e.messages) m2.error = in.flag(), m2.e = in.error();
        return e;
    }
    SheetEntry sheetEntry(In& in) {
        auto m = std::make_shared<sheet::Model>();
        m->params.thickness = in.f64(), m->params.radius = in.f64(), m->params.kFactor = in.f64();
        m->params.relief = relief(in), m->params.edge = edge(in), m->params.trim = trim(in);
        m->params.perf = perf(in);
        for (int k = 0; k < 9; ++k) m->root.linear()(k / 3, k % 3) = in.f64();
        m->root.translation() = in.p3();
        m->pieces.resize(in.count());
        for (auto& p : m->pieces) {
            p.kind = in.enumv<sheet::Piece::Kind>(3), p.feature = in.str(), p.parent = in.i32();
            p.region = region(in);
            p.ops.resize(in.count());
            for (auto& op : p.ops) {
                op.kind = in.enumv<sheet::PieceOp::Kind>(3), op.region = region(in);
                op.minus.resize(in.count());
                for (auto& r : op.minus) r = region(in);
            }
            p.faceA = in.str(), p.faceB = in.str(), p.origin = in.p2(), p.axis = in.p2(), p.out = in.p2();
            for (double* v : {&p.w0, &p.w1, &p.ba, &p.angle, &p.radius}) *v = in.f64();
            p.up = in.flag();
            for (auto* l : {&p.faceIn, &p.faceOut, &p.faceL, &p.faceR, &p.faceS, &p.faceE}) *l = in.str();
            if (in.flag()) p.perf = perf(in);
            if (in.flag()) p.edge = edge(in);
            if (in.flag()) p.trim = trim(in);
            p.perfSlot = in.str(), p.perfEdge = in.str();
            p.steps = in.i32();
            p.radius2 = in.f64();
            p.roll.kind = in.enumv<kernel::DevelopMap::Kind>(2), p.roll.origin = in.p3(), p.roll.axis = in.p3(), p.roll.xRef = in.p3();
            p.roll.radius = in.f64(), p.roll.halfAngle = in.f64();
            p.ruled.ca = in.p3(), p.ruled.cb = in.p3(), p.ruled.normal = in.p3(), p.ruled.xRef = in.p3();
            p.ruled.ra = in.f64(), p.ruled.rb = in.f64();
            for (uint32_t k = 0, n = in.count(); k < n; ++k) {
                p.ruled.pa.push_back(in.p3()), p.ruled.pb.push_back(in.p3()), p.ruled.nk.push_back(in.p3());
            }
            p.ruled.open = in.u8() != 0;
        }
        m->cuts.resize(in.count());
        for (auto& c : m->cuts) c.region = region(in), c.feature = in.str(), c.wall = in.i32();
        m->corners.resize(in.count());
        for (auto& c : m->corners) {
            c.piece = in.i32(), c.at = in.p2(), c.kind = in.enumv<sheet::Corner::Kind>(1);
            c.size = in.f64(), c.size2 = in.f64(), c.angle = in.f64(), c.flip = in.flag();
            c.ref = in.p2(), c.label = in.str(), c.edge = in.str(), c.feature = in.str();
        }
        m->flanges.resize(in.count());
        for (auto& r : m->flanges) {
            auto& f = r.spec;
            r.feature = in.str();
            for (double* v : {&f.length, &f.angle, &f.radius, &f.offsetStart, &f.offsetEnd, &f.gap}) *v = in.f64();
            f.position = in.enumv<sheet::Position>(2), f.reverse = in.flag();
            f.hem = in.enumv<sheet::Hem>(4);
            f.relief = relief(in);
            r.edges.resize(in.count());
            for (auto& e : r.edges) e.piece = in.i32(), e.onB = in.flag(), e.q1 = in.p2(), e.q2 = in.p2(), e.out = in.p2(), e.name = in.str();
        }
        m->holeForms.resize(in.count());
        for (auto& h : m->holeForms) {
            h.wall = in.i32(), h.at = in.p2(), h.fromB = in.flag(), h.kind = in.enumv<sheet::HoleForm::Kind>(1);
            h.rHole = in.f64(), h.rTop = in.f64(), h.depth = in.f64(), h.feature = in.str();
            h.side = in.str(), h.bottom = in.str(), h.inner = in.str();
        }
        m->forms.resize(in.count());
        for (auto& f : m->forms) {
            f.wall = in.i32(), f.at = in.p2(), f.angle = in.f64(), f.up = in.flag(), f.feature = in.str(), f.label = in.str();
            auto& t = f.tool;
            t.kind = in.enumv<sheet::FormTool::Kind>(4);
            for (double* v : {&t.diameter, &t.topDiameter, &t.height, &t.length, &t.width}) *v = in.f64();
            t.brep = in.str(), t.base = in.i32();
            t.open.resize(in.count());
            for (auto& x : t.open) x = in.i32();
        }
        SheetEntry e;
        e.model = m;
        e.body = in.str(), e.folded = shape(in.i32()), e.flat = shape(in.i32()), e.flatBases = in.strs(), e.overlap = in.f64();
        e.foldOverlap = in.f64();
        return e;
    }

    StatePtr state(uint32_t i) {
        if (i >= pool.size()) throw Bad{"pool index"};
        if (auto it = states_.find(i); it != states_.end()) return it->second;
        In in{pool[i]};
        auto s = std::make_shared<PartState>();
        s->bodies.resize(in.count());
        for (auto& b : s->bodies) b.id = in.str(), b.shape = shape(in.i32()), b.bases = in.strs();
        const uint32_t names = in.u32();
        ref(names, i);
        s->names = *table(names);
        for (uint32_t k = 0, n = in.count(); k < n; ++k) {
            std::string id = in.str();
            const uint32_t si = in.u32();
            ref(si, i);
            s->sketches[id] = sketchEntry(si);
        }
        for (uint32_t k = 0, n = in.count(); k < n; ++k) {
            std::string id = in.str();
            s->planes[id] = in.plane();
        }
        for (uint32_t k = 0, n = in.count(); k < n; ++k) {
            std::string id = in.str();
            RefAxis a;
            a.point = in.p3(), a.dir = in.p3();
            s->axes[id] = a;
        }
        for (uint32_t k = 0, n = in.count(); k < n; ++k) {
            std::string id = in.str();
            s->csys[id] = in.plane();
        }
        for (uint32_t k = 0, n = in.count(); k < n; ++k) {
            std::string id = in.str();
            s->points[id] = in.p3();
        }
        for (uint32_t k = 0, n = in.count(); k < n; ++k) {
            std::string id = in.str();
            approx::Curve3 c;
            c.p = in.i32();
            c.U.resize(in.count());
            for (auto& u : c.U) u = in.f64();
            c.P.resize(in.count());
            for (auto& q : c.P) q = in.p3();
            c.closed = in.flag(), c.deviation = in.f64();
            if (c.p < 1 || c.U.size() != c.P.size() + size_t(c.p) + 1) throw Bad{"curve"};
            s->curves[id] = std::move(c);
        }
        for (uint32_t k = 0, n = in.count(); k < n; ++k) {
            std::string id = in.str();
            approx::Surface3 f;
            f.pu = in.i32(), f.pv = in.i32(), f.nu = in.i32(), f.nv = in.i32();
            f.Uu.resize(in.count());
            for (auto& u : f.Uu) u = in.f64();
            f.Uv.resize(in.count());
            for (auto& u : f.Uv) u = in.f64();
            f.P.resize(in.count());
            for (auto& q : f.P) q = in.p3();
            f.closedU = in.flag(), f.closedV = in.flag(), f.deviation = in.f64();
            if (f.pu < 1 || f.pv < 1 || f.nu < 2 || f.nv < 2 || f.P.size() != size_t(f.nu) * size_t(f.nv) ||
                f.Uu.size() != size_t(f.nu + f.pu + 1) || f.Uv.size() != size_t(f.nv + f.pv + 1))
                throw Bad{"surface"};
            s->surfaces[id] = std::move(f);
        }
        for (uint32_t k = 0, n = in.count(); k < n; ++k) {
            std::string id = in.str();
            s->freeforms[id] = freeformFrom(Json::parse(in.str()));
        }
        for (uint32_t k = 0, n = in.count(); k < n; ++k) {
            std::string id = in.str();
            ToolEntry t;
            t.shape = shape(in.i32()), t.bases = in.strs(), t.operation = in.str();
            t.removed = shape(in.i32()), t.removedBases = in.strs();
            t.rebuild = in.str();
            t.copies.resize(in.count());
            for (auto& cp : t.copies) {
                for (double& v : cp.m.r) v = in.f64();
                cp.m.t = in.p3();
                cp.names.resize(in.count());
                for (auto& [f, l] : cp.names) f = in.str(), l = in.str();
            }
            s->tools[id] = std::move(t);
        }
        s->threads.resize(in.count());
        for (auto& t : s->threads) {
            t.feature = in.str(), t.designation = in.str(), t.internal = in.flag(), t.origin = in.p3(), t.dir = in.p3();
            t.radius = in.f64(), t.d = in.f64(), t.pitch = in.f64(), t.length = in.f64(), t.height = in.f64(), t.taper = in.f64();
            t.left = in.flag();
        }
        s->gears.resize(in.count());
        for (auto& g : s->gears) {
            g.feature = in.str(), g.internal = in.flag(), g.sector = in.flag(), g.module = in.f64(), g.shift = in.f64();
            g.teeth = in.i32(), g.formed = in.i32();
            g.accuracy = in.str(), g.origin = in.p3(), g.dir = in.p3(), g.ref = in.p3(), g.width = in.f64(), g.start = in.f64();
            g.angle = in.f64(), g.d = in.f64(), g.da = in.f64(), g.df = in.f64(), g.fill = shape(in.i32());
            g.beta = in.f64(), g.left = in.flag(), g.form = in.str(), g.length = in.f64();
        }
        s->springs.resize(in.count());
        for (auto& sp : s->springs) {
            sp.feature = in.str(), sp.origin = in.p3(), sp.dir = in.p3(), sp.pitch = in.f64(), sp.turns = in.f64();
            sp.radius = in.f64(), sp.wire = in.f64(), sp.height = in.f64();
        }
        if (in.flag()) s->elastic = std::make_shared<const ElasticEntry>(elasticEntry(in));
        const bool hasContext = in.flag();
        const uint32_t ctx = in.u32();
        if (hasContext) {
            ref(ctx, i);
            s->context = state(ctx);
        }
        if (in.flag()) s->contextError = in.error();
        if (in.flag()) s->sheet = sheetEntry(in);
        s->assemblyParts.resize(in.count());
        for (auto& p : s->assemblyParts) {
            p.path = in.str();
            p.element = in.str();
            p.file = in.str();
            for (int r = 0; r < 9; ++r) p.world.R(r / 3, r % 3) = in.f64();
            p.world.t = in.p3();
            const uint32_t li = in.u32();
            ref(li, i);
            p.local = state(li);
        }
        for (uint32_t k = 0, n = in.count(); k < n; ++k) {
            std::string id = in.str();
            s->connections[id] = Json::parse(in.str());
        }
        for (uint32_t k = 0, n = in.count(); k < n; ++k) {
            std::string id = in.str();
            auto& list = s->patterns[id];
            list.resize(in.count());
            for (auto& [label, m] : list) {
                label = in.str();
                for (double& x : m.r) x = in.f64();
                m.t = in.p3();
            }
        }
        for (uint32_t k = 0, n = in.count(); k < n; ++k) {
            std::string id = in.str();
            FrameEntry& fe = s->frames[id];
            fe.report = Json::parse(in.str());
            fe.members.resize(in.count());
            for (auto& m : fe.members) {
                m.first = in.str();
                const uint32_t si = in.u32();
                ref(si, i);
                m.second = state(si);
            }
        }
        for (uint32_t k = 0, n = in.count(); k < n; ++k) {
            DressEntry& d = s->dresses[in.str()];
            d.fillet = in.u8() != 0;
            d.size = in.f64();
            d.edges.resize(in.count());
            for (auto& e : d.edges) e.key = in.p3(), e.size2 = in.f64(), e.angle = in.f64(), e.flip = in.u8() != 0;
        }
        s->sprockets.resize(in.count());
        for (auto& g : s->sprockets) {
            g.feature = in.str(), g.chain = in.str(), g.kind = in.str(), g.plain = in.flag(), g.teeth = in.i32(), g.rows = in.i32();
            for (double* v : {&g.pitch, &g.roller, &g.innerWidth, &g.rowPitch, &g.plate, &g.dd, &g.De, &g.Di, &g.Lx, &g.Dc, &g.r, &g.r1, &g.r2,
                              &g.toothWidth, &g.crownWidth, &g.r3, &g.h3})
                *v = in.f64();
            g.origin = in.p3(), g.dir = in.p3(), g.ref = in.p3(), g.phase = in.f64(), g.fill = shape(in.i32());
        }
        s->pulleys.resize(in.count());
        for (auto& g : s->pulleys) {
            g.feature = in.str(), g.kind = in.str(), g.section = in.str();
            g.steps.resize(in.count());
            for (auto& st : g.steps) st.dp = in.f64(), st.de = in.f64(), st.grooves = in.i32(), st.offset = in.f64(), st.width = in.f64();
            for (double* v : {&g.Wp, &g.b, &g.h, &g.e, &g.f, &g.r, &g.angle, &g.crown}) *v = in.f64();
            g.teeth = in.i32(), g.dpMin = in.f64(), g.dpMax = in.f64(), g.origin = in.p3(), g.dir = in.p3();
        }
        for (uint32_t k = 0, n = in.count(); k < n; ++k) {
            DriveEntry& de = s->drives[in.str()];
            de.kind = in.str(), de.plane = in.plane();
            de.wheels.resize(in.count());
            for (auto& w : de.wheels) {
                w.ref = in.str(), w.path = in.str(), w.side = in.str(), w.role = in.str(), w.center = in.p3(), w.axis = in.p3();
                w.radius = in.f64(), w.teeth = in.i32(), w.wrap = in.f64(), w.ratio = in.f64();
            }
            de.path.resize(in.count());
            for (auto& sg : de.path) {
                sg.kind = in.u8() != 0 ? drive::Seg::Kind::Arc : drive::Seg::Kind::Line;
                sg.a = in.p2(), sg.b = in.p2(), sg.center = in.p2(), sg.radius = in.f64(), sg.ccw = in.flag();
            }
            de.pathLength = in.f64(), de.length = in.f64(), de.links = in.i32(), de.multiplicity = in.i32(), de.pitch = in.f64(), de.standard = in.str();
            de.section = in.str(), de.sag = in.f64();
            de.rollers.resize(in.count());
            for (auto& r : de.rollers) r = in.p3();
            de.linkPlaces.resize(in.count());
            for (auto& l : de.linkPlaces) {
                l.id = in.str(), l.element = in.str(), l.file = in.str(), l.outer = in.flag();
                for (int r = 0; r < 9; ++r) l.world.R(r / 3, r % 3) = in.f64();
                l.world.t = in.p3();
            }
            if (in.flag()) {
                const uint32_t si = in.u32();
                ref(si, i);
                de.body = state(si);
            }
            de.volume = in.f64(), de.mass = in.f64(), de.report = Json::parse(in.str());
        }
        for (uint32_t k = 0, n = in.count(); k < n; ++k) {
            std::string id = in.str();
            s->molds[id] = Json::parse(in.str());
        }
        in.end();
        states_[i] = s;
        return s;
    }

    EvalPtr eval(uint32_t i) {
        if (i >= pool.size()) throw Bad{"pool index"};
        if (auto it = evals_.find(i); it != evals_.end()) return it->second;
        In in{pool[i]};
        auto r = std::make_shared<EvalResult>();
        r->status = in.enumv<FeatureStatus>(4);
        r->messages.resize(in.count());
        for (auto& m : r->messages) m.error = in.flag(), m.e = in.error();
        const bool hasState = in.flag();
        const uint32_t st = in.u32();
        if (hasState) {
            ref(st, i);
            r->stateOut = state(st);
        }
        r->tool = shape(in.i32());
        in.end();
        evals_[i] = r;
        return r;
    }

private:
    std::map<uint32_t, std::shared_ptr<const naming::NameTable>> tables_;
    std::map<uint32_t, SketchEntry> sketches_;
    std::map<uint32_t, StatePtr> states_;
    std::map<uint32_t, EvalPtr> evals_;
};

}

Result<std::string> writeCacheEntries(const kernel::Kernel& k, const CacheEntries& entries) {
    Encoder enc(k);
    std::vector<std::pair<uint64_t, uint32_t>> list;
    for (const auto& [key, r] : entries)
        if (r) list.push_back({key, enc.eval(r)});
    return enc.finish(list);
}

Result<CacheEntries> readCacheEntries(const kernel::Kernel& k, std::string_view bytes) {
    try {
        In in{bytes};
        Decoder dec;
        const uint32_t nShapes = in.u32();
        const std::string_view blob = in.view();
        if (nShapes > 0) {
            auto shapes = kernel::exchange(k).shapesFromBlob(std::string(blob));
            if (!shapes) return Error("REGEN_CACHE_INVALID").with("detail", "shapes: " + shapes.error().code);
            if (shapes->size() != nShapes) return Error("REGEN_CACHE_INVALID").with("detail", std::string("shape count"));
            dec.shapes = std::move(*shapes);
        }
        dec.pool.resize(in.count());
        for (auto& p : dec.pool) p = in.view();
        CacheEntries out(in.count());
        for (auto& [key, r] : out) {
            key = in.u64();
            r = dec.eval(in.u32());
        }
        in.end();
        return out;
    } catch (const Bad& b) {
        return Error("REGEN_CACHE_INVALID").with("detail", b.detail);
    }
}

}
