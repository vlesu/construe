// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "fcstd/export_internal.h"

#include "base_util/charconv.h"
#include "base_geom/constants.h"

#include "regen/tables.h"
#include "sketch/sketch.h"
#include "kernel/algorithms.h"
#include "kernel/kernel_boolean.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_build.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_measure.h"
#include "kernel/operation_params.h"
#include "kernel/queries.h"

#include <charconv>
#include <functional>
#include <set>
#include <cmath>

namespace construe::fcstd::xp {

namespace {

using Result_ = std::variant<std::vector<write::Object>, Unmapped>;

Unmapped unmapped(const std::string& reason) { return Unmapped{reason}; }

std::string str(const Json& j, const std::string& key, const std::string& fallback = {}) {
    return j.contains(key) && j[key].is_string() ? j[key].get<std::string>() : fallback;
}
bool flag(const Json& j, const std::string& key) { return j.contains(key) && j[key].is_boolean() && j[key].get<bool>(); }

double pitchOf(const std::string& s) {
    const size_t x = s.find('x');
    double v = 0;
    if (x != std::string::npos) parseDouble(s.data() + x + 1, s.data() + s.size(), v);
    return v;
}

struct Obj {
    write::Object o;
    std::vector<std::pair<std::string, std::string>> exprs;

    Obj(const std::string& name, const std::string& type, const doc::Feature& f) {
        o.name = name;
        o.type = type;
        o.props.push_back(write::string("Label", f.name()));
    }
    void add(write::Prop p) { o.props.push_back(std::move(p)); }
    void field(Ctx& c, const std::string& prop, const std::string& text, std::optional<expr::Dim> dim, const std::string& type,
               double scale = 1.0, const std::string& fallback = {}) {
        double v = c.value(text, dim).value_or(0) * scale;
        if (type.find("Integer") != std::string::npos) {
            add(write::integer(prop, std::llround(v), type));
        } else {
            add(write::real(prop, v, type));
        }
        (void)fallback;
        if (auto b = c.binding(text, dim, prop)) exprs.push_back({prop, *b});
    }
    std::vector<write::Object> done() {
        if (!exprs.empty()) o.props.push_back(write::expressions(exprs));
        return {o};
    }
};

std::optional<std::string> sketchObject(Ctx& c, const Json& j, const std::string& key = "sketch") {
    const std::string id = str(j, key);
    auto it = c.objectOf.find(id);
    if (id.empty() || it == c.objectOf.end()) return std::nullopt;
    return it->second;
}

std::optional<std::pair<std::string, std::string>> lineLink(Ctx& c, const Json& ref) {
    if (ref.contains("datum")) {
        auto it = c.originOf.find(ref["datum"].get<std::string>());
        if (it == c.originOf.end()) return std::nullopt;
        return std::make_pair(it->second, std::string());
    }
    if (ref.contains("edge")) {
        auto subs = c.edgeSubs({ref["edge"].get<std::string>()});
        if (!subs || subs->size() != 1) return std::nullopt;
        return std::make_pair(c.prevSolid, (*subs)[0]);
    }
    return std::nullopt;
}

std::optional<std::pair<std::string, std::string>> faceAxisEdge(Ctx& c, const std::string& face, bool* flip) {
    auto st = c.stateAfter(c.prevFeature);
    if (!st) return std::nullopt;
    const auto r = naming::resolve(face, naming::EntityKind::Face, st->names);
    if (naming::refFate(r, true) != naming::RefFate::Resolved || r.entities.size() != 1) return std::nullopt;
    const int fi = r.entities[0].index;
    const auto& fe = st->names.faces[size_t(fi)];
    const auto& body = st->bodies[size_t(fe.body)].shape;
    const auto si = kernel::geometry(c.k).faceSurface(body, fe.face);
    if (si.kind != kernel::SurfaceInfo::Kind::Cylinder && si.kind != kernel::SurfaceInfo::Kind::Cone) return std::nullopt;
    const Vec3 dir = si.dir.normalized();
    for (const auto& e : st->names.edges) {
        if (e.body != fe.body || (e.f1 != fi && e.f2 != fi)) continue;
        const auto ci = kernel::geometry(c.k).edgeCurve(body, e.logical);
        if (ci.kind != kernel::CurveInfo::Kind::Circle || ci.axis.normalized().cross(dir).norm() > 1e-9) continue;
        if ((ci.center - si.point).cross(dir).norm() > FCSTD_GEOM_TOL * std::max(1.0, ci.radius)) continue;
        *flip = ci.axis.dot(dir) < 0;
        if (!c.staticBase && c.byNames)
            if (auto el = edgeElement(c, e.full)) return std::make_pair(el->first, ";" + el->second + ".");
        auto subs = c.edgeSubs({e.full});
        if (!subs || subs->size() != 1) return std::nullopt;
        return std::make_pair(c.prevSolid, (*subs)[0]);
    }
    return std::nullopt;
}

std::optional<std::pair<std::string, std::string>> planeLink(Ctx& c, const Json& ref) {
    if (ref.contains("datum")) {
        auto it = c.originOf.find(ref["datum"].get<std::string>());
        if (it == c.originOf.end()) return std::nullopt;
        return std::make_pair(it->second, std::string());
    }
    if (ref.contains("face")) {
        auto subs = c.faceSubs({ref["face"].get<std::string>()});
        if (!subs || subs->size() != 1) return std::nullopt;
        return std::make_pair(c.prevSolid, (*subs)[0]);
    }
    if (ref.contains("feature")) {
        auto it = c.objectOf.find(ref["feature"].get<std::string>());
        if (it == c.objectOf.end()) return std::nullopt;
        return std::make_pair(it->second, std::string());
    }
    return std::nullopt;
}

std::optional<double> offsetSign(Ctx& c, const doc::Feature& f, const Json& j, const Json& ref, double offset) {
    if (ref.contains("datum") || ref.contains("feature")) return -1.0;
    if (!ref.contains("face")) return std::nullopt;
    auto before = c.stateAfter(c.prevFeature);
    auto self = c.stateAfter(f.id());
    if (!before || !self) return std::nullopt;
    const auto r = naming::resolve(ref["face"].get<std::string>(), naming::EntityKind::Face, before->names);
    if (naming::refFate(r, true) != naming::RefFate::Resolved || r.entities.size() != 1) return std::nullopt;
    const auto& fe = before->names.faces[size_t(r.entities[0].index)];
    const kernel::Shape& body = before->bodies[size_t(fe.body)].shape;
    if (kernel::geometry(c.k).faceSurface(body, fe.face).kind != kernel::SurfaceInfo::Kind::Plane) return std::nullopt;
    auto tool = self->tools.find(f.id());
    auto sk = self->sketches.find(str(j, "sketch"));
    if (tool == self->tools.end() || sk == self->sketches.end()) return std::nullopt;
    const Vec3 d = str(j, "direction") == "reverse" ? Vec3(-sk->second.frame.normal) : sk->second.frame.normal;
    kernel::Motion m;
    m.t = d * offset;
    auto moved = kernel::build(c.k).transform(tool->second.shape, m);
    if (!moved) return std::nullopt;
    const auto dist = kernel::measure(c.k).shapeDistance(moved->shape, {}, body, {kernel::SubShapeRef::Kind::Face, fe.face});
    return dist.distance <= FCSTD_GEOM_TOL * std::max(1.0, std::abs(offset)) ? -1.0 : 1.0;
}

std::optional<std::vector<std::string>> originals(Ctx& c, const Json& j, std::string* why) {
    std::vector<std::string> out;
    for (const auto& id : j.value("features", Json::array())) {
        auto it = c.objectOf.find(id.get<std::string>());
        if (it == c.objectOf.end()) return *why = "original:" + id.get<std::string>(), std::nullopt;
        if (std::find(out.begin(), out.end(), it->second) == out.end()) out.push_back(it->second);
    }
    if (out.empty()) return *why = "noOriginals", std::nullopt;
    return out;
}

std::optional<double> throughAllLength(Ctx& c, const doc::Feature& f, const Json& j) {
    if (!c.regen || !c.element) return std::nullopt;
    regen::StatePtr before = c.regen->initial;
    for (const auto& fp : c.element->features()) {
        if (fp->id() == f.id()) break;
        if (auto st = c.stateAfter(fp->id())) before = st;
    }
    auto self = c.stateAfter(f.id());
    if (!before || before->bodies.empty() || !self) return std::nullopt;
    auto sk = self->sketches.find(str(j, "sketch"));
    if (sk == self->sketches.end()) return std::nullopt;
    const Plane& F = sk->second.frame;
    const Vec3 d = str(j, "direction") == "reverse" ? Vec3(-F.normal) : F.normal;
    std::vector<kernel::Shape> shapes;
    for (const auto& b : before->bodies) shapes.push_back(b.shape);
    const kernel::Shape bounds = shapes.size() == 1 ? shapes[0] : kernel::booleans(c.k).combine(shapes).shape;
    return kernel::throughAllDepth(c.k, bounds, F.origin, d);
}

Result_ extrude(Ctx& c, const doc::Feature& f, const Json& j, const std::string& name) {
    if (!j["profiles"].is_string()) return unmapped("profiles");
    auto sk = sketchObject(c, j);
    if (!sk) return unmapped("noProfile");
    const std::string op = str(j, "operation", "add");
    if (op != "add" && op != "new" && op != "cut") return unmapped("mode:operation=" + op);
    const bool pocket = op == "cut";
    const std::string end = str(j["end"], "type");
    Obj o(name, pocket ? "PartDesign::Pocket" : "PartDesign::Pad", f);
    o.add(write::linkSub("Profile", *sk, {}));
    if (end == "blind" || end == "symmetric") {
        o.add(write::enumeration("Type", 0));
        o.field(c, "Length", str(j["end"], "depth"), expr::LENGTH, "App::PropertyLength");
    } else if (pocket && (end == "throughAll" || end == "throughAllBoth")) {
        o.add(write::enumeration("Type", 1));
    } else if (end == "throughAll") {
        auto L = throughAllLength(c, f, j);
        if (!L) return unmapped("mode:end=throughAll");
        o.add(write::enumeration("Type", 0));
        o.add(write::real("Length", *L, "App::PropertyLength"));
        c.note("throughAllLength");
    } else if (end == "upToNext") {
        o.add(write::enumeration("Type", 2));
    } else if (end == "upTo") {
        const Json& to = j["end"]["to"];
        const std::string off = j["end"].contains("offset") && j["end"]["offset"].is_string() ? j["end"]["offset"].get<std::string>() : "0";
        const double offValue = c.value(off, expr::LENGTH).value_or(0);
        const bool offset = std::abs(offValue) > 1e-12;
        const bool single = to.is_array() && to.size() == 1;
        const std::optional<double> sign = single && offset ? offsetSign(c, f, j, to[0], offValue) : std::optional<double>(1.0);
        auto link = single && sign ? planeLink(c, to[0]) : std::nullopt;
        if (!link) return unmapped("mode:end=upTo");
        o.add(write::enumeration("Type", 3));
        o.add(write::linkSub("UpToFace", link->first, link->second.empty() ? std::vector<std::string>{} : std::vector<std::string>{link->second}));
        if (offset) {
            o.add(write::real("Offset", *sign * offValue, "App::PropertyLength"));
            if (auto b = c.binding(off, expr::LENGTH, "Offset")) o.exprs.push_back({"Offset", *sign < 0 ? "-(" + *b + ")" : *b});
        }
    } else {
        return unmapped("mode:end=" + end);
    }
    const bool both = end == "symmetric" || end == "throughAllBoth";
    o.add(write::enumeration("SideType", both ? 2 : 0));
    if (both) o.add(write::boolean("Midplane", true));
    const bool reverse = str(j, "direction") == "reverse";
    o.add(write::boolean("Reversed", pocket ? !reverse : reverse));
    o.add(write::boolean("Refine", false));
    const std::string written = !pocket && end == "throughAll" ? std::string("blind") : end;
    c.extrudes[f.id()] = {name, *sk, str(j, "sketch"), !c.prevSolid.empty(), pocket, written, str(j, "direction", "normal")};
    return o.done();
}

Result_ revolve(Ctx& c, const doc::Feature& f, const Json& j, const std::string& name) {
    if (!j["profiles"].is_string()) return unmapped("profiles");
    auto sk = sketchObject(c, j);
    if (!sk) return unmapped("noProfile");
    const std::string op = str(j, "operation", "add");
    if (op != "add" && op != "new" && op != "cut") return unmapped("mode:operation=" + op);
    const Json& ax = j["axis"];
    std::pair<std::string, std::string> axis;
    bool reversed = false;
    if (ax.contains("datum")) {
        auto l = lineLink(c, ax);
        if (!l) return unmapped("axis");
        axis = *l;
    } else if (ax.contains("sketchLine")) {
        const std::string line = ax["sketchLine"];
        auto ai = c.sketchAxes.find(str(j, "sketch"));
        if (ai != c.sketchAxes.end() && ai->second.count(line)) {
            axis = {*sk, "Axis" + std::to_string(ai->second.at(line))};
        } else {
            auto st = c.stateAfter(f.id());
            const doc::Feature* skf = c.element->find(str(j, "sketch")).get();
            const auto* sd = skf ? skf->sketchData() : nullptr;
            const sketch::Entity* le = sd ? sd->findEntity(line) : nullptr;
            if (!st || !le || !st->sketches.count(skf->id())) return unmapped("axis");
            const Plane& fr = st->sketches.at(skf->id()).frame;
            const auto* a = sd->findEntity(le->p1);
            const auto* b = sd->findEntity(le->p2);
            if (!a || !b) return unmapped("axis");
            const Point3 pa = fr.toWorld({a->x, a->y}), pb = fr.toWorld({b->x, b->y});
            bool rev = false;
            const std::string d = detail::datumAxisFor(pa, pb - pa, &rev);
            if (d.empty()) return unmapped("axis");
            axis = {c.originOf.at(d), ""};
            reversed = rev;
        }
    } else {
        return unmapped("axis");
    }
    Obj o(name, op == "cut" ? "PartDesign::Groove" : "PartDesign::Revolution", f);
    o.add(write::linkSub("Profile", *sk, {}));
    o.add(write::linkSub("ReferenceAxis", axis.first, axis.second.empty() ? std::vector<std::string>{""} : std::vector<std::string>{axis.second}));
    const std::string type = str(j["angle"], "type");
    o.add(write::enumeration("Type", 0));
    if (type == "full") {
        o.add(write::real("Angle", 360, "App::PropertyAngle"));
    } else {
        o.field(c, "Angle", str(j["angle"], "value"), expr::ANGLE, "App::PropertyAngle", RAD_TO_DEG);
        if (type == "symmetric") o.add(write::boolean("Midplane", true));
    }
    o.add(write::boolean("Reversed", reversed));
    o.add(write::boolean("Refine", false));
    return o.done();
}

Result_ dress(Ctx& c, const doc::Feature& f, const Json& j, const std::string& name) {
    if (c.prevSolid.empty()) return unmapped("noBase");
    if (f.type() == doc::FeatureType::Fillet || f.type() == doc::FeatureType::Chamfer) {
        if (j.contains("mode")) return unmapped("mode:chamfer=" + str(j, "mode"));
        std::vector<std::string> edges;
        for (const auto& e : j["edges"]) edges.push_back(e.get<std::string>());
        auto subs = c.edgeSubs(edges);
        if (!subs) return unmapped("edges");
        const bool fillet = f.type() == doc::FeatureType::Fillet;
        Obj o(name, fillet ? "PartDesign::Fillet" : "PartDesign::Chamfer", f);
        o.add(write::linkSub("Base", c.prevSolid, *subs));
        if (fillet) {
            o.field(c, "Radius", str(j, "radius"), expr::LENGTH, "App::PropertyQuantityConstraint");
        } else {
            o.add(write::enumeration("ChamferType", 0));
            o.field(c, "Size", str(j, "distance"), expr::LENGTH, "App::PropertyQuantityConstraint");
        }
        o.add(write::boolean("Refine", false));
        return o.done();
    }
    std::vector<std::string> faces;
    for (const auto& e : j["faces"]) faces.push_back(e.get<std::string>());
    auto subs = c.faceSubs(faces);
    if (!subs) return unmapped("faces");
    if (f.type() == doc::FeatureType::Shell) {
        Obj o(name, "PartDesign::Thickness", f);
        o.add(write::linkSub("Base", c.prevSolid, *subs));
        o.field(c, "Value", str(j, "thickness"), expr::LENGTH, "App::PropertyLength");
        o.add(write::enumeration("Mode", 0));
        o.add(write::enumeration("Join", 0));
        o.add(write::boolean("Intersection", false));
        o.add(write::boolean("Reversed", !flag(j, "outward")));
        o.add(write::boolean("Refine", false));
        return o.done();
    }
    auto neutral = planeLink(c, j["neutral"]);
    if (!neutral) return unmapped("neutralPlane");
    const bool faceNeutral = j["neutral"].contains("face");
    bool reversed = flag(j, "reverse") != faceNeutral;
    if (j["neutral"].contains("datum")) {
        const std::string d = j["neutral"]["datum"];
        const auto ours = sketch::datumPlane(d);
        if (ours && (originPlacement(datumPlaneRole(d)).rotation * Vec3::UnitZ()).dot(ours->normal) < 0) reversed = !reversed;
    }
    Obj o(name, "PartDesign::Draft", f);
    o.add(write::linkSub("Base", c.prevSolid, *subs));
    o.add(write::linkSub("NeutralPlane", neutral->first, {neutral->second}));
    o.field(c, "Angle", str(j, "angle"), expr::ANGLE, "App::PropertyAngle", RAD_TO_DEG);
    o.add(write::boolean("Reversed", reversed));
    o.add(write::boolean("Refine", false));
    return o.done();
}

Result_ hole(Ctx& c, const doc::Feature& f, const Json& j, const std::string& name) {
    auto sk = sketchObject(c, j);
    if (!sk) return unmapped("noProfile");
    const std::string kind = str(j, "kind");
    if (kind != "simple" && kind != "tapped" && kind != "counterbore" && kind != "countersink") return unmapped("mode:kind=" + kind);
    const std::string size = str(j, "size");
    const auto row = regen::holeSize(size);
    if (!row) return unmapped("threadSize");
    double pitch = (*row)["pitches"][0]["pitch"].get<double>();
    if (kind == "tapped" && j.contains("pitch")) pitch = j["pitch"].get<double>();
    int threadType = 0, index = -1;
    for (int list = 0; list < 2 && index < 0; ++list) {
        const auto& items = list == 0 ? detail::HOLE_ISO_COARSE : detail::HOLE_ISO_FINE;
        for (size_t i = 0; i < items.size(); ++i)
            if (items[i].rfind(size + "x", 0) == 0 && (kind != "tapped" || std::abs(pitchOf(items[i]) - pitch) < 1e-9)) {
                threadType = list + 1, index = int(i);
                break;
            }
    }
    if (index < 0) return unmapped("threadSize");
    double diameter = 0;
    if (kind == "tapped") {
        for (const auto& p : (*row)["pitches"])
            if (std::abs(p["pitch"].get<double>() - pitch) < 1e-9) diameter = p["drill"];
        if (diameter <= 0) return unmapped("threadSize");
    } else {
        diameter = (*row)["clearance"][j.value("fit", std::string("normal"))];
    }
    const std::string fit = j.value("fit", std::string("normal"));
    Obj o(name, "PartDesign::Hole", f);
    o.add(write::linkSub("Profile", *sk, {}));
    o.add(write::integer("BaseProfileType", 2));
    o.add(write::enumeration("ThreadType", threadType));
    o.add(write::enumeration("ThreadSize", index));
    o.add(write::enumeration("ThreadFit", fit == "fine" ? 1 : fit == "loose" ? 2 : 0));
    o.add(write::boolean("Threaded", kind == "tapped"));
    o.add(write::boolean("ModelThread", false));
    if (kind == "counterbore") {
        o.add(write::enumeration("HoleCutType", 1));
        o.add(write::boolean("HoleCutCustomValues", true));
        o.add(write::real("HoleCutDiameter", (*row)["counterbore"]["d"].get<double>(), "App::PropertyLength"));
        o.add(write::real("HoleCutDepth", (*row)["counterbore"]["t"].get<double>(), "App::PropertyLength"));
    } else if (kind == "countersink") {
        o.add(write::enumeration("HoleCutType", 2));
        o.add(write::boolean("HoleCutCustomValues", true));
        o.add(write::real("HoleCutDiameter", (*row)["countersink"]["d"].get<double>(), "App::PropertyLength"));
        o.add(write::real("HoleCutCountersinkAngle", 90, "App::PropertyAngle"));
    } else {
        o.add(write::enumeration("HoleCutType", 0));
    }
    const std::string end = str(j["end"], "type");
    if (end == "throughAll") {
        o.add(write::enumeration("DepthType", 1));
    } else {
        o.add(write::enumeration("DepthType", 0));
        o.field(c, "Depth", str(j["end"], "depth"), expr::LENGTH, "App::PropertyLength");
        o.add(write::enumeration("DrillPoint", 1));
        o.add(write::real("DrillPointAngle", 118, "App::PropertyAngle"));
        o.add(write::boolean("DrillForDepth", false));
    }
    o.add(write::boolean("Reversed", flag(j, "reverse")));
    o.add(write::real("Diameter", diameter, "App::PropertyLength"));
    o.add(write::boolean("Refine", false));
    return o.done();
}

bool linearDirection(Ctx& c, Obj& o, const Json& d) {
    auto l = lineLink(c, d["ref"]);
    if (!l) return false;
    o.add(write::linkSub("Direction", l->first, {l->second}));
    o.add(write::boolean("Reversed", flag(d, "reverse")));
    o.add(write::enumeration("Mode", 1));
    const Json& cnt = d["count"];
    const std::string count = cnt.is_string() ? cnt.get<std::string>() : Json(cnt).dump();
    o.field(c, "Occurrences", count, expr::DIMLESS, "App::PropertyIntegerConstraint");
    o.field(c, "Offset", str(d, "spacing"), expr::LENGTH, "App::PropertyLength");
    const long long n = std::llround(c.value(count, expr::DIMLESS).value_or(1));
    const std::string file = o.o.name + ".Spacings";
    c.parts[file] = write::floatListBytes(std::vector<double>(size_t(std::max(0LL, n - 1)), -1.0));
    o.add(write::floatList("Spacings", file));
    return true;
}

Result_ pattern(Ctx& c, const doc::Feature& f, const Json& j, const std::string& name) {
    std::string why;
    auto orig = originals(c, j, &why);
    if (!orig) return unmapped(why);
    const bool mirror = f.type() == doc::FeatureType::Mirror;
    const std::string mode = str(j, "mode");
    const Json dirs = mode == "linear" ? j["directions"] : Json::array();
    if (!mirror && mode == "linear" && dirs.size() >= 2) {
        std::vector<write::Object> out;
        std::vector<std::string> subs;
        for (size_t k = 0; k < 2; ++k) {
            Obj t(c.names.take("LinearPattern"), "PartDesign::LinearPattern", f);
            t.o.props[0] = write::string("Label", t.o.name);
            t.add(write::linkList("Originals", {}));
            t.add(write::enumeration("TransformMode", 0));
            if (!linearDirection(c, t, dirs[k])) return unmapped("direction");
            t.add(write::boolean("Refine", false));
            auto done = t.done();
            subs.push_back(done[0].name);
            out.push_back(std::move(done[0]));
        }
        Obj o(name, "PartDesign::MultiTransform", f);
        o.add(write::linkList("Originals", *orig));
        o.add(write::linkList("Transformations", subs));
        o.add(write::boolean("Refine", false));
        for (const auto& s : subs) c.nested.insert(s);
        out.push_back(std::move(o.done()[0]));
        return out;
    }
    Obj o(name, mirror ? "PartDesign::Mirrored" : mode == "linear" ? "PartDesign::LinearPattern" : "PartDesign::PolarPattern", f);
    o.add(write::linkList("Originals", *orig));
    o.add(write::enumeration("TransformMode", 0));
    if (mirror) {
        auto p = planeLink(c, j["plane"]);
        if (!p) return unmapped("mirrorPlane");
        o.add(write::linkSub("MirrorPlane", p->first, {p->second}));
    } else if (mode == "linear") {
        if (dirs.empty() || !linearDirection(c, o, dirs[0])) return unmapped("direction");
    } else {
        const Json& ax = j["axis"];
        bool flip = false;
        auto l = ax.contains("face") ? faceAxisEdge(c, ax["face"].get<std::string>(), &flip) : lineLink(c, ax);
        if (!l) return unmapped("axis");
        o.add(write::linkSub("Axis", l->first, {l->second}));
        o.add(write::boolean("Reversed", flag(j, "reverse") != flip));
        o.add(write::enumeration("Mode", 0));
        const Json& cnt = j["count"];
        o.field(c, "Occurrences", cnt.is_string() ? cnt.get<std::string>() : Json(cnt).dump(), expr::DIMLESS,
                "App::PropertyIntegerConstraint");
        o.field(c, "Angle", str(j, "angle"), expr::ANGLE, "App::PropertyAngle", RAD_TO_DEG);
    }
    o.add(write::boolean("Refine", false));
    return o.done();
}

Result_ sweepLoft(Ctx& c, const doc::Feature& f, const Json& j, const std::string& name) {
    const std::string op = str(j, "operation", "add");
    if (op != "add" && op != "new" && op != "cut") return unmapped("mode:operation=" + op);
    const bool cut = op == "cut";
    if (f.type() == doc::FeatureType::Sweep) {
        if (!j["profiles"].is_string()) return unmapped("profiles");
        auto sk = sketchObject(c, j);
        if (!sk) return unmapped("noProfile");
        if (!j["path"].contains("sketch")) return unmapped("spine");
        auto path = sketchObject(c, j["path"]);
        if (!path) return unmapped("spine");
        Obj o(name, cut ? "PartDesign::SubtractivePipe" : "PartDesign::AdditivePipe", f);
        o.add(write::linkSub("Profile", *sk, {}));
        o.add(write::linkSub("Spine", *path, {}));
        o.add(write::enumeration("Mode", 0));
        o.add(write::enumeration("Transition", 0));
        o.add(write::enumeration("Transformation", 0));
        o.add(write::boolean("Refine", false));
        return o.done();
    }
    const Json& secs = j["sections"];
    std::vector<std::string> objs;
    for (const auto& s : secs) {
        if (s.contains("region")) return unmapped("sections");
        auto so = sketchObject(c, s);
        if (!so) return unmapped("sections");
        objs.push_back(*so);
    }
    if (objs.size() < 2) return unmapped("sections");
    Obj o(name, cut ? "PartDesign::SubtractiveLoft" : "PartDesign::AdditiveLoft", f);
    o.add(write::linkSub("Profile", objs[0], {}));
    std::vector<std::pair<std::string, std::string>> rest;
    for (size_t i = 1; i < objs.size(); ++i) rest.push_back({objs[i], ""});
    o.add(write::linkSubList("Sections", rest));
    o.add(write::boolean("Ruled", false));
    o.add(write::boolean("Closed", false));
    o.add(write::boolean("Refine", false));
    return o.done();
}

Result_ datumPlane(Ctx& c, const doc::Feature& f, const Json& j, const std::string& name) {
    if (str(j, "mode") != "offset" || j.contains("to") || !j.contains("ref") || !j["ref"].contains("datum")) {
        c.note("datumNotMapped");
        return unmapped("skip");
    }
    auto st = c.stateAfter(f.id());
    if (!st || !st->planes.count(f.id())) {
        c.note("datumNotMapped");
        return unmapped("skip");
    }
    const Plane& pl = st->planes.at(f.id());
    const std::string d = j["ref"]["datum"];
    const write::Placement S = originPlacement(datumPlaneRole(d));
    const write::Placement P = write::frame(pl.origin, pl.x, pl.y);
    const Eigen::Quaterniond rel = (S.rotation.conjugate() * P.rotation).normalized();
    const Eigen::Matrix3d R = rel.toRotationMatrix();
    const write::Placement off = write::frame(Point3(S.rotation.conjugate() * (P.base - S.base)), R.col(0), R.col(1));
    c.datumPlacement[name] = P;
    Obj o(name, "PartDesign::Plane", f);
    o.o.extensions = {"Part::AttachExtension"};
    o.add(write::linkSubList("AttachmentSupport", {{c.originOf.at(d), ""}}));
    o.add(write::enumeration("MapMode", 5));
    o.add(write::placement("AttachmentOffset", off));
    o.add(write::placement("Placement", P));
    const double z = off.base.z();
    if (auto b = c.binding(str(j, "distance"), expr::LENGTH, "distance"))
        o.exprs.push_back({"AttachmentOffset.Base.z", z < 0 ? "-(" + *b + ")" : *b});
    return o.done();
}

std::vector<const doc::Feature*> referencedSketches(const Ctx& c, const Json& j) {
    std::set<std::string> ids;
    std::function<void(const Json&)> walk = [&](const Json& v) {
        if (v.is_string()) ids.insert(v.get<std::string>());
        else if (v.is_array() || v.is_object())
            for (const auto& x : v) walk(x);
    };
    walk(j);
    std::vector<const doc::Feature*> out;
    for (const auto& fp : c.element->features())
        if (fp->type() == doc::FeatureType::Sketch && ids.count(fp->id())) out.push_back(fp.get());
    return out;
}

Result_ intersection(Ctx& c, const doc::Feature& f, const Json& j, const std::string& name) {
    const Unmapped no{"mode:operation=intersect"};
    if (!c.element) return no;
    const auto objectOf0 = c.objectOf;
    const auto originOf0 = c.originOf;
    const std::string prevSolid0 = c.prevSolid, prevFeature0 = c.prevFeature;
    const bool staticBase0 = c.staticBase, needBase0 = c.needBase;
    const size_t sketches0 = c.sketches.size();
    const auto notes0 = c.notes;
    auto restore = [&] {
        c.objectOf = objectOf0;
        c.originOf = originOf0;
        c.prevSolid = prevSolid0, c.prevFeature = prevFeature0;
        c.staticBase = staticBase0, c.needBase = needBase0;
        c.extrudes.erase(f.id());
    };
    std::vector<write::Object> tool;
    const std::string bodyName = c.names.take("Body");
    const std::string originName = c.names.take("Origin");
    auto [origin, originObjects] = makeOrigin(c, originName);
    std::vector<std::string> group;
    std::vector<write::Object> inBody;
    for (const doc::Feature* sk : referencedSketches(c, j)) {
        const std::string skName = c.names.take("Sketch");
        write::Object o = exportSketch(c, *sk, skName, false, true);
        for (const auto& p : o.props)
            if (p.name == "ExternalGeometry") {
                c.sketches.resize(sketches0);
                c.notes = notes0;
                restore();
                return no;
            }
        c.objectOf[sk->id()] = skName;
        group.push_back(skName);
        inBody.push_back(std::move(o));
    }
    c.prevSolid.clear();
    c.prevFeature.clear();
    c.staticBase = false;
    c.needBase = false;
    Json add = j;
    add["operation"] = "add";
    const std::string toolName = c.names.take(f.type() == doc::FeatureType::Extrude ? "Pad"
                                              : f.type() == doc::FeatureType::Revolve ? "Revolution"
                                              : f.type() == doc::FeatureType::Sweep   ? "AdditivePipe"
                                                                                    : "AdditiveLoft");
    Result_ r = f.type() == doc::FeatureType::Extrude   ? extrude(c, f, add, toolName)
                : f.type() == doc::FeatureType::Revolve ? revolve(c, f, add, toolName)
                                                      : sweepLoft(c, f, add, toolName);
    const bool refsOfPart = c.needBase;
    restore();
    if (std::holds_alternative<Unmapped>(r) || refsOfPart) {
        c.sketches.resize(sketches0);
        c.notes = notes0;
        return no;
    }
    for (auto& o : std::get<std::vector<write::Object>>(r)) {
        o.props.push_back(write::link("BaseFeature", ""));
        o.props.push_back(write::boolean("Suppressed", false));
        o.visible = true;
        group.push_back(o.name);
        inBody.push_back(std::move(o));
    }
    write::Object body;
    body.name = bodyName;
    body.type = "PartDesign::Body";
    body.extensions = {"App::OriginGroupExtension"};
    body.props = {write::string("Label", f.name() + " tool"), write::link("BaseFeature", ""), write::linkList("Group", group),
                  write::link("Origin", originName), write::placement("Placement", {}), write::link("Tip", group.back())};
    tool.push_back(std::move(body));
    tool.push_back(std::move(origin));
    for (auto& o : originObjects) tool.push_back(std::move(o));
    for (auto& o : inBody) tool.push_back(std::move(o));
    for (auto& o : tool) c.toolObjects.push_back(std::move(o));

    Obj o(name, "PartDesign::Boolean", f);
    o.o.extensions = {"App::GeoFeatureGroupExtension"};
    o.add(write::enumeration("Type", 2));
    o.add(write::linkList("Group", {bodyName}));
    o.add(write::boolean("Refine", false));
    return o.done();
}
}

std::string objectBase(const doc::Feature& f) {
    const Json j = doc::featureToJsonValue(f);
    const std::string op = str(j, "operation", "add");
    const bool cut = op == "cut";
    switch (f.type()) {
        case doc::FeatureType::Sketch: return "Sketch";
        case doc::FeatureType::Extrude: return op == "intersect" ? "Boolean" : cut ? "Pocket" : "Pad";
        case doc::FeatureType::Revolve: return op == "intersect" ? "Boolean" : cut ? "Groove" : "Revolution";
        case doc::FeatureType::Fillet: return "Fillet";
        case doc::FeatureType::Chamfer: return "Chamfer";
        case doc::FeatureType::Shell: return "Thickness";
        case doc::FeatureType::Draft: return "Draft";
        case doc::FeatureType::Hole: return "Hole";
        case doc::FeatureType::Pattern:
            if (str(j, "mode") != "linear") return "PolarPattern";
            return j.contains("directions") && j["directions"].size() >= 2 ? "MultiTransform" : "LinearPattern";
        case doc::FeatureType::Mirror: return "Mirrored";
        case doc::FeatureType::Sweep: return op == "intersect" ? "Boolean" : cut ? "SubtractivePipe" : "AdditivePipe";
        case doc::FeatureType::Loft: return op == "intersect" ? "Boolean" : cut ? "SubtractiveLoft" : "AdditiveLoft";
        case doc::FeatureType::Plane: return "DatumPlane";
        case doc::FeatureType::Axis: return "DatumLine";
        case doc::FeatureType::Thread: return "Thread";
        case doc::FeatureType::Csys: return "LocalCoordinateSystem";
        default: return "";
    }
}

Result_ coordinateSystem(Ctx& c, const doc::Feature& f, const Json& j, const std::string& name) {
    auto st = c.stateAfter(f.id());
    if (!st || !st->csys.count(f.id())) return unmapped("csys");
    const Plane& cs = st->csys.at(f.id());
    Obj o(name, "PartDesign::CoordinateSystem", f);
    o.o.extensions = {"Part::AttachExtension"};
    o.add(write::enumeration("MapMode", 0));
    o.add(write::placement("Placement", write::frame(cs.origin, cs.x, cs.y)));
    const bool fromOrigin = str(j, "mode") == "offset" && !j.contains("base");
    const char* axes[] = {"x", "y", "z"};
    for (int i = 0; i < 3; ++i) {
        const std::string text = str(j, std::string("d") + axes[i], "0");
        if (auto b = c.binding(text, expr::LENGTH, std::string("d") + axes[i])) {
            if (fromOrigin) o.exprs.push_back({std::string("Placement.Base.") + axes[i], *b});
            else c.note(std::string("expressionFixed:d") + axes[i]);
        }
        const std::string angle = str(j, std::string("r") + axes[i], "0");
        if (c.binding(angle, expr::ANGLE, std::string("r") + axes[i])) c.note(std::string("expressionFixed:r") + axes[i]);
    }
    return o.done();
}

std::variant<std::vector<write::Object>, Unmapped> exportFeature(Ctx& c, const doc::Feature& f, const std::string& name) {
    const Json j = doc::featureToJsonValue(f);
    if (str(j, "operation") == "intersect" && (f.type() == doc::FeatureType::Extrude || f.type() == doc::FeatureType::Revolve ||
                                               f.type() == doc::FeatureType::Sweep || f.type() == doc::FeatureType::Loft))
        return intersection(c, f, j, name);
    switch (f.type()) {
        case doc::FeatureType::Extrude: return extrude(c, f, j, name);
        case doc::FeatureType::Revolve: return revolve(c, f, j, name);
        case doc::FeatureType::Fillet:
        case doc::FeatureType::Chamfer:
        case doc::FeatureType::Shell:
        case doc::FeatureType::Draft: {
            c.byNames = f.type() != doc::FeatureType::Draft;
            auto r = dress(c, f, j, name);
            c.byNames = true;
            return r;
        }
        case doc::FeatureType::Hole: return hole(c, f, j, name);
        case doc::FeatureType::Pattern:
        case doc::FeatureType::Mirror: return pattern(c, f, j, name);
        case doc::FeatureType::Sweep:
        case doc::FeatureType::Loft: return sweepLoft(c, f, j, name);
        case doc::FeatureType::Plane: return datumPlane(c, f, j, name);
        case doc::FeatureType::Csys: return coordinateSystem(c, f, j, name);
        case doc::FeatureType::Axis:
            c.note("referenceOnly");
            return unmapped("skip");
        case doc::FeatureType::Thread:
            c.note("cosmeticThread");
            return unmapped("skip");
        default: return unmapped("unsupportedType");
    }
}

}
