// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "appearance/appearance.h"
#include "doc/document.h"
#include "doc/json_io.h"

#include <cassert>

#include "base_util/base64.h"
#include "base_util/charconv.h"
#include "base_ids/ids.h"
#include "doc/json_fields.h"
#include "doc/migrations.h"
#include "doc/traverse.h"
#include "doc/schema.h"
#include "sketch/sketch.h"
#include "pmi/pmi.h"
#include "pmi/weld.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <set>
#include <mutex>
#include <shared_mutex>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace construe::doc {

using namespace fields;
using namespace json_io;

namespace json_io {

int64_t idNumber(const std::string& id) {
    size_t i = 0;
    while (i < id.size() && id[i] >= 'a' && id[i] <= 'z') ++i;
    return std::stoll(id.substr(i));
}

Error docError(const char* code, const std::string& path) {
    Error e(code);
    e.at(path);
    return e;
}

Status tolerancesValid(const Json& tols, const std::string& base, bool angleClass) {
    static const std::vector<std::string> allowed{"field", "showDeviations", "upper", "lower", "angleClass", "angleLayout"};
    for (auto it = tols.begin(); it != tols.end(); ++it) {
        const Json& t = it.value();
        const std::string tp = base + "/tolerances/" + it.key();
        auto shape = [&] {
            return docError("DOC_SCHEMA", tp).with("name", std::string("tolerances")).with("detail", std::string("field, or upper and lower, or angleClass")).with("allowed", allowed);
        };
        const bool dev = t.contains("upper") || t.contains("lower");
        const bool cls = t.contains("angleClass");
        bool known = t.is_object();
        for (auto k = t.begin(); known && k != t.end(); ++k) known = std::find(allowed.begin(), allowed.end(), k.key()) != allowed.end();
        if (!known || int(t.contains("field")) + int(dev) + int(cls) != 1 || (t.contains("showDeviations") && !t.contains("field")) ||
            (t.contains("angleLayout") && !cls) || (cls && !angleClass))
            return shape();
        if (cls) continue;
        if (!dev && !pmi::parseField(t["field"].get<std::string>()))
            return docError("DOC_SCHEMA", tp + "/field").with("name", std::string("field")).with("detail", std::string("unknown tolerance field"));
        if (dev && !(t.contains("upper") && t.contains("lower") && t["upper"].get<double>() > t["lower"].get<double>()))
            return docError("DOC_SCHEMA", tp).with("name", std::string("tolerances")).with("detail", std::string("upper and lower, upper above lower")).with("allowed", std::vector<std::string>{"upper", "lower"});
    }
    return okStatus();
}

Status checkAnnotation(const Json& a, const std::string& path) {
    auto bad = [&](const std::string& name, const std::string& detail) { return docError("DOC_SCHEMA", path).with("name", name).with("detail", detail); };
    const std::string type = a["type"].get<std::string>();
    if (type == "roughness") {
        if (a.contains("parameter") != a.contains("value")) return bad(a.contains("parameter") ? "value" : "parameter", "parameter and value only together");
        if (a.contains("basis") && !a.contains("parameter")) return bad("basis", "only with parameter");
        if (const std::string v = pmi::roughnessFieldsViolation(a); !v.empty()) return bad(v, "inconsistent with the other roughness fields");
        if (a.contains("faces")) {
            std::set<std::string> seen{a["face"].get<std::string>()};
            for (const auto& f : a["faces"])
                if (!seen.insert(f.get<std::string>()).second) return bad("faces", "repeated face or the main face");
        }
        if (a.contains("letter")) {
            const std::string l = a["letter"].get<std::string>();
            const auto b = [&](size_t i) { return static_cast<unsigned char>(l[i]); };
            const bool latin = l.size() == 1 && l[0] >= 'a' && l[0] <= 'z';
            const bool cyrillic = l.size() == 2 && ((b(0) == 0xD0 && b(1) >= 0xB0 && b(1) <= 0xBF) || (b(0) == 0xD1 && b(1) >= 0x80 && b(1) <= 0x8F));
            if (!latin && !cyrillic) return bad("letter", "one small letter a-z or Cyrillic");
            if (!a.contains("parameter")) return bad("letter", "only with parameter");
        }
        if (a.contains("boundary") && a["boundary"] == a["face"]) return bad("boundary", "not the main face");
        if (a.contains("allAround") && !a.contains("parameter") && !a.contains("method") && !a.contains("lay"))
            return bad("allAround", "only with the shelf: parameter, method or lay");
    } else if (type == "fit") {
        if (a.contains("dimension") == a.contains("face")) return bad("dimension", "exactly one of dimension, face");
        if (a.contains("at") && a.contains("dimension")) return bad("at", "only with face");
        if (a.contains("labelOffset") && a.contains("dimension")) return bad("labelOffset", "only with face");
        const bool field = a.contains("field"), up = a.contains("upper"), lo = a.contains("lower"), cls = a.contains("angleClass");
        if (cls && (field || up || lo || a.contains("face"))) return bad("angleClass", "alone, without field, upper, lower and face");
        if (a.contains("angleLayout") && !cls) return bad("angleLayout", "only with angleClass");
        if (cls) return okStatus();
        if (field && (up || lo)) return bad("field", "exactly one of field, upper and lower");
        if (!field && !up && !lo) return bad("field", "exactly one of field, upper and lower");
        if (!field && up != lo) return bad(up ? "lower" : "upper", "upper and lower only together");
        if (up && lo && a["upper"].get<double>() <= a["lower"].get<double>()) return bad("upper", "upper must be above lower");
        if (a.contains("showDeviations") && !field) return bad("showDeviations", "only with field");
    } else if (type == "geometric") {
        const std::string c = a["characteristic"].get<std::string>();
        if (a.contains("arrowTo") && (a.contains("datums") || a["arrowTo"] == a["face"])) return bad("arrowTo", "without datums, not the main face");
        if (a.contains("datums") ? !pmi::allowsDatums(c) : (pmi::needsDatums(c) && !a.contains("arrowTo")))
            return bad("datums", (a.contains("datums") ? "not allowed for characteristic " : "required for characteristic ") + c);
        if (a.contains("datums")) {
            std::set<std::string> seen;
            for (const auto& l : a["datums"])
                if (!pmi::validDatumLetter(l.get<std::string>()) || !seen.insert(l.get<std::string>()).second) return bad("datums", "invalid or repeated datum letter");
        }
        if (const std::string v = pmi::datumFieldsViolation(a); !v.empty()) return bad(v, "inconsistent with the datum fields");
        if (a.contains("diameter") && !pmi::allowsDiameter(c)) return bad("diameter", "not allowed for characteristic " + c);
        if (a.contains("material") && !pmi::allowsMaterial(c)) return bad("material", "not allowed for characteristic " + c);
        if (a.contains("zone") && (a.contains("diameter") || !pmi::allowsZone(c, a["zone"].get<std::string>()))) return bad("zone", "not allowed for characteristic " + c + " or with diameter");
        if ((a.contains("perWidth") || a.contains("perValue")) && !a.contains("perLength")) return bad(a.contains("perWidth") ? "perWidth" : "perValue", "only with perLength");
        static const std::set<std::string> projectedKinds{"parallelism", "perpendicularity", "angularity", "position", "coaxiality", "symmetry", "axesIntersection"};
        if (a.contains("projected") && !projectedKinds.count(c)) return bad("projected", "not allowed for characteristic " + c);
        if (a.contains("joinedTo") && a["joinedTo"] == a["id"]) return bad("joinedTo", "not the annotation itself");
        if (a.contains("joinedTo") && a.contains("textAbove")) return bad("textAbove", "not with joinedTo");
        if (a.contains("faces")) {
            std::set<std::string> seen{a["face"].get<std::string>()};
            for (const auto& f : a["faces"])
                if (!seen.insert(f.get<std::string>()).second) return bad("faces", "repeated face or the main face");
        }
    } else if (type == "datum") {
        if (!pmi::validDatumLetter(a["letter"].get<std::string>())) return bad("letter", "invalid datum letter");
    }
    return okStatus();
}

std::string elPath(size_t ei) { return "/elements/" + std::to_string(ei); }
std::string fPath(size_t ei, size_t fi) { return elPath(ei) + "/features/" + std::to_string(fi); }

namespace {

struct EntityLoc {
    size_t element, feature;
    const sketch::Entity* entity;
};

using SketchIds = std::unordered_map<std::string, std::pair<IdKind, size_t>>;

std::shared_ptr<const SketchIds> sketchIds(const FeaturePtr& f) {
    struct Entry {
        std::weak_ptr<const Feature> owner;
        std::shared_ptr<const SketchIds> ids;
    };
    static std::mutex mutex;
    static std::unordered_map<const Feature*, Entry> cache;
    static size_t pruneAt = 1024;
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (auto it = cache.find(f.get()); it != cache.end() && it->second.owner.lock() == f) return it->second.ids;
    }
    auto ids = std::make_shared<SketchIds>();
    if (const auto* s = f->sketchData()) {
        for (size_t k = 0; k < s->entities.size(); ++k) ids->emplace(s->entities[k].id, std::make_pair(IdKind::Entity, k));
        for (size_t k = 0; k < s->constraints.size(); ++k) ids->emplace(s->constraints[k].id, std::make_pair(IdKind::Constraint, k));
        for (size_t k = 0; k < s->groups.size(); ++k) ids->emplace(s->groups[k].id, std::make_pair(IdKind::Group, k));
    }
    std::lock_guard<std::mutex> lock(mutex);
    if (cache.size() >= pruneAt) {
        for (auto it = cache.begin(); it != cache.end();) it = it->second.owner.expired() ? cache.erase(it) : std::next(it);
        pruneAt = std::max<size_t>(1024, 2 * cache.size());
    }
    cache[f.get()] = Entry{f, ids};
    return ids;
}

class RefIndex {
public:
    RefIndex(const Document& d, size_t e0, size_t e1) : d_(d), e0_(e0), e1_(e1) {
        for (size_t ei = e0; ei < e1; ++ei)
            for (size_t fi = 0; fi < d.elements()[ei].features().size(); ++fi) {
                const Feature& f = *d.elements()[ei].features()[fi];
                features_.emplace(f.id(), std::make_pair(ei, fi));
                if (const auto* s = f.sketchData()) {
                    for (const auto& e : s->entities) entities_.emplace(e.id, EntityLoc{ei, fi, &e});
                    for (const auto& c : s->constraints) constraints_.emplace(c.id, std::make_pair(ei, fi));
                }
            }
    }
    const EntityLoc* entity(const std::string& id) const {
        if (auto it = entities_.find(id); it != entities_.end()) return &it->second;
        if (auto it = foreignEntities_.find(id); it != foreignEntities_.end()) return &it->second;
        const EntityLoc* found = nullptr;
        foreignSketchId(id, IdKind::Entity, [&](size_t ei, size_t fi, size_t k) {
            found = &foreignEntities_.emplace(id, EntityLoc{ei, fi, &d_.elements()[ei].features()[fi]->sketchData()->entities[k]}).first->second;
        });
        return found;
    }
    const std::pair<size_t, size_t>* constraint(const std::string& id) const {
        if (auto it = constraints_.find(id); it != constraints_.end()) return &it->second;
        const std::pair<size_t, size_t>* found = nullptr;
        foreignSketchId(id, IdKind::Constraint,
                        [&](size_t ei, size_t fi, size_t) { found = &foreign_.emplace(id, std::make_pair(ei, fi)).first->second; });
        return found;
    }
    const std::pair<size_t, size_t>* feature(const std::string& id) const {
        if (auto it = features_.find(id); it != features_.end()) return &it->second;
        if (auto it = foreign_.find("f:" + id); it != foreign_.end()) return &it->second;
        for (size_t ei = 0; ei < d_.elements().size(); ++ei) {
            if (ei >= e0_ && ei < e1_) continue;
            for (size_t fi = 0; fi < d_.elements()[ei].features().size(); ++fi)
                if (d_.elements()[ei].features()[fi]->id() == id) return &foreign_.emplace("f:" + id, std::make_pair(ei, fi)).first->second;
        }
        return nullptr;
    }
    const Feature& featureAt(const std::pair<size_t, size_t>& at) const { return *d_.elements()[at.first].features()[at.second]; }

private:
    template <class Fn>
    void foreignSketchId(const std::string& id, IdKind kind, Fn&& found) const {
        if (e0_ == 0 && e1_ == d_.elements().size()) return;
        for (size_t ei = 0; ei < d_.elements().size(); ++ei) {
            if (ei >= e0_ && ei < e1_) continue;
            for (size_t fi = 0; fi < d_.elements()[ei].features().size(); ++fi) {
                const FeaturePtr& f = d_.elements()[ei].features()[fi];
                if (!f->sketchData()) continue;
                const auto ids = sketchIds(f);
                if (auto it = ids->find(id); it != ids->end() && it->second.first == kind) return found(ei, fi, it->second.second);
            }
        }
    }
    const Document& d_;
    size_t e0_, e1_;
    std::unordered_map<std::string, EntityLoc> entities_;
    std::unordered_map<std::string, std::pair<size_t, size_t>> features_, constraints_;
    mutable std::unordered_map<std::string, EntityLoc> foreignEntities_;
    mutable std::unordered_map<std::string, std::pair<size_t, size_t>> foreign_;
};

Status checkGroupKinds(const sketch::SketchData& s, const std::string& fp, size_t ei, size_t fi,
                       const RefIndex& index) {
    auto bad = [](const std::string& path, const std::string& id, const char* expected) {
        return Status(docError("DOC_BAD_REF_KIND", path).with("id", id).with("expected", std::string(expected)));
    };
    auto here = [&](const std::string& id) {
        if (const auto* e = index.entity(id)) return e->element == ei && e->feature == fi;
        if (const auto* c = index.constraint(id)) return c->first == ei && c->second == fi;
        return false;
    };
    std::map<std::string, size_t> memberOf;
    for (size_t k = 0; k < s.groups.size(); ++k) {
        const sketch::Group& g = s.groups[k];
        const std::string gp = fp + "/groups/" + std::to_string(k);
        std::set<std::string> seen;
        for (size_t r = 0; r < g.sources.size(); ++r) {
            const std::string path = gp + "/sources/" + std::to_string(r);
            if (!here(g.sources[r])) return bad(path, g.sources[r], "sameSketch");
            if (!seen.insert(g.sources[r]).second) return bad(path, g.sources[r], "distinct");
        }
        if (auto it = g.params.find("center"); it != g.params.end() && it->second.text != "origin") {
            const std::string& c = it->second.text;
            if (!here(c)) return bad(gp + "/params/center", c, "sameSketch");
            const auto ct = index.entity(c)->entity->type;
            if (ct != sketch::EntityType::Point && ct != sketch::EntityType::Projected) return bad(gp + "/params/center", c, "point");
        }
        if (auto it = g.params.find("line"); it != g.params.end()) {
            const std::string& l = it->second.text;
            if (!here(l)) return bad(gp + "/params/line", l, "sameSketch");
            const auto lt = index.entity(l)->entity->type;
            if (lt != sketch::EntityType::Line && lt != sketch::EntityType::Projected) return bad(gp + "/params/line", l, "line");
            if (g.hasMember(l)) return bad(gp + "/params/line", l, "member");
        }
        seen.clear();
        for (size_t r = 0; r < g.members.size(); ++r) {
            const std::string& id = g.members[r].id;
            const std::string path = gp + "/members/" + std::to_string(r) + "/id";
            if (!here(id)) return bad(path, id, "sameSketch");
            if (!seen.insert(id).second) return bad(path, id, "distinct");
            if (!memberOf.emplace(id, k).second) return bad(path, id, "member");
            if (std::find(g.sources.begin(), g.sources.end(), id) != g.sources.end()) return bad(path, id, "member");
        }
    }
    for (const auto& e : s.entities) {
        std::vector<std::string> pts;
        if (e.type == sketch::EntityType::Line) pts = {e.p1, e.p2};
        else if (e.type == sketch::EntityType::Circle) pts = {e.center};
        else if (e.type == sketch::EntityType::Arc || e.type == sketch::EntityType::EllipseArc) pts = {e.center, e.start, e.end};
        else if (e.type == sketch::EntityType::Ellipse) pts = {e.center};
        else if (e.type == sketch::EntityType::Text) pts = {e.center};
        else if (sketch::isSplineType(e.type)) pts = e.poles;
        const auto own = memberOf.find(e.id);
        for (const auto& p : pts) {
            const auto pm = memberOf.find(p);
            const bool ownIn = own != memberOf.end(), ptIn = pm != memberOf.end();
            if (ownIn == ptIn && (!ownIn || own->second == pm->second)) continue;
            const auto& m = ownIn ? *own : *pm;
            const auto& g = s.groups[m.second];
            size_t r = 0;
            while (r < g.members.size() && g.members[r].id != m.first) ++r;
            return bad(fp + "/groups/" + std::to_string(m.second) + "/members/" + std::to_string(r) + "/id", m.first, "member");
        }
    }
    std::set<std::string> anchors;
    for (size_t r = 0; r < s.weakAnchors.size(); ++r) {
        const std::string& id = s.weakAnchors[r];
        const std::string path = fp + "/weakAnchors/" + std::to_string(r);
        if (!here(id)) return bad(path, id, "sameSketch");
        if (index.entity(id)->entity->type != sketch::EntityType::Point) return bad(path, id, "point");
        if (!anchors.insert(id).second) return bad(path, id, "distinct");
    }
    std::set<std::string> chains;
    for (size_t r = 0; r < s.weakChains.size(); ++r) {
        const std::string& id = s.weakChains[r];
        const std::string path = fp + "/weakChains/" + std::to_string(r);
        if (!here(id)) return bad(path, id, "sameSketch");
        if (index.entity(id)->entity->type != sketch::EntityType::Point) return bad(path, id, "point");
        if (!chains.insert(id).second) return bad(path, id, "distinct");
    }
    if (const auto& u = s.underlay) {
        auto schema = [&](const char* name, const char* detail) {
            return docError("DOC_SCHEMA", fp + "/underlay/" + name).with("name", std::string(name)).with("detail", std::string(detail));
        };
        if (!sketch::underlayBytesMatch(u->mime, u->bytes)) return schema("image", "the image does not decode as its type");
        if (!(u->width > 0) || !std::isfinite(u->width)) return schema("width", "must be above 0");
        if (!std::isfinite(u->x) || !std::isfinite(u->y)) return schema("origin", "not a finite number");
        if (!(u->opacity > 0 && u->opacity <= 1)) return schema("opacity", "must be in (0, 1]");
    }
    return okStatus();
}

Status checkConnectionCut(const Json& def, const std::string& fp) {
    auto bad = [&](const char* name, const char* detail) {
        return docError("DOC_SCHEMA", fp + "/" + name).with("name", std::string(name)).with("detail", std::string(detail));
    };
    const Json& fr = def["frame"];
    using V3 = std::array<double, 3>;
    auto vec = [&](const char* k) { return V3{fr[k][0].get<double>(), fr[k][1].get<double>(), fr[k][2].get<double>()}; };
    auto dot = [](const V3& a, const V3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
    const V3 x = vec("x"), y = vec("y"), z = vec("z");
    for (const V3* v : {&x, &y, &z})
        if (!(std::abs(std::sqrt(dot(*v, *v)) - 1) <= DOC_FRAME_TOL)) return bad("frame", "not an orthonormal frame");
    if (!(std::abs(dot(x, y)) <= DOC_FRAME_TOL && std::abs(dot(y, z)) <= DOC_FRAME_TOL && std::abs(dot(z, x)) <= DOC_FRAME_TOL)) return bad("frame", "not an orthonormal frame");
    const bool rev = def.contains("revolve"), box = def.contains("box"), prism = def.contains("prism"), ops = def.contains("sheetOps");
    if (int(rev) + int(box) + int(prism) + int(ops) != 1) return bad(ops ? "sheetOps" : rev ? (box ? "box" : "prism") : box ? "prism" : "revolve", "exactly one of revolve, box, prism, sheetOps");
    if (rev)
        for (const auto& v : def["revolve"])
            if (!(v[0].get<double>() >= 0)) return bad("revolve", "radius below 0");
    if (prism && !(def["prism"]["z"][0].get<double>() < def["prism"]["z"][1].get<double>())) return bad("prism", "z[0] must be below z[1]");
    if (prism && def["prism"].contains("twist") && !(std::abs(def["prism"]["twist"].get<double>()) <= 36000)) return bad("prism", "twist above 100 turns");
    if (def.contains("arcs")) {
        if (!rev && !prism) return bad("arcs", "only with revolve or prism");
        const size_t n = rev ? def["revolve"].size() : def["prism"]["profile"].size();
        std::set<size_t> seen;
        for (const auto& a : def["arcs"]) {
            const size_t to = a["to"].get<size_t>();
            if (to >= n || !seen.insert(to).second || (rev && !(a["through"][0].get<double>() >= 0))) return bad("arcs", "vertex out of range, repeated or radius below 0");
        }
    }
    if (box)
        for (const char* k : {"x", "y", "z"})
            if (!(def["box"][k][0].get<double>() < def["box"][k][1].get<double>())) return bad("box", "the minimum must be below the maximum");
    if (def.contains("thread"))
        for (const char* k : {"d", "pitch", "length"})
            if (!(def["thread"][k].get<double>() > 0)) return bad("thread", "d, pitch and length above 0");
    if (def.contains("diameter") && !(def["diameter"].get<double>() > 0)) return bad("diameter", "must be above 0");
    if (def.contains("pattern")) {
        const Json& pt = def["pattern"];
        const double tw = prism ? def["prism"].value("twist", 0.0) : 0.0;
        if (!prism || def.contains("arcs") || pt["count"].get<int>() > 360 || (pt.value("crossed", false) && tw == 0)) return bad("pattern", "only a prism without arcs, count up to 360, crossed only with a twist");
    }
    return okStatus();
}

struct IdRef {
    std::string id, path;
    IdKind kind;
};

template <class Fn>
void forEachDocumentId(const Document& d, Fn&& fn) {
    for (size_t i = 0; i < d.variables().size(); ++i)
        fn(d.variables()[i].id, IdKind::Variable, [&] { return "/variables/" + std::to_string(i) + "/id"; });
    for (size_t i = 0; i < d.variantTables().size(); ++i)
        fn(d.variantTables()[i].id, IdKind::Table, [&] { return "/variantTables/" + std::to_string(i) + "/id"; });
    for (size_t i = 0; i < d.elementGroups().size(); ++i)
        fn(d.elementGroups()[i].id, IdKind::ElementGroup, [&] { return "/elementGroups/" + std::to_string(i) + "/id"; });
}

template <class Fn>
void forEachElementId(const Element& el, size_t ei, bool withSketches, Fn&& fn) {
    const std::string ep = elPath(ei);
    fn(el.id(), IdKind::Element, [&] { return ep + "/id"; });
    for (size_t fi = 0; fi < el.features().size(); ++fi) {
        const Feature& f = *el.features()[fi];
        fn(f.id(), IdKind::Feature, [&] { return fPath(ei, fi) + "/id"; });
        if (const auto* s = withSketches ? f.sketchData() : nullptr) {
            for (size_t k = 0; k < s->entities.size(); ++k)
                fn(s->entities[k].id, IdKind::Entity, [&] { return fPath(ei, fi) + "/entities/" + std::to_string(k) + "/id"; });
            for (size_t k = 0; k < s->constraints.size(); ++k)
                fn(s->constraints[k].id, IdKind::Constraint, [&] { return fPath(ei, fi) + "/constraints/" + std::to_string(k) + "/id"; });
            for (size_t k = 0; k < s->groups.size(); ++k)
                fn(s->groups[k].id, IdKind::Group, [&] { return fPath(ei, fi) + "/groups/" + std::to_string(k) + "/id"; });
        }
        if (const auto* p = withSketches && f.type() == FeatureType::Sketch3d ? f.pattern() : nullptr) {
            const auto ids = [&](const char* list, IdKind kind) {
                const auto it = p->def().find(list);
                if (it == p->def().end() || !it->is_array()) return;
                for (size_t k = 0; k < it->size(); ++k) {
                    const Json& item = (*it)[k];
                    if (item.is_object() && item.contains("id") && item["id"].is_string())
                        fn(item["id"].get<std::string>(), kind,
                           [&] { return fPath(ei, fi) + "/" + list + "/" + std::to_string(k) + "/id"; });
                }
            };
            ids("entities", IdKind::Entity);
            ids("constraints", IdKind::Constraint);
        }
    }
    auto at = [&](const char* list, size_t i) { return ep + "/" + list + "/" + std::to_string(i) + "/id"; };
    for (size_t i = 0; i < el.sections().size(); ++i) fn(el.sections()[i].id, IdKind::Feature, [&] { return at("sections", i); });
    for (size_t i = 0; i < el.instances().size(); ++i) fn(el.instances()[i].id(), IdKind::Instance, [&] { return at("instances", i); });
    for (size_t i = 0; i < el.mates().size(); ++i) fn(el.mates()[i].id(), IdKind::Mate, [&] { return at("mates", i); });
    for (size_t i = 0; i < el.welds().size(); ++i) fn(el.welds()[i]["id"].get<std::string>(), IdKind::Weld, [&] { return at("welds", i); });
    for (size_t i = 0; i < el.patterns().size(); ++i) fn(el.patterns()[i].id(), IdKind::Pattern, [&] { return at("patterns", i); });
    for (size_t i = 0; i < el.motions().size(); ++i) fn(el.motions()[i].id(), IdKind::Motion, [&] { return at("motions", i); });
    for (size_t i = 0; i < el.annotations().size(); ++i)
        fn(el.annotations()[i]["id"].get<std::string>(), IdKind::Annotation, [&] { return at("annotations", i); });
    for (size_t i = 0; i < el.studies().size(); ++i) fn(el.studies()[i]["id"].get<std::string>(), IdKind::Study, [&] { return at("studies", i); });
    for (size_t si = 0; si < el.sheets().size(); ++si) {
        const Sheet& sh = el.sheets()[si];
        const std::string sp = ep + "/sheets/" + std::to_string(si);
        auto in = [&](const char* list, size_t i) { return sp + "/" + list + "/" + std::to_string(i) + "/id"; };
        fn(sh.id(), IdKind::Sheet, [&] { return sp + "/id"; });
        for (size_t i = 0; i < sh.views().size(); ++i) fn(sh.views()[i].id(), IdKind::View, [&] { return in("views", i); });
        for (size_t i = 0; i < sh.dimensions().size(); ++i) fn(sh.dimensions()[i].id, IdKind::Dimension, [&] { return in("dimensions", i); });
        for (size_t i = 0; i < sh.texts().size(); ++i) fn(sh.texts()[i].id(), IdKind::Text, [&] { return in("texts", i); });
        for (size_t i = 0; i < sh.marks().size(); ++i) fn(sh.marks()[i].id, IdKind::Mark, [&] { return in("marks", i); });
        for (size_t i = 0; i < sh.constructions().size(); ++i)
            fn(sh.constructions()[i].id, IdKind::Construction, [&] { return in("constructions", i); });
        for (size_t i = 0; i < sh.tables().size(); ++i) fn(sh.tables()[i].id(), IdKind::SheetTable, [&] { return in("tables", i); });
    }
}

Status duplicateOfChanged(const Document& d, size_t k, const std::vector<IdRef>& own) {
    std::unordered_set<std::string> mine;
    for (const auto& r : own) mine.insert(r.id);
    std::unordered_set<std::string> before;
    size_t after = d.elements().size();
    forEachDocumentId(d, [&](const std::string& id, IdKind, const auto&) {
        if (mine.count(id)) before.insert(id);
    });
    for (size_t ej = 0; ej < d.elements().size() && after == d.elements().size(); ++ej) {
        if (ej == k) continue;
        auto hit = [&](const std::string& id) {
            if (!mine.count(id)) return;
            if (ej < k) before.insert(id);
            else after = ej;
        };
        forEachElementId(d.elements()[ej], ej, false, [&](const std::string& id, IdKind, const auto&) { hit(id); });
        for (const auto& f : d.elements()[ej].features()) {
            if (!f->sketchData()) continue;
            const auto ids = sketchIds(f);
            if (ids->size() < mine.size()) {
                for (const auto& [id, at] : *ids) hit(id);
            } else {
                for (const auto& id : mine)
                    if (ids->count(id)) hit(id);
            }
        }
    }
    std::unordered_set<std::string> seen;
    for (const auto& r : own)
        if (!seen.insert(r.id).second || before.count(r.id)) return docError("DOC_DUPLICATE_ID", r.path).with("id", r.id);
    if (after == d.elements().size()) return okStatus();
    std::optional<Error> first;
    forEachElementId(d.elements()[after], after, true, [&](const std::string& id, IdKind, const auto& path) {
        if (!first && mine.count(id)) first = docError("DOC_DUPLICATE_ID", path()).with("id", id);
    });
    return *first;
}

const auto entityRefs = [](const sketch::Entity& e) {
    std::vector<std::pair<std::string, std::string>> refs;
    switch (e.type) {
        case sketch::EntityType::Line: refs = {{"p1", e.p1}, {"p2", e.p2}}; break;
        case sketch::EntityType::Circle: refs = {{"center", e.center}}; break;
        case sketch::EntityType::Ellipse: refs = {{"center", e.center}}; break;
        case sketch::EntityType::EllipseArc: refs = {{"center", e.center}, {"start", e.start}, {"end", e.end}}; break;
        case sketch::EntityType::Arc: refs = {{"center", e.center}, {"start", e.start}, {"end", e.end}}; break;
        case sketch::EntityType::Text: refs = {{"anchor", e.center}}; break;
        case sketch::EntityType::Bezier:
        case sketch::EntityType::BSpline:
            for (size_t i = 0; i < e.poles.size(); ++i) refs.push_back({"poles/" + std::to_string(i), e.poles[i]});
            break;
        default: break;
    }
    return refs;
};

Status checkElementGroupsAndFolders(const Document& d, size_t e0, size_t e1) {
    for (size_t ei = e0; ei < e1; ++ei)
        if (!d.elements()[ei].group().empty() && !d.elementGroup(d.elements()[ei].group()))
            return docError("DOC_DANGLING_REF", "/elements/" + std::to_string(ei) + "/group").with("id", d.elements()[ei].group());
    for (size_t ei = e0; ei < e1; ++ei) {
        const Element& el = d.elements()[ei];
        if (el.folders().empty()) continue;
        std::set<std::string> objects;
        for (const auto& f : el.features()) objects.insert(f->id());
        if (el.isAssembly()) {
            for (const auto& in : el.instances()) objects.insert(in.id());
            for (const auto& m : el.mates()) objects.insert(m.id());
            for (const auto& w : el.welds()) objects.insert(w.value("id", std::string()));
            for (const auto& pt : el.patterns()) objects.insert(pt.id());
        }
        std::set<std::string> folderIds, placed;
        for (size_t k = 0; k < el.folders().size(); ++k) {
            const TreeFolder& fo = el.folders()[k];
            const std::string fp = "/elements/" + std::to_string(ei) + "/folders/" + std::to_string(k);
            if (!folderIds.insert(fo.id).second) return docError("DOC_DUPLICATE_ID", fp + "/id").with("id", fo.id);
            std::vector<int> at;
            for (size_t m = 0; m < fo.members.size(); ++m) {
                const std::string& id = fo.members[m];
                const std::string mp = fp + "/members/" + std::to_string(m);
                if (!objects.contains(id)) return docError("DOC_DANGLING_REF", mp).with("id", id);
                if (!placed.insert(id).second) return docError("DOC_DUPLICATE_ID", mp).with("id", id);
                if (!el.isAssembly()) at.push_back(el.indexOf(id));
            }
            std::sort(at.begin(), at.end());
            if (!at.empty() && at.back() - at.front() + 1 != int(at.size()))
                return docError("DOC_FOLDER_ORDER", fp + "/members").with("id", fo.id);
        }
    }
    return okStatus();
}

Status checkVariablesAndTables(const Document& d, size_t e0, size_t e1, bool all) {
    for (size_t i = 0; all && i < d.variables().size(); ++i) {
        const Variable& v = d.variables()[i];
        const std::string vp = "/variables/" + std::to_string(i);
        if ((v.type == "list") != !v.values.empty()) return docError("DOC_SCHEMA", vp).with("name", std::string("values")).with("detail", v.type == "list" ? std::string("required for type list") : "not allowed for type " + v.type);
        std::set<std::string> seen;
        for (const auto& x : v.values)
            if (!seen.insert(x).second) return docError("DOC_SCHEMA", vp + "/values").with("name", std::string("values")).with("detail", std::string("repeated value"));
        if (v.textValues && v.type != "list") return docError("DOC_SCHEMA", vp).with("name", std::string("valueType")).with("detail", "not allowed for type " + v.type).with("allowed", std::vector<std::string>{"list"});
        if (!v.params.empty() && v.type != "float") return docError("DOC_SCHEMA", vp).with("name", std::string("params")).with("detail", "not allowed for type " + v.type).with("allowed", std::vector<std::string>{"float"});
        std::set<std::string> ps;
        for (const auto& p : v.params)
            if (!ps.insert(p).second || p == v.name) return docError("DOC_SCHEMA", vp + "/params").with("name", std::string("params")).with("detail", std::string("repeated parameter or the name of the variable"));
    }
    for (size_t ti = 0; all && ti < d.variantTables().size(); ++ti) {
        const VariantTable& t = d.variantTables()[ti];
        const std::string tp = "/variantTables/" + std::to_string(ti);
        for (size_t r = 0; r < t.variants.size(); ++r)
            if (t.variants[r].values.size() != t.columns.size())
                return docError("DOC_SCHEMA", tp + "/variants/" + std::to_string(r) + "/values").with("name", std::string("values")).with("detail", std::string("one value per column"));
        if (!t.row(t.active)) return docError("DOC_SCHEMA", tp + "/active").with("name", std::string("active")).with("detail", std::string("no such row"));
    }
    for (size_t ei = e0; ei < e1; ++ei)
        for (size_t ii = 0; ii < d.elements()[ei].instances().size(); ++ii) {
            const Instance& in = d.elements()[ei].instances()[ii];
            const std::string ip = "/elements/" + std::to_string(ei) + "/instances/" + std::to_string(ii);
            std::set<std::string> tables, vars;
            for (const auto& r : in.variantRows())
                if (!tables.insert(r.table).second) return docError("DOC_SCHEMA", ip + "/variantRows").with("name", std::string("variantRows")).with("detail", std::string("repeated table"));
            for (const auto& o : in.overrides())
                if (!vars.insert(o.variable).second) return docError("DOC_SCHEMA", ip + "/overrides").with("name", std::string("overrides")).with("detail", std::string("repeated variable"));
            std::set<std::string> paths;
            for (size_t fi = 0; fi < in.form().size(); ++fi) {
                const auto& f = in.form()[fi];
                const std::string fp = ip + "/form/" + std::to_string(fi);
                if (!paths.insert(f.path).second) return docError("DOC_SCHEMA", fp + "/path").with("name", std::string("path")).with("detail", std::string("repeated path"));
                double q = 0;
                for (double c : f.rotation) q += c * c;
                if (std::abs(std::sqrt(q) - 1) > 1e-6) return docError("DOC_SCHEMA", fp + "/rotation").with("name", std::string("rotation")).with("detail", std::string("not a unit quaternion"));
            }
        }
    return okStatus();
}

Status checkAppearances(const Document& d, size_t e0, size_t e1, bool all) {
    for (size_t ei = e0; ei < e1; ++ei) {
        const auto& fc = d.elements()[ei].faceColors();
        for (size_t i = 1; i < fc.size(); ++i)
            if (fc[i].first == fc[i - 1].first)
                return docError("DOC_SCHEMA", "/elements/" + std::to_string(ei) + "/faceColors").with("name", std::string("faceColors")).with("detail", std::string("repeated face"));
    }
    for (size_t ei = e0; ei < e1; ++ei) {
        const Element& e = d.elements()[ei];
        const std::string ep = "/elements/" + std::to_string(ei);
        const auto repeated = [](const auto& v) {
            for (size_t i = 1; i < v.size(); ++i)
                if (v[i].first == v[i - 1].first) return true;
            return false;
        };
        if (repeated(e.bodyAppearances())) return docError("DOC_SCHEMA", ep + "/bodyAppearances").with("name", std::string("bodyAppearances")).with("detail", std::string("repeated key"));
        if (repeated(e.faceAppearances())) return docError("DOC_SCHEMA", ep + "/faceAppearances").with("name", std::string("faceAppearances")).with("detail", std::string("repeated key"));
        if (repeated(e.instanceAppearances()))
            return docError("DOC_SCHEMA", ep + "/instanceAppearances").with("name", std::string("instanceAppearances")).with("detail", std::string("repeated key"));
    }
    {
        Status bad = okStatus();
        forEachAppearance(d, [&](const Json& a, const std::string& path) {
            if (!bad) return;
            const size_t ei = std::stoul(path.substr(10));
            if (ei < e0 || ei >= e1) return;
            if (auto r = appearance::fromJson(a); !r) {
                const Error& err = r.error();
                const std::string* sub = err.stringParam("path");
                const std::string* name = err.stringParam("name");
                bad = docError("DOC_SCHEMA", path + (sub ? *sub : std::string()))
                          .with("name", name ? *name : std::string("appearance"))
                          .with("detail", std::string("missing or invalid field of the appearance"));
                return;
            }
            for (const char* k : {"baseTexture", "normalMap", "roughnessMap"}) {
                if (!a.contains(k)) continue;
                const std::string id = a[k]["image"].get<std::string>();
                if (id.rfind("lib:", 0) == 0) continue;
                if (!std::any_of(d.images().begin(), d.images().end(), [&](const DocImage& im) { return im.id == id; })) {
                    bad = docError("DOC_SCHEMA", path + "/" + k + "/image").with("name", std::string("image")).with("detail", std::string("no such image of the document"));
                    return;
                }
            }
        });
        if (!bad) return bad;
    }
    if (all) {
        size_t total = 0;
        for (size_t i = 0; i < d.images().size(); ++i) {
            const DocImage& im = d.images()[i];
            const std::string ip = "/images/" + std::to_string(i);
            if (im.data.empty() || im.data.size() > appearance::IMAGE_MAX_BYTES || (i > 0 && im.id == d.images()[i - 1].id))
                return docError("DOC_SCHEMA", ip).with("name", std::string("images")).with("detail", std::string("empty, too large or repeated image"));
            total += im.data.size();
        }
        if (d.images().size() > appearance::IMAGES_MAX_COUNT || total > appearance::IMAGES_MAX_TOTAL_BYTES)
            return docError("DOC_SCHEMA", "/images").with("name", std::string("images")).with("detail", std::string("too many images or too large in total"));
    }
    return okStatus();
}

Status checkExplodedViews(const Document& d, size_t e0, size_t e1) {
    std::set<std::string> viewIds;

    for (size_t ei = e0; ei < e1; ++ei) {
        const auto& views = d.elements()[ei].explodedViews();
        bool active = false;
        for (size_t vi = 0; vi < views.size(); ++vi) {
            const Exploded& x = views[vi];
            const std::string xp = "/elements/" + std::to_string(ei) + "/explodedViews/" + std::to_string(vi);
            if (!viewIds.insert(x.id()).second) return docError("DOC_DUPLICATE_ID", xp + "/id").with("id", x.id());
            if (idNumber(x.id()) >= d.counters().explodedView) return docError("DOC_ID_COUNTER", xp + "/id").with("id", x.id());
            if (x.active() && active) return docError("DOC_SCHEMA", xp + "/active").with("name", std::string("active")).with("detail", std::string("second active exploded view"));
            active = active || x.active();
            std::set<std::string> seen;
            if (x.placements())
                for (const auto& p : *x.placements())
                    if (!seen.insert(p.instance).second) return docError("DOC_SCHEMA", xp + "/placements").with("name", std::string("placements")).with("detail", std::string("repeated instance"));
            seen.clear();
            for (const auto& m : x.suppressedMates())
                if (!seen.insert(m).second) return docError("DOC_SCHEMA", xp + "/suppressedMates").with("name", std::string("suppressedMates")).with("detail", std::string("repeated mate"));
            seen.clear();
            if (x.knownMates())
                for (const auto& m : *x.knownMates())
                    if (!seen.insert(m).second) return docError("DOC_SCHEMA", xp + "/knownMates").with("name", std::string("knownMates")).with("detail", std::string("repeated mate"));
            seen.clear();
            for (const auto& l : x.linePoints())
                if (!seen.insert(l.instance).second) return docError("DOC_SCHEMA", xp + "/linePoints").with("name", std::string("linePoints")).with("detail", std::string("repeated instance"));
        }
    }
    return okStatus();
}

Status checkLibraryCopies(const Document& d, size_t e0, size_t e1, bool all) {
    {
        std::set<std::string> ids;
        for (size_t li = 0; all && li < d.libraryParts().size(); ++li) {
            const LibraryPart& lp = d.libraryParts()[li];
            const std::string lpp = "/libraryParts/" + std::to_string(li);
            if (lp.id != lp.package + "@" + lp.fingerprint) return docError("DOC_SCHEMA", lpp + "/id").with("name", std::string("id")).with("detail", std::string("must be <package>@<fingerprint>"));
            if (!ids.insert(lp.id).second) return docError("DOC_DUPLICATE_ID", lpp + "/id").with("id", lp.id);
            const Document& c = *lp.document;
            bool links = false;
            forEachFileRef(c, [&](const std::string& f) { links = links || !isLibraryRef(f); });
            if (links) return docError("DOC_SCHEMA", lpp + "/document").with("name", std::string("document")).with("detail", std::string("a reference to a file not allowed"));
            if (auto st = semanticValidate(c); !st) {
                Error e = st.error();
                e.at(lpp + "/document" + e.path.value_or(""));
                return e;
            }
            if (!c.variantTable(lp.sizesTable)) return docError("DOC_DANGLING_REF", lpp + "/sizesTable").with("id", lp.sizesTable);
        }
        for (size_t ei = e0; ei < e1; ++ei)
            for (size_t ii = 0; ii < d.elements()[ei].instances().size(); ++ii) {
                const std::string& ref = d.elements()[ei].instances()[ii].refFile();
                if (!isLibraryRef(ref)) continue;
                const std::string id = ref.substr(std::char_traits<char>::length(LIBRARY_REF_PREFIX));
                if (!d.libraryPart(id))
                    return docError("DOC_DANGLING_REF", "/elements/" + std::to_string(ei) + "/instances/" + std::to_string(ii) + "/ref/library")
                        .with("id", id);
            }
    }
    return okStatus();
}

Status checkFreeForms(const Document& d, size_t e0, size_t e1) {
    for (size_t ei = e0; ei < e1; ++ei)
        for (size_t fi = 0; fi < d.elements()[ei].features().size(); ++fi) {
            const Feature& f = *d.elements()[ei].features()[fi];
            if (f.type() != FeatureType::Freeform || !f.pattern()) continue;
            const std::string fp = "/elements/" + std::to_string(ei) + "/features/" + std::to_string(fi);
            const Json& def = f.pattern()->def();
            const Json& nodes = def["nodes"];
            auto idOk = [](const std::string& id, char c) { return id.size() > 1 && id[0] == c && isNumberedId(id); };
            for (auto it = nodes.begin(); it != nodes.end(); ++it)
                if (!idOk(it.key(), 'n')) return docError("DOC_SCHEMA", fp + "/nodes/" + it.key()).with("name", std::string("nodes")).with("detail", std::string("node ID must be n<N>"));
            auto node = [&](const Json& v, const std::string& path) -> Status {
                if (!nodes.contains(v.get<std::string>())) return docError("DOC_DANGLING_REF", path).with("id", v.get<std::string>());
                return okStatus();
            };
            for (auto it = def["cells"].begin(); it != def["cells"].end(); ++it) {
                if (!idOk(it.key(), 'c')) return docError("DOC_SCHEMA", fp + "/cells/" + it.key()).with("name", std::string("cells")).with("detail", std::string("cell ID must be c<N>"));
                for (size_t k = 0; k < it.value().size(); ++k)
                    if (auto st = node(it.value()[k], fp + "/cells/" + it.key() + "/" + std::to_string(k)); !st) return st;
            }
            if (def.contains("creases"))
                for (size_t k = 0; k < def["creases"].size(); ++k)
                    for (size_t j = 0; j < 2; ++j)
                        if (auto st = node(def["creases"][k][j], fp + "/creases/" + std::to_string(k) + "/" + std::to_string(j)); !st) return st;
            if (def.contains("symmetry"))
                for (size_t k = 0; k < def["symmetry"].size(); ++k)
                    for (auto it = def["symmetry"][k]["pairs"].begin(); it != def["symmetry"][k]["pairs"].end(); ++it) {
                        const std::string path = fp + "/symmetry/" + std::to_string(k) + "/pairs/" + it.key();
                        if (!nodes.contains(it.key())) return docError("DOC_DANGLING_REF", path).with("id", it.key());
                        if (auto st = node(it.value(), path); !st) return st;
                    }
            if (def.contains("bindings"))
                for (size_t k = 0; k < def["bindings"].size(); ++k) {
                    const Json& b = def["bindings"][k];
                    if (b.contains("nodes"))
                        for (size_t j = 0; j < b["nodes"].size(); ++j)
                            if (auto st = node(b["nodes"][j], fp + "/bindings/" + std::to_string(k) + "/nodes/" + std::to_string(j)); !st) return st;
                    if (b.contains("side") && !def["cells"].contains(b["side"].get<std::string>().substr(0, b["side"].get<std::string>().find('/'))))
                        return docError("DOC_DANGLING_REF", fp + "/bindings/" + std::to_string(k) + "/side").with("id", b["side"].get<std::string>());
                }
        }
    return okStatus();
}

Status checkFrames(const Document& d, size_t e0, size_t e1) {
    for (size_t ei = e0; ei < e1; ++ei)
        for (size_t fi = 0; fi < d.elements()[ei].features().size(); ++fi) {
            const Feature& f = *d.elements()[ei].features()[fi];
            if (f.type() != FeatureType::Frame || !f.pattern()) continue;
            const std::string fp = "/elements/" + std::to_string(ei) + "/features/" + std::to_string(fi);
            std::set<std::string> groups;
            const Json& gs = f.pattern()->def()["groups"];
            for (size_t gi = 0; gi < gs.size(); ++gi) {
                const Json& g = gs[gi];
                const std::string gp = fp + "/groups/" + std::to_string(gi);
                if (!groups.insert(g["id"].get<std::string>()).second)
                    return docError("DOC_DUPLICATE_ID", gp + "/id").with("id", g["id"].get<std::string>());
                std::set<std::string> segs;
                for (size_t si = 0; si < g["segments"].size(); ++si)
                    if (!segs.insert(g["segments"][si].get<std::string>()).second)
                        return docError("DOC_SCHEMA", gp + "/segments/" + std::to_string(si)).with("name", std::string("segments")).with("detail", std::string("repeated segment"));
                auto copyRef = [&](const Json& prof, const std::string& path) -> Status {
                    const std::string id = prof["library"];
                    if (!d.libraryPart(id)) return docError("DOC_DANGLING_REF", path + "/library").with("id", id);
                    return okStatus();
                };
                if (auto st = copyRef(g["profile"], gp + "/profile"); !st) return st;
                if (g.contains("members"))
                    for (auto it = g["members"].begin(); it != g["members"].end(); ++it) {
                        if (it.value().contains("profile"))
                            if (auto st = copyRef(it.value()["profile"], gp + "/members/" + it.key() + "/profile"); !st) return st;
                        if (it.value().contains("extracted") && it.value()["extracted"] != true)
                            return docError("DOC_SCHEMA", gp + "/members/" + it.key() + "/extracted").with("name", std::string("extracted")).with("detail", std::string("only true")).with("allowed", std::vector<std::string>{"true"});
                    }
            }
            std::set<std::pair<std::string, std::string>> pairs;
            const Json& js = f.pattern()->def().contains("joints") ? f.pattern()->def()["joints"] : Json::array();
            for (size_t ji = 0; ji < js.size(); ++ji) {
                const Json& j = js[ji];
                const std::string jp = fp + "/joints/" + std::to_string(ji);
                std::string a = j["members"][0].get<std::string>(), b = j["members"][1].get<std::string>();
                if (a == b) return docError("DOC_SCHEMA", jp + "/members").with("name", std::string("members")).with("detail", std::string("two different members"));
                if (j.contains("through") && j["through"] != a && j["through"] != b)
                    return docError("DOC_SCHEMA", jp + "/through").with("name", std::string("through")).with("detail", std::string("one of the members")).with("allowed", std::vector<std::string>{a, b});
                if (j.size() < 2) return docError("DOC_SCHEMA", jp).with("name", std::string("joints")).with("detail", std::string("at least one field besides members"));
                if (b < a) std::swap(a, b);
                if (!pairs.insert({a, b}).second) return docError("DOC_SCHEMA", jp).with("name", std::string("joints")).with("detail", std::string("one override per pair of members"));
            }
            std::set<std::pair<std::string, std::string>> trimmed;
            const Json& ts = f.pattern()->def().contains("trims") ? f.pattern()->def()["trims"] : Json::array();
            for (size_t ti = 0; ti < ts.size(); ++ti) {
                const Json& t = ts[ti];
                const std::string tp = fp + "/trims/" + std::to_string(ti);
                const std::string m = t["member"].get<std::string>();
                for (size_t j = 0; j < t["to"].size(); ++j) {
                    const std::string to = t["to"][j].get<std::string>();
                    if (to == m) return docError("DOC_SCHEMA", tp + "/to").with("name", std::string("to")).with("detail", std::string("not the member itself"));
                    if (const auto slash = to.find('/'); to[0] == 'f' && slash != std::string::npos) {
                        const std::string other = to.substr(0, slash);
                        if (other == f.id()) return docError("DOC_SCHEMA", tp + "/to/" + std::to_string(j)).with("name", std::string("to")).with("detail", std::string("a member of this frame by its ID"));
                        if (const int oi = d.elements()[ei].indexOf(other); oi >= 0 && d.elements()[ei].features()[size_t(oi)]->type() != FeatureType::Frame)
                            return docError("DOC_DANGLING_REF", tp + "/to/" + std::to_string(j)).with("id", other);
                    }
                }
                if (!trimmed.insert({m, t["end"].get<std::string>()}).second) return docError("DOC_SCHEMA", tp).with("name", std::string("trims")).with("detail", std::string("one trim per member end"));
            }
            std::set<std::string> plateIds;
            std::set<std::pair<std::string, std::string>> capped;
            const Json& ps = f.pattern()->def().contains("plates") ? f.pattern()->def()["plates"] : Json::array();
            for (size_t pi = 0; pi < ps.size(); ++pi) {
                const Json& pl = ps[pi];
                const std::string pp = fp + "/plates/" + std::to_string(pi);
                const std::string id = pl["id"].get<std::string>(), kind = pl["kind"].get<std::string>();
                if (!plateIds.insert(id).second) return docError("DOC_DUPLICATE_ID", pp + "/id").with("id", id);
                static const std::map<std::string, std::pair<std::set<std::string>, std::set<std::string>>> fields = {
                    {"cap", {{"member", "end"}, {"fit", "inset"}}},
                    {"gusset", {{"members", "legs"}, {"chamfer", "position"}}},
                    {"sheet", {{"sketch"}, {"position"}}}};
                const auto& [required, optional] = fields.at(kind);
                for (const auto& r : required)
                    if (!pl.contains(r)) return docError("DOC_SCHEMA", pp).with("name", r).with("detail", "required for kind " + kind);
                for (auto it = pl.begin(); it != pl.end(); ++it)
                    if (it.key() != "id" && it.key() != "kind" && it.key() != "thickness" && it.key() != "extracted" && it.key() != "material" &&
                        !required.count(it.key()) && !optional.count(it.key()))
                        return docError("DOC_SCHEMA", pp + "/" + it.key()).with("name", it.key()).with("detail", "not allowed for kind " + kind);
                if (pl.contains("position")) {
                    const std::string pos = pl["position"].get<std::string>();
                    const bool ok = pos == "center" || (kind == "gusset" ? pos == "top" || pos == "bottom" : pos == "front" || pos == "back");
                    if (!ok) return docError("DOC_SCHEMA", pp + "/position").with("name", std::string("position")).with("detail", "not allowed for kind " + kind).with("allowed", kind == "gusset" ? std::vector<std::string>{"center", "top", "bottom"} : std::vector<std::string>{"center", "front", "back"});
                }
                if (kind == "gusset" && pl["members"][0] == pl["members"][1])
                    return docError("DOC_SCHEMA", pp + "/members").with("name", std::string("members")).with("detail", std::string("two different members"));
                if (kind == "cap" && !capped.insert({pl["member"].get<std::string>(), pl["end"].get<std::string>()}).second)
                    return docError("DOC_SCHEMA", pp).with("name", std::string("plates")).with("detail", std::string("one cap per member end"));
            }
        }
    return okStatus();
}

Status checkSolutionCopies(const Document& d, size_t e0, size_t e1, bool all) {
    {
        std::set<std::string> ids;
        for (size_t si = 0; all && si < d.solutions().size(); ++si) {
            const SolutionCopy& sc = d.solutions()[si];
            const std::string sp = "/solutions/" + std::to_string(si);
            if (sc.id != sc.package + "@" + sc.fingerprint) return docError("DOC_SCHEMA", sp + "/id").with("name", std::string("id")).with("detail", std::string("must be <package>@<fingerprint>"));
            if (!ids.insert(sc.id).second) return docError("DOC_DUPLICATE_ID", sp + "/id").with("id", sc.id);
        }
        for (size_t ei = e0; ei < e1; ++ei)
            for (size_t fi = 0; fi < d.elements()[ei].features().size(); ++fi) {
                const Feature& f = *d.elements()[ei].features()[fi];
                if (f.type() != FeatureType::Connection || !f.pattern()) continue;
                const std::string fp = "/elements/" + std::to_string(ei) + "/features/" + std::to_string(fi);
                const Json& def = f.pattern()->def();
                for (auto it = def["inputs"].begin(); it != def["inputs"].end(); ++it) {
                    const Json& v = it.value();
                    const bool point = v.is_array() && v.size() == 3 && v[0].is_number() && v[1].is_number() && v[2].is_number();
                    const bool sketch = v.is_object() && v.size() == 1 && v.contains("sketch") && v["sketch"].is_string() &&
                                        !v["sketch"].get<std::string>().empty();
                    const bool axes = v.is_array() && !v.empty() && std::all_of(v.begin(), v.end(), [](const Json& a) {
                                          return a.is_string() && !a.get<std::string>().empty();
                                      });
                    if (!(v.is_string() && !v.get<std::string>().empty()) && !point && !sketch && !axes)
                        return docError("DOC_SCHEMA", fp + "/inputs/" + pointerSegment(it.key())).with("name", std::string("inputs")).with("detail", std::string("a stable name, a list of them, a point [x, y, z] or {sketch}"));
                }
                for (auto it = def["choices"].begin(); it != def["choices"].end(); ++it)
                    if (!it.value().is_string() && !it.value().is_boolean())
                        return docError("DOC_SCHEMA", fp + "/choices/" + pointerSegment(it.key())).with("name", std::string("choices")).with("detail", std::string("a string or a boolean"));
                if (def.contains("tables"))
                    for (auto it = def["tables"].begin(); it != def["tables"].end(); ++it)
                        if (!it.value().is_string())
                            return docError("DOC_SCHEMA", fp + "/tables/" + pointerSegment(it.key())).with("name", std::string("tables")).with("detail", std::string("a copy ID string"));
                const std::string sid = def["solution"];
                if (!d.solution(sid)) return docError("DOC_DANGLING_REF", fp + "/solution").with("id", sid);
                if (def.contains("tables"))
                    for (auto it = def["tables"].begin(); it != def["tables"].end(); ++it)
                        if (!d.libraryPart(it.value().get<std::string>()))
                            return docError("DOC_DANGLING_REF", fp + "/tables/" + pointerSegment(it.key())).with("id", it.value().get<std::string>());
            }
    }
    return okStatus();
}

Status checkIdsAndCounters(const Document& d, size_t e0, bool all) {
    std::vector<IdRef> allIds;
    auto collect = [&](const std::string& id, IdKind kind, const auto& path) { allIds.push_back({id, path(), kind}); };
    if (all) {
        forEachDocumentId(d, collect);
        for (size_t ei = 0; ei < d.elements().size(); ++ei) forEachElementId(d.elements()[ei], ei, true, collect);
        std::set<std::string> seen;
        for (const auto& r : allIds)
            if (!seen.insert(r.id).second) return docError("DOC_DUPLICATE_ID", r.path).with("id", r.id);
    } else {
        forEachElementId(d.elements()[e0], e0, true, collect);
        if (auto st = duplicateOfChanged(d, e0, allIds); !st) return st;
    }
    for (const auto& r : allIds) {
        int64_t counter = 0;
        switch (r.kind) {
            case IdKind::Element: counter = d.counters().element; break;
            case IdKind::Feature: counter = d.counters().feature; break;
            case IdKind::Entity: counter = d.counters().entity; break;
            case IdKind::Constraint: counter = d.counters().constraint; break;
            case IdKind::Variable: counter = d.counters().variable; break;
            case IdKind::Instance: counter = d.counters().instance; break;
            case IdKind::Mate: counter = d.counters().mate; break;
            case IdKind::Sheet: counter = d.counters().sheet; break;
            case IdKind::View: counter = d.counters().view; break;
            case IdKind::Annotation: counter = d.counters().annotation; break;
            case IdKind::Dimension: counter = d.counters().dimension; break;
            case IdKind::Group: counter = d.counters().group; break;
            case IdKind::Table: counter = d.counters().table; break;
            case IdKind::Weld: counter = d.counters().weld; break;
            case IdKind::Text: counter = d.counters().text; break;
            case IdKind::Pattern: counter = d.counters().pattern; break;
            case IdKind::Mark: counter = d.counters().mark; break;
            case IdKind::ElementGroup: counter = d.counters().elementGroup; break;
            case IdKind::Construction: counter = d.counters().construction; break;
            case IdKind::SheetTable: counter = d.counters().sheetTable; break;
            case IdKind::Study: counter = d.counters().study; break;
            case IdKind::Motion: counter = d.counters().motion; break;
        }
        if (idNumber(r.id) >= counter) return docError("DOC_ID_COUNTER", r.path).with("id", r.id);
    }
    return okStatus();
}

Status checkStudies(const Document& d, size_t e0, size_t e1) {
    for (size_t ei = e0; ei < e1; ++ei)
        for (size_t si = 0; si < d.elements()[ei].studies().size(); ++si) {
            const Json& st = d.elements()[ei].studies()[si];
            const std::string sp = "/elements/" + std::to_string(ei) + "/studies/" + std::to_string(si);
            for (const char* list : {"fixtures", "loads"}) {
                std::set<std::string> seen;
                const Json& items = st[list];
                for (size_t k = 0; k < items.size(); ++k)
                    if (!seen.insert(items[k]["id"].get<std::string>()).second)
                        return docError("DOC_DUPLICATE_ID", sp + "/" + list + "/" + std::to_string(k) + "/id").with("id", items[k]["id"].get<std::string>());
            }
        }
    return okStatus();
}

Status checkDrawings(const Document& d, size_t e0, size_t e1) {
    for (size_t ei = e0; ei < e1; ++ei)
        for (size_t si = 0; si < d.elements()[ei].sheets().size(); ++si) {
            const auto& sh = d.elements()[ei].sheets()[si];
            const std::string sp = "/elements/" + std::to_string(ei) + "/sheets/" + std::to_string(si);
            if (!scaleValue(sh.scale())) return docError("DOC_SCHEMA", sp + "/scale").with("name", std::string("scale")).with("detail", std::string("a:b with a and b above 0"));
            for (size_t vi = 0; vi < sh.views().size(); ++vi) {
                const auto& v = sh.views()[vi];
                const std::string vp = sp + "/views/" + std::to_string(vi);
                if (v.scale() && !scaleValue(*v.scale())) return docError("DOC_SCHEMA", vp + "/scale").with("name", std::string("scale")).with("detail", std::string("a:b with a and b above 0"));
                if (v.half().empty() && v.halfExtra() != 0) return docError("DOC_SCHEMA", vp + "/halfExtra").with("name", std::string("halfExtra")).with("detail", std::string("only with half")).with("allowed", std::vector<std::string>{"half"});
                if (!v.quarters().empty() && !v.half().empty()) return docError("DOC_SCHEMA", vp + "/quarters").with("name", std::string("quarters")).with("detail", std::string("not with half"));
                const bool plane = v.orientation() == "plane";
                if (!plane && v.plane().has_value()) return docError("DOC_SCHEMA", vp + "/plane").with("name", std::string("plane")).with("detail", std::string("only with orientation plane"));
                if (plane != v.normal().has_value()) return docError("DOC_SCHEMA", vp + "/normal").with("name", std::string("normal")).with("detail", std::string(plane ? "required for orientation plane" : "only with orientation plane"));
                if (plane != v.up().has_value()) return docError("DOC_SCHEMA", vp + "/up").with("name", std::string("up")).with("detail", std::string(plane ? "required for orientation plane" : "only with orientation plane"));
                if (plane) {
                    const auto& n = *v.normal();
                    const auto& u = *v.up();
                    auto dot = [](const std::array<double, 3>& a, const std::array<double, 3>& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
                    if (std::abs(std::sqrt(dot(n, n)) - 1) > VIEW_AXIS_TOL) return docError("DOC_SCHEMA", vp + "/normal").with("name", std::string("normal")).with("detail", std::string("not a unit vector"));
                    if (std::abs(std::sqrt(dot(u, u)) - 1) > VIEW_AXIS_TOL || std::abs(dot(n, u)) > VIEW_AXIS_TOL)
                        return docError("DOC_SCHEMA", vp + "/up").with("name", std::string("up")).with("detail", std::string("not a unit vector orthogonal to normal"));
                }
                auto bindPointBad = [](const Json& p, bool coords) {
                    auto one = [](const Json& q) {
                        if (!q.is_object()) return false;
                        int names = 0;
                        for (const char* key : {"vertex", "center", "mid", "edge"}) names += q.contains(key) ? 1 : 0;
                        return names == 1 && !(q.contains("at") && !q.contains("edge"));
                    };
                    if (!p.is_object()) return true;
                    const bool byCoords = coords && (p.contains("x") || p.contains("y"));
                    if (!byCoords) return !one(p);
                    for (const char* key : {"vertex", "center", "mid", "edge", "at"})
                        if (p.contains(key)) return true;
                    for (const char* key : {"x", "y"})
                        if (p.contains(key) && !one(p[key])) return true;
                    return false;
                };
                if (v.lineBind() && v.lineBind()->contains("points"))
                    for (size_t pi = 0; pi < (*v.lineBind())["points"].size(); ++pi) {
                        const Json& p = (*v.lineBind())["points"][pi];
                        const std::string pp = vp + "/lineBind/points/" + std::to_string(pi);
                        int names = 0;
                        for (const char* key : {"vertex", "center", "mid", "edge"}) names += p.contains(key) ? 1 : 0;
                        if (names == 1 && p.contains("at") && !p.contains("edge"))
                            return docError("DOC_SCHEMA", pp + "/at").with("name", std::string("at")).with("detail", std::string("only with edge")).with("allowed", std::vector<std::string>{"edge"});
                        if (bindPointBad(p, true)) return docError("DOC_SCHEMA", pp).with("name", std::string("lineBind")).with("detail", std::string("exactly one of vertex, center, mid, edge, or x and y")).with("allowed", std::vector<std::string>{"vertex", "center", "mid", "edge", "x", "y"});
                    }
                if (v.pathBind()) {
                    const Json& pb = *v.pathBind();
                    if (!pb.is_array() || v.path().size() < 3 || pb.size() != v.path().size())
                        return docError("DOC_SCHEMA", vp + "/pathBind").with("name", std::string("pathBind")).with("detail", std::string("only with a path of 3 points or more, of its length"));
                    for (size_t pi = 0; pi < pb.size(); ++pi)
                        if (!pb[pi].is_null() && bindPointBad(pb[pi], true))
                            return docError("DOC_SCHEMA", vp + "/pathBind/" + std::to_string(pi)).with("name", std::string("pathBind")).with("detail", std::string("exactly one of vertex, center, mid, edge, or x and y")).with("allowed", std::vector<std::string>{"vertex", "center", "mid", "edge", "x", "y"});
                }
                if (v.centerBind()) {
                    const Json& p = *v.centerBind();
                    int names = 0;
                    for (const char* key : {"vertex", "center", "mid", "edge"}) names += p.contains(key) ? 1 : 0;
                    if (names != 1) return docError("DOC_SCHEMA", vp + "/centerBind").with("name", std::string("centerBind")).with("detail", std::string("exactly one of vertex, center, mid, edge")).with("allowed", std::vector<std::string>{"vertex", "center", "mid", "edge"});
                    if (p.contains("at") && !p.contains("edge")) return docError("DOC_SCHEMA", vp + "/centerBind/at").with("name", std::string("at")).with("detail", std::string("only with edge")).with("allowed", std::vector<std::string>{"edge"});
                }
            }
            for (size_t ai = 0; ai < sh.dimensions().size(); ++ai) {
                const auto& a = sh.dimensions()[ai];
                if (a.kind != "angle") continue;
                for (size_t ri = 0; ri < a.refs.size(); ++ri) {
                    const bool point = a.refs[ri].kind == "vertex" || a.refs[ri].kind == "center";
                    const bool ok = a.refs.size() == 3 ? point || a.refs[ri].kind == "edge" : !point;
                    if (!ok)
                        return docError("DOC_SCHEMA", sp + "/dimensions/" + std::to_string(ai) + "/refs/" + std::to_string(ri))
                            .with("name", std::string("refs")).with("detail", std::string("vertex and center only at an angle by three references"));
                }
            }
            for (size_t ai = 0; ai < sh.dimensions().size(); ++ai) {
                const auto& f = sh.dimensions()[ai].fit;
                if (!f) continue;
                const std::string fp = sp + "/dimensions/" + std::to_string(ai) + "/fit";
                const bool dev = f->contains("upper") || f->contains("lower");
                if (f->contains("angleClass")) {
                    if (dev || f->contains("field") || sh.dimensions()[ai].kind != "angle")
                        return docError("DOC_SCHEMA", fp).with("name", std::string("angleClass")).with("detail", std::string("alone, at an angular dimension"));
                    continue;
                }
                if (f->contains("angleLayout")) return docError("DOC_SCHEMA", fp).with("name", std::string("angleLayout")).with("detail", std::string("only with angleClass")).with("allowed", std::vector<std::string>{"angleClass"});
                if (f->contains("field") && !pmi::parseField((*f)["field"].get<std::string>()))
                    return docError("DOC_SCHEMA", fp + "/field").with("name", std::string("field")).with("detail", std::string("unknown tolerance field"));
                if (dev && !(f->contains("upper") && f->contains("lower") && (*f)["upper"].get<double>() > (*f)["lower"].get<double>()))
                    return docError("DOC_SCHEMA", fp).with("name", std::string("fit")).with("detail", std::string("upper and lower, upper above lower")).with("allowed", std::vector<std::string>{"upper", "lower"});
                if (!dev && !f->contains("field")) return docError("DOC_SCHEMA", fp).with("name", std::string("fit")).with("detail", std::string("field, or upper and lower")).with("allowed", std::vector<std::string>{"field", "upper", "lower"});
            }
            for (size_t mi = 0; mi < sh.marks().size(); ++mi) {
                const auto& m = sh.marks()[mi];
                const std::string mp = sp + "/marks/" + std::to_string(mi);
                auto bad = [&](const char* name, const std::string& detail) {
                    return docError("DOC_SCHEMA", mp + "/" + name).with("name", std::string(name)).with("detail", detail);
                };
                const bool noSource = m.kind == "restRoughness" || m.kind == "partsList" || m.kind == "massCenter";
                if (m.kind == "generalTolerances") {
                    if (m.view.empty() ? m.source.empty() : !m.source.empty()) return bad("source", "exactly one of view, source");
                } else {
                    if (noSource ? !m.source.empty() : (m.source.empty() && !m.local))
                        return bad("source", (noSource ? "not allowed for kind " : "required without local for kind ") + m.kind);
                    if ((m.kind == "partsList") != m.view.empty()) return bad("view", (m.view.empty() ? "required for kind " : "not allowed for kind ") + m.kind);
                }
                if (m.local && m.kind != "annotation" && m.kind != "restRoughness") return bad("local", "not allowed for kind " + m.kind);
                if (m.local && m.kind == "restRoughness" && m.def && !restRoughnessViolation(*m.def).empty()) return bad("def", "inconsistent rest roughness");
                if (m.local != m.def.has_value()) return bad("def", "exactly with local");
                if (m.target && m.kind != "balloon" && m.kind != "annotation" && m.kind != "weld" && m.kind != "edgeMark") return bad("target", "not allowed for kind " + m.kind);
                if (!m.group.empty() && m.kind != "balloon") return bad("group", "not allowed for kind " + m.kind);
                if (!m.counts.empty() && (m.kind != "balloon" || m.counts.size() > 1 + m.group.size() ||
                                          std::any_of(m.counts.begin(), m.counts.end(), [](int c) { return c < 0; })))
                    return bad("counts", "only at a balloon, one per object, not below 0");
                if (!m.text.empty() && m.kind != "edgeMark" && m.kind != "centerHole") return bad("text", "not allowed for kind " + m.kind);
                if (m.forbidden && (m.kind != "centerHole" || !m.text.empty())) return bad("forbidden", "only at a center hole without text");
                if (!m.direction.empty() && m.kind != "massCenterLine") return bad("direction", "only at a mass centre line");
            }
        }
    return okStatus();
}

Status checkMachining(const Document& d, size_t e0, size_t e1) {
    for (size_t ei = e0; ei < e1; ++ei) {
        const auto& el = d.elements()[ei];
        if (!el.isMachining() || !el.machining()) continue;
        const Json& m = *el.machining();
        const std::string ep = "/elements/" + std::to_string(ei);
        auto bad = [&](const std::string& path, const char* name, const char* detail) {
            return docError("DOC_SCHEMA", ep + path).with("name", std::string(name)).with("detail", std::string(detail));
        };
        const std::string partId = m.contains("part") ? m["part"].value("element", std::string()) : std::string();
        const int pi = d.elementIndex(partId);
        if (pi < 0 || !(d.elements()[size_t(pi)].kind() == "part" || d.elements()[size_t(pi)].isBody()))
            return bad("/part/element", "element", "not a part or a body of the document");
        std::set<std::string> ids;
        std::set<std::string> tools;
        if (m.contains("tools"))
            for (size_t i = 0; i < m["tools"].size(); ++i) {
                const std::string id = m["tools"][i].value("id", std::string());
                if (!ids.insert(id).second) return bad("/tools/" + std::to_string(i) + "/id", "id", "repeated ID");
                tools.insert(id);
            }
        if (m.contains("setups"))
            for (size_t si = 0; si < m["setups"].size(); ++si) {
                const Json& st = m["setups"][si];
                const std::string sp = "/setups/" + std::to_string(si);
                if (!ids.insert(st.value("id", std::string())).second) return bad(sp + "/id", "id", "repeated ID");
                if (!st.contains("operations")) continue;
                for (size_t oi = 0; oi < st["operations"].size(); ++oi) {
                    const Json& op = st["operations"][oi];
                    const std::string opath = sp + "/operations/" + std::to_string(oi);
                    if (!ids.insert(op.value("id", std::string())).second) return bad(opath + "/id", "id", "repeated ID");
                    if (!tools.count(op.value("tool", std::string()))) return bad(opath + "/tool", "tool", "no such tool in the element");
                }
            }
    }
    return okStatus();
}

Status checkBodyImport(const Document& d, size_t e0, size_t e1) {
    for (size_t ei = e0; ei < e1; ++ei) {
        const auto& el = d.elements()[ei];
        const std::string ep = "/elements/" + std::to_string(ei);
        if (el.isBody() && (el.features().size() != 1 || el.features()[0]->type() != FeatureType::Import))
            return docError("DOC_SCHEMA", ep + "/features").with("name", std::string("features")).with("detail", std::string("a body holds exactly one import feature"));
        if (!el.isBody() && el.kind() != "part")
            for (size_t fi = 0; fi < el.features().size(); ++fi)
                if (el.features()[fi]->type() == FeatureType::Import)
                    return docError("DOC_SCHEMA", ep + "/features/" + std::to_string(fi) + "/type").with("name", std::string("type")).with("detail", std::string("import only in a part or a body"));
    }
    return okStatus();
}

Status checkMates(const Document& d, size_t e0, size_t e1) {

    for (size_t ei = e0; ei < e1; ++ei)
        for (size_t mi = 0; mi < d.elements()[ei].mates().size(); ++mi) {
            const auto& m = d.elements()[ei].mates()[mi];
            const std::string mp = "/elements/" + std::to_string(ei) + "/mates/" + std::to_string(mi);
            const bool slotRefs = m.type() == "slot" && (m.refs().size() == 2 || m.refs().size() == 3);
            if ((m.type() == "joint") != !m.kind().empty())
                return docError("DOC_SCHEMA", mp).with("name", std::string("kind")).with("detail", std::string("a joint has its kind, other types none"));
            if (m.limits()) {
                if (m.limits()->empty())
                    return docError("DOC_SCHEMA", mp + "/limits").with("name", std::string("limits")).with("detail", std::string("at least one coordinate"));
                const std::vector<std::string> coords = mateCoordinates(m.type(), m.kind());
                for (auto it = m.limits()->begin(); it != m.limits()->end(); ++it) {
                    if (std::find(coords.begin(), coords.end(), it.key()) == coords.end())
                        return docError("DOC_SCHEMA", mp + "/limits/" + it.key()).with("name", std::string("limits")).with("detail", "no coordinate " + it.key() + " at type " + m.type()).with("allowed", coords);
                    if (it.value().is_array() && it.value().size() == 2 && it.value()[0].is_null() && it.value()[1].is_null())
                        return docError("DOC_SCHEMA", mp + "/limits/" + it.key()).with("name", std::string("limits")).with("detail", std::string("at least one bound"));
                }
                if (m.limits()->contains("value") && m.value())
                    return docError("DOC_SCHEMA", mp + "/value").with("name", std::string("value")).with("detail", std::string("a mate in the limits mode has no value"));
            }
            if (!slotRefs && m.refs().size() != mateRefCount(m.type())) return docError("DOC_SCHEMA", mp).with("name", std::string("refs")).with("detail", "needs " + std::to_string(mateRefCount(m.type())) + " references for type " + m.type());
            if (m.type() == "screw" && !m.value()) return docError("DOC_SCHEMA", mp).with("name", std::string("value")).with("detail", std::string("screw needs the pitch"));
            if (!m.tolerances()) continue;
            for (auto it = m.tolerances()->begin(); it != m.tolerances()->end(); ++it)
                if (it.key() != "value" || !m.value()) return docError("DOC_SCHEMA", mp + "/tolerances/" + it.key()).with("name", std::string("tolerances")).with("detail", std::string("only value, with a value")).with("allowed", std::vector<std::string>{"value"});
            if (auto s = tolerancesValid(*m.tolerances(), mp, false); !s) return s;
        }
    return okStatus();
}

Status checkFeatureFields(const Document& d, size_t e0, size_t e1) {
    for (size_t ei = e0; ei < e1; ++ei)
        for (size_t fi = 0; fi < d.elements()[ei].features().size(); ++fi) {
            const auto& f = *d.elements()[ei].features()[fi];
            if (f.tolerances())
                if (auto s = tolerancesValid(*f.tolerances(), "/elements/" + std::to_string(ei) + "/features/" + std::to_string(fi), true); !s) return s;
            if (f.refHints())
                for (auto it = f.refHints()->begin(); it != f.refHints()->end(); ++it) {
                    const Json& h = it.value();
                    const std::string kind = h.value("kind", std::string());
                    const std::string type = h.contains("type") && h["type"].is_string() ? h["type"].get<std::string>() : std::string();
                    const bool ok = kind == "region" ? !h.contains("type") && h.contains("point") && h.contains("measure")
                                  : kind == "vertex" ? !h.contains("type")
                                  : kind == "edge"   ? (type == "line" || type == "circle" || type == "other")
                                                     : (type == "plane" || type == "cylinder" || type == "cone" || type == "sphere" ||
                                                        type == "torus" || type == "other");
                    if (!ok)
                        return docError("DOC_SCHEMA", "/elements/" + std::to_string(ei) + "/features/" + std::to_string(fi) + "/refHints/" + it.key())
                            .with("name", std::string("refHints")).with("detail", std::string("hint type not of its kind"));
                }
            if ((f.type() == FeatureType::Pattern || f.type() == FeatureType::Mirror) && f.pattern()) {
                const Json& pd = f.pattern()->def();
                if ((!pd.contains("features") || pd["features"].empty()) && !pd.value("body", false))
                    return docError("DOC_SCHEMA", "/elements/" + std::to_string(ei) + "/features/" + std::to_string(fi))
                        .with("name", std::string("features")).with("detail", std::string("features or body required")).with("allowed", std::vector<std::string>{"features", "body"});
                if (pd.value("mirrorOnly", false) && (f.type() != FeatureType::Mirror || !pd.value("body", false) ||
                                                      (pd.contains("features") && !pd["features"].empty())))
                    return docError("DOC_SCHEMA", "/elements/" + std::to_string(ei) + "/features/" + std::to_string(fi))
                        .with("name", std::string("mirrorOnly")).with("detail", std::string("only with a mirror of the whole body without features"));
                if (pd.value("mode", std::string()) == "points" && !pd.contains("sketch") && !pd.contains("refPoints"))
                    return docError("DOC_SCHEMA", "/elements/" + std::to_string(ei) + "/features/" + std::to_string(fi))
                        .with("name", std::string("sketch")).with("detail", std::string("sketch or refPoints required for mode points")).with("allowed", std::vector<std::string>{"sketch", "refPoints"});
            }
            if (f.type() == FeatureType::Gear && f.pattern()) {
                const Json& gd = f.pattern()->def();
                const std::string fp = "/elements/" + std::to_string(ei) + "/features/" + std::to_string(fi);
                const std::string form = gd.value("form", std::string());
                const bool rack = form == "rack", worm = form == "worm", wormPair = worm || form == "wormWheel";
                if (form != "bevel" && gd.contains("shaftAngle"))
                    return docError("DOC_SCHEMA", fp + "/shaftAngle").with("name", std::string("shaftAngle")).with("detail", std::string("only with form bevel"));
                for (const char* k : {"wormType", "diameterFactor", "starts"})
                    if (!wormPair && gd.contains(k))
                        return docError("DOC_SCHEMA", fp + "/" + k).with("name", std::string(k)).with("detail", std::string("only with form worm, wormWheel"));
                for (const char* k : {"diameterFactor", "starts"})
                    if (wormPair && !gd.contains(k))
                        return docError("DOC_SCHEMA", fp).with("name", std::string(k)).with("detail", std::string("required for form worm, wormWheel"));
                if (worm && gd.contains("teeth"))
                    return docError("DOC_SCHEMA", fp + "/teeth").with("name", std::string("teeth")).with("detail", std::string("a worm has starts, not teeth"));
                if (!rack && !worm && !gd.contains("teeth"))
                    return docError("DOC_SCHEMA", fp).with("name", std::string("teeth")).with("detail", std::string("required"));
                for (const char* k : {"edge", "length"})
                    if (!rack && gd.contains(k))
                        return docError("DOC_SCHEMA", fp + "/" + k).with("name", std::string(k)).with("detail", std::string("only with form rack"));
                if (rack && !gd.contains("edge"))
                    return docError("DOC_SCHEMA", fp).with("name", std::string("edge")).with("detail", std::string("required for form rack"));
                if (rack && gd.contains("teeth") == gd.contains("length"))
                    return docError("DOC_SCHEMA", fp)
                        .with("name", std::string("teeth")).with("detail", std::string("exactly one of teeth, length for form rack")).with("allowed", std::vector<std::string>{"teeth", "length"});
            }
            if (const auto* e = f.edgeFeature(); e && e->edges().empty() && e->faces().empty() && e->side1().empty())
                return docError("DOC_SCHEMA", "/elements/" + std::to_string(ei) + "/features/" + std::to_string(fi))
                    .with("name", std::string("edges")).with("detail", std::string("at least one of edges, faces, side1")).with("allowed", std::vector<std::string>{"edges", "faces", "side1"});
            if (const auto* e = f.edgeFeature();
                e && (!e->side1().empty() || !e->side2().empty() || !e->middle().empty()) &&
                (e->side1().empty() || e->side2().empty() || f.type() != FeatureType::Fillet))
                return docError("DOC_SCHEMA", "/elements/" + std::to_string(ei) + "/features/" + std::to_string(fi))
                    .with("name", std::string(e->side1().empty() ? "side1" : "side2")).with("detail", std::string("side1 and side2 together, only in a fillet")).with("allowed", std::vector<std::string>{"side1", "side2"});
            if (const auto* e = f.edgeFeature(); e && !e->mode().empty() && e->size2().empty())
                return docError("DOC_SCHEMA", "/elements/" + std::to_string(ei) + "/features/" + std::to_string(fi))
                    .with("name", std::string(e->mode() == "distanceAngle" ? "angle" : "distance2")).with("detail", "required for mode " + e->mode());
            if (f.type() == FeatureType::Sweep) {
                const Json& def = f.pattern()->def();
                const std::string fp = "/elements/" + std::to_string(ei) + "/features/" + std::to_string(fi);
                if (isHelicalSweep(f)) {
                    for (const char* key : {"axis", "pitch"})
                        if (!def.contains(key)) return docError("DOC_SCHEMA", fp).with("name", std::string(key)).with("detail", std::string("required for a helical path"));
                    if (def.contains("turns") == def.contains("height")) return docError("DOC_SCHEMA", fp).with("name", std::string("turns")).with("detail", std::string("exactly one of turns, height")).with("allowed", std::vector<std::string>{"turns", "height"});
                    for (const char* key : {"twist", "orientation", "guides"})
                        if (def.contains(key)) return docError("DOC_SCHEMA", fp).with("name", std::string(key)).with("detail", std::string("not allowed with a helical path"));
                } else {
                    for (const char* key : {"axis", "pitch", "turns", "height", "hand", "startAngle", "spring"})
                        if (def.contains(key)) return docError("DOC_SCHEMA", fp).with("name", std::string(key)).with("detail", std::string("only with a helical path"));
                }
            }
            if (f.type() == FeatureType::SheetMetal && f.pattern()->def().contains("recognize") && f.pattern()->def().contains("blank"))
                return docError("DOC_SCHEMA", "/elements/" + std::to_string(ei) + "/features/" + std::to_string(fi)).with("name", std::string("blank")).with("detail", std::string("not allowed with recognize"));
            if (f.type() == FeatureType::SheetMetal && !f.pattern()->def().contains("recognize"))
                for (const char* key : {"thickness", "radius"})
                    if (!f.pattern()->def().contains(key))
                        return docError("DOC_SCHEMA", "/elements/" + std::to_string(ei) + "/features/" + std::to_string(fi))
                            .with("name", std::string(key)).with("detail", std::string("required without recognize"));
            if (f.type() != FeatureType::Thread) continue;
            const Json& def = f.pattern()->def();
            const std::string fp = "/elements/" + std::to_string(ei) + "/features/" + std::to_string(fi);
            if (def.contains("designation") == def.contains("diameter"))
                return docError("DOC_SCHEMA", fp).with("name", std::string("designation")).with("detail", std::string("exactly one of designation, diameter")).with("allowed", std::vector<std::string>{"designation", "diameter"});
            if (def.contains("pitch") && !def.contains("diameter")) return docError("DOC_SCHEMA", fp).with("name", std::string("pitch")).with("detail", std::string("only with diameter")).with("allowed", std::vector<std::string>{"diameter"});
            if (def.contains("height") && !def.contains("pitch")) return docError("DOC_SCHEMA", fp).with("name", std::string("height")).with("detail", std::string("only with pitch")).with("allowed", std::vector<std::string>{"pitch"});
            if (def.contains("system") && (!def.contains("diameter") || def.contains("pitch")))
                return docError("DOC_SCHEMA", fp).with("name", std::string("system")).with("detail", std::string("only with diameter, without pitch")).with("allowed", std::vector<std::string>{"diameter"});
            if (def.contains("taper") && !def.contains("designation")) return docError("DOC_SCHEMA", fp).with("name", std::string("taper")).with("detail", std::string("only with designation")).with("allowed", std::vector<std::string>{"designation"});
        }
    return okStatus();
}

Status checkAnnotations(const Document& d, size_t e0, size_t e1) {
    for (size_t ei = e0; ei < e1; ++ei) {
        for (size_t ai = 0; ai < d.elements()[ei].annotations().size(); ++ai)
            if (auto s = checkAnnotation(d.elements()[ei].annotations()[ai], "/elements/" + std::to_string(ei) + "/annotations/" + std::to_string(ai)); !s)
                return s;
        if (const auto& r = d.elements()[ei].restRoughness())
            if (const std::string bad = restRoughnessViolation(*r); !bad.empty())
                return docError("DOC_SCHEMA", "/elements/" + std::to_string(ei) + "/restRoughness").with("name", bad).with("detail", std::string("inconsistent with the other fields"));
        if (const auto& g = d.elements()[ei].generalTolerances())
            if (const std::string bad = generalTolerancesViolation(*g); !bad.empty())
                return docError("DOC_SCHEMA", "/elements/" + std::to_string(ei) + "/generalTolerances").with("name", bad).with("detail", std::string("inconsistent with the other fields"));
    }
    return okStatus();
}

Status checkWelds(const Document& d, size_t e0, size_t e1) {
    for (size_t ei = e0; ei < e1; ++ei)
        for (size_t wi = 0; wi < d.elements()[ei].welds().size(); ++wi)
            if (auto bad = pmi::weldViolation(d.elements()[ei].welds()[wi])) {
                Error e = docError("DOC_SCHEMA", "/elements/" + std::to_string(ei) + "/welds/" + std::to_string(wi));
                e.with("name", bad->name).with("detail", bad->detail);
                if (!bad->allowed.empty()) e.with("allowed", bad->allowed);
                return e;
            }
    return okStatus();
}

Status checkFrozenContext(const Document& d, size_t e0, size_t e1) {
    for (size_t ei = e0; ei < e1; ++ei)
        if (const auto& c = d.elements()[ei].context(); c && c->frozen())
            for (size_t fi = 0; fi < c->frozen()->size(); ++fi)
                if ((*c->frozen())[fi].element.contains("context"))
                    return docError("DOC_SCHEMA", "/elements/" + std::to_string(ei) + "/context/frozen/" + std::to_string(fi) + "/element/context")
                        .with("name", std::string("context")).with("detail", std::string("a frozen part has no context of its own"));
    return okStatus();
}

Status checkAssemblyFeatures(const Document& d, size_t e0, size_t e1) {
    for (size_t ei = e0; ei < e1; ++ei)
        for (size_t fi = 0; fi < d.elements()[ei].features().size(); ++fi) {
            const Feature& f = *d.elements()[ei].features()[fi];
            const std::string fp = "/elements/" + std::to_string(ei) + "/features/" + std::to_string(fi);
            if (const auto* g = f.refGeom()) {
                const std::string m = g->def().value("mode", std::string());
                if (f.type() == FeatureType::Csys && m == "refs" && g->def().contains("y") == g->def().contains("xy"))
                    return docError("DOC_SCHEMA", fp).with("name", std::string("y")).with("detail", std::string("exactly one of y, xy")).with("allowed", std::vector<std::string>{"y", "xy"});
                if (f.type() == FeatureType::Plane && m == "normalToCurve" && g->def().contains("at") == g->def().contains("point"))
                    return docError("DOC_SCHEMA", fp).with("name", std::string("at")).with("detail", std::string("exactly one of at, point")).with("allowed", std::vector<std::string>{"at", "point"});
                if (f.type() == FeatureType::Point && m == "onCurve" && g->def().contains("at") == g->def().contains("distance"))
                    return docError("DOC_SCHEMA", fp).with("name", std::string("at")).with("detail", std::string("exactly one of at, distance")).with("allowed", std::vector<std::string>{"at", "distance"});
                if (f.type() == FeatureType::ParamSurface && m == "formula" && g->def().value("paramU", std::string()) == g->def().value("paramV", std::string()))
                    return docError("DOC_SCHEMA", fp + "/paramV").with("name", std::string("paramV")).with("detail", std::string("must differ from paramU"));
                if (m == "table" && g->def().contains("table") && g->def()["table"].is_object()) {
                    const Json& t = g->def()["table"];
                    if (f.type() == FeatureType::ParamCurve && t.contains("params") && t.contains("points") &&
                        t["params"].size() != t["points"].size())
                        return docError("DOC_SCHEMA", fp + "/table/params").with("name", std::string("params")).with("detail", std::string("one parameter per point"));
                    if (f.type() == FeatureType::ParamSurface && t.contains("rows") && t["rows"].is_array())
                        for (size_t r = 1; r < t["rows"].size(); ++r)
                            if (t["rows"][r].size() != t["rows"][0].size())
                                return docError("DOC_SCHEMA", fp + "/table/rows/" + std::to_string(r)).with("name", std::string("rows")).with("detail", std::string("rows of equal length"));
                }
            }
            const bool targets = (f.extrude() && !f.extrude()->targets().empty()) || (f.revolve() && !f.revolve()->targets().empty()) ||
                                 (f.type() == FeatureType::Hole && f.pattern() && f.pattern()->def().contains("targets"));
            if (!d.elements()[ei].isAssembly()) {
                if (targets) return docError("DOC_SCHEMA", fp).with("name", std::string("targets")).with("detail", std::string("only in an assembly"));
                if (f.type() == FeatureType::Hole && f.pattern() && f.pattern()->def().contains("cut"))
                    return docError("DOC_SCHEMA", fp).with("name", std::string("cut")).with("detail", std::string("only in an assembly"));
                if (f.type() == FeatureType::PulleyGroove && f.pattern()) {
                    const Json& g = f.pattern()->def();
                    const std::string kind = g.value("kind", std::string());
                    if ((kind == "vBelt" || kind == "variable") && !g.contains("section") && !g.contains("profile"))
                        return docError("DOC_SCHEMA", fp).with("name", std::string("section")).with("detail", std::string("a section or a profile"));
                    if ((kind == "polyV" || kind == "timing") && !g.contains("profile"))
                        return docError("DOC_SCHEMA", fp).with("name", std::string("profile")).with("detail", std::string("an explicit profile"));
                }
                if (f.type() == FeatureType::Connection || f.type() == FeatureType::Frame || f.type() == FeatureType::TabSlot || f.type() == FeatureType::Drive ||
                    f.type() == FeatureType::MoldPocket || f.type() == FeatureType::MoldCooling)
                    return docError("DOC_SCHEMA", fp + "/type").with("name", std::string("type")).with("detail", std::string("only in an assembly"));
                if (f.type() == FeatureType::ConnectionCut && f.pattern())
                    if (auto st = checkConnectionCut(f.pattern()->def(), fp); !st) return st;
                continue;
            }
            const auto t = f.type();
            if (t != FeatureType::Plane && t != FeatureType::Axis && t != FeatureType::Csys && t != FeatureType::Point && t != FeatureType::Sketch && t != FeatureType::Sketch3d && t != FeatureType::Extrude &&
                t != FeatureType::Hole && t != FeatureType::Connection && t != FeatureType::Frame && t != FeatureType::Revolve &&
                t != FeatureType::Pattern && t != FeatureType::TabSlot && t != FeatureType::Drive && t != FeatureType::MoldPocket &&
                t != FeatureType::MoldCooling)
                return docError("DOC_SCHEMA", fp + "/type").with("name", std::string("type")).with("detail", std::string("not allowed in an assembly")).with("allowed", std::vector<std::string>{"plane", "axis", "csys", "point", "sketch", "sketch3d", "extrude", "hole", "connection", "frame", "revolve", "pattern", "tabSlot", "drive", "moldPocket", "moldCooling"});
            if (t == FeatureType::TabSlot && f.pattern())
                if (f.pattern()->def()["parts"][0] == f.pattern()->def()["parts"][1]) return docError("DOC_SCHEMA", fp + "/parts").with("name", std::string("parts")).with("detail", std::string("two different paths"));
            if (f.extrude() && f.extrude()->operation() != "cut") return docError("DOC_SCHEMA", fp + "/operation").with("name", std::string("operation")).with("detail", std::string("only cut in an assembly")).with("allowed", std::vector<std::string>{"cut"});
            if (f.revolve() && f.revolve()->operation() != "cut")
                return docError("DOC_SCHEMA", fp + "/operation").with("name", std::string("operation")).with("detail", std::string("only cut in an assembly")).with("allowed", std::vector<std::string>{"cut"});
        }
    return okStatus();
}

Status checkInstanceRotation(const Document& d, size_t e0, size_t e1) {
    for (size_t ei = e0; ei < e1; ++ei)
        for (size_t ii = 0; ii < d.elements()[ei].instances().size(); ++ii) {
            const auto& q = d.elements()[ei].instances()[ii].rotation();
            const double n = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
            if (!(n >= 1 - 1e-6 && n <= 1 + 1e-6))
                return docError("DOC_SCHEMA", "/elements/" + std::to_string(ei) + "/instances/" + std::to_string(ii) + "/rotation")
                    .with("name", std::string("rotation")).with("detail", std::string("not a unit quaternion"));
        }
    return okStatus();
}

Status checkDanglingRefs(const Document& d, size_t e0, size_t e1, bool all, const RefIndex& index) {
    for (size_t ti = 0; all && ti < d.variantTables().size(); ++ti)
        for (size_t k = 0; k < d.variantTables()[ti].columns.size(); ++k)
            if (!d.variable(d.variantTables()[ti].columns[k]))
                return docError("DOC_DANGLING_REF", "/variantTables/" + std::to_string(ti) + "/columns/" + std::to_string(k))
                    .with("id", d.variantTables()[ti].columns[k]);
    for (size_t ei = e0; ei < e1; ++ei) {
        const Element& el = d.elements()[ei];
        for (size_t fi = 0; fi < el.features().size(); ++fi) {
            const Feature& f = *el.features()[fi];
            const std::string fp = fPath(ei, fi);
            auto checkFeatureRef = [&](const std::string& id, const std::string& path) -> Status {
                const auto* at = index.feature(id);
                if (!at) return okStatus();
                if (at->first != ei || at->second >= fi) return docError("DOC_DANGLING_REF", path).with("id", id);
                return okStatus();
            };
            if (const auto* s = f.sketchData()) {
                for (size_t k = 0; k < s->entities.size(); ++k)
                    for (const auto& [field, ref] : entityRefs(s->entities[k]))
                        if (!index.entity(ref))
                            return docError("DOC_DANGLING_REF", fp + "/entities/" + std::to_string(k) + "/" + field).with("id", ref);
                for (size_t k = 0; k < s->constraints.size(); ++k)
                    for (size_t r = 0; r < s->constraints[k].refs.size(); ++r) {
                        const std::string& ref = s->constraints[k].refs[r];
                        if (ref != "origin" && !index.entity(ref))
                            return docError("DOC_DANGLING_REF",
                                            fp + "/constraints/" + std::to_string(k) + "/refs/" + std::to_string(r))
                                .with("id", ref);
                    }
                for (size_t k = 0; k < s->groups.size(); ++k) {
                    const sketch::Group& g = s->groups[k];
                    const std::string gp = fp + "/groups/" + std::to_string(k);
                    for (size_t r = 0; r < g.sources.size(); ++r)
                        if (!index.entity(g.sources[r]))
                            return docError("DOC_DANGLING_REF", gp + "/sources/" + std::to_string(r)).with("id", g.sources[r]);
                    if (auto it = g.params.find("center"); it != g.params.end() && it->second.text != "origin" &&
                                                           !index.entity(it->second.text))
                        return docError("DOC_DANGLING_REF", gp + "/params/center").with("id", it->second.text);
                    if (auto it = g.params.find("line"); it != g.params.end() && !index.entity(it->second.text))
                        return docError("DOC_DANGLING_REF", gp + "/params/line").with("id", it->second.text);
                    for (size_t r = 0; r < g.members.size(); ++r)
                        if (!index.entity(g.members[r].id) && !index.constraint(g.members[r].id))
                            return docError("DOC_DANGLING_REF", gp + "/members/" + std::to_string(r) + "/id").with("id", g.members[r].id);
                }
                for (size_t r = 0; r < s->weakAnchors.size(); ++r)
                    if (!index.entity(s->weakAnchors[r]))
                        return docError("DOC_DANGLING_REF", fp + "/weakAnchors/" + std::to_string(r)).with("id", s->weakAnchors[r]);
                for (size_t r = 0; r < s->weakChains.size(); ++r)
                    if (!index.entity(s->weakChains[r]))
                        return docError("DOC_DANGLING_REF", fp + "/weakChains/" + std::to_string(r)).with("id", s->weakChains[r]);
            } else if (const auto* x = f.extrude()) {
                if (auto st = checkFeatureRef(x->sketch(), fp + "/sketch"); !st) return st;
                std::vector<FeatureRefInDef> upRefs;
                for (size_t r = 0; r < x->upTo().size(); ++r) targetRefFeatureRefs(x->upTo()[r], "/end/to/" + std::to_string(r), upRefs);
                for (size_t r = 0; r < x->end2UpTo().size(); ++r) targetRefFeatureRefs(x->end2UpTo()[r], "/end2/to/" + std::to_string(r), upRefs);
                for (const auto& r : upRefs)
                    if (auto st = checkFeatureRef(r.id, fp + r.path); !st) return st;
                if (x->startFrom().is_object() && x->startFrom().contains("feature") && x->startFrom()["feature"].is_string())
                    if (auto st = checkFeatureRef(x->startFrom()["feature"].get<std::string>(), fp + "/start/from/feature"); !st) return st;
            } else if (const auto* rv = f.revolve()) {
                if (auto st = checkFeatureRef(rv->sketch(), fp + "/sketch"); !st) return st;
                if (!rv->axisFeature().empty())
                    if (auto st = checkFeatureRef(rv->axisFeature(), fp + "/axis/feature"); !st) return st;
                std::vector<FeatureRefInDef> refs;
                axisRefFeatureRefs(rv->axisRef(), "/axis", refs);
                csysFeatureRefs(rv->axisRef(), "/axis", refs);
                for (const auto& r : refs)
                    if (auto st = checkFeatureRef(r.id, fp + r.path); !st) return st;
            } else if (const auto* g = f.refGeom()) {
                for (const auto& r : refGeomFeatureRefs(g->def()))
                    if (auto st = checkFeatureRef(r.id, fp + r.path); !st) return st;
            } else if (const auto* pt = f.pattern()) {
                for (const auto& r : patternFeatureRefs(pt->def()))
                    if (auto st = checkFeatureRef(r.id, fp + r.path); !st) return st;
                if (f.type() == FeatureType::Frame)
                    for (const auto& r : frameFeatureRefs(pt->def()))
                        if (auto st = checkFeatureRef(r.id, fp + r.path); !st) return st;
            }
            if (const auto* s = f.sketchData(); s && s->plane.onFeature())
                if (auto st = checkFeatureRef(s->plane.feature, fp + "/plane/feature"); !st) return st;
            if (const auto* s = f.sketchData(); s && s->plane.onCsys())
                if (auto st = checkFeatureRef(s->plane.csys, fp + "/plane/csys"); !st) return st;
            if (const auto* s = f.sketchData())
                for (size_t k = 0; k < s->entities.size(); ++k)
                    if (const auto& fm = s->entities[k].formula; fm && !fm->curve.empty())
                        if (auto st = checkFeatureRef(fm->curve, fp + "/entities/" + std::to_string(k) + "/formula/curve"); !st) return st;
        }
    }
    return okStatus();
}

Status checkRefKinds(const Document& d, size_t e0, size_t e1, bool all, const RefIndex& index) {
    if (all) {
        std::set<std::string> used;
        for (size_t ti = 0; ti < d.variantTables().size(); ++ti)
            for (size_t k = 0; k < d.variantTables()[ti].columns.size(); ++k)
                if (!used.insert(d.variantTables()[ti].columns[k]).second)
                    return docError("DOC_BAD_REF_KIND", "/variantTables/" + std::to_string(ti) + "/columns/" + std::to_string(k))
                        .with("id", d.variantTables()[ti].columns[k])
                        .with("expected", std::string("distinct"));
    }
    for (size_t ei = e0; ei < e1; ++ei) {
        const Element& el = d.elements()[ei];
        for (size_t fi = 0; fi < el.features().size(); ++fi) {
            const Feature& f = *el.features()[fi];
            const std::string fp = fPath(ei, fi);
            auto bad = [](const std::string& path, const std::string& id, const char* expected) {
                return Status(docError("DOC_BAD_REF_KIND", path).with("id", id).with("expected", std::string(expected)));
            };
            if (const auto* s = f.sketchData()) {
                if (s->plane.onFeature()) {
                    const auto* at = index.feature(s->plane.feature);
                    if (at && index.featureAt(*at).type() != FeatureType::Plane)
                        return bad(fp + "/plane/feature", s->plane.feature, "plane");
                }
                if (s->plane.onCsys()) {
                    const auto* at = index.feature(s->plane.csys);
                    if (at && index.featureAt(*at).type() != FeatureType::Csys)
                        return bad(fp + "/plane/csys", s->plane.csys, "csys");
                }
                for (size_t k = 0; k < s->entities.size(); ++k) {
                    if (const auto& fm = s->entities[k].formula; fm && !fm->curve.empty()) {
                        const auto* at = index.feature(fm->curve);
                        if (at && index.featureAt(*at).type() != FeatureType::ParamCurve)
                            return bad(fp + "/entities/" + std::to_string(k) + "/formula/curve", fm->curve, "paramCurve");
                    }
                    const auto refs = entityRefs(s->entities[k]);
                    std::set<std::string> seen;
                    for (const auto& [field, ref] : refs) {
                        const std::string path = fp + "/entities/" + std::to_string(k) + "/" + field;
                        const EntityLoc& loc = *index.entity(ref);
                        if (loc.element != ei || loc.feature != fi) return bad(path, ref, "sameSketch");
                        if (loc.entity->type != sketch::EntityType::Point) return bad(path, ref, "point");
                        if (!seen.insert(ref).second) return bad(path, ref, "distinct");
                    }
                }
                for (size_t k = 0; k < s->constraints.size(); ++k) {
                    std::set<std::string> seen;
                    for (size_t r = 0; r < s->constraints[k].refs.size(); ++r) {
                        const std::string& ref = s->constraints[k].refs[r];
                        const std::string path = fp + "/constraints/" + std::to_string(k) + "/refs/" + std::to_string(r);
                        if (ref != "origin") {
                            const EntityLoc& loc = *index.entity(ref);
                            if (loc.element != ei || loc.feature != fi) return bad(path, ref, "sameSketch");
                        }
                        const bool axisIsSource = s->constraints[k].type == "translate" && r == 2 && ref == s->constraints[k].refs[0];
                        if (!seen.insert(ref).second && !axisIsSource) return bad(path, ref, "distinct");
                    }
                }
                if (auto st = checkGroupKinds(*s, fp, ei, fi, index); !st) return st;
            } else {
                auto typeOf = [&](const std::string& id) -> std::optional<FeatureType> {
                    const auto* at = index.feature(id);
                    if (!at) return std::nullopt;
                    return index.featureAt(*at).type();
                };
                if (const auto* g = f.refGeom())
                    for (const auto& r : refGeomFeatureRefs(g->def()))
                        if (auto t = typeOf(r.id); t && !kindMatches(*t, r.expected, true))
                            return bad(fp + r.path, r.id, r.expected == "target" ? "point" : r.expected == "curves" ? "sketch" : r.expected.c_str());
                if (const auto* pt = f.pattern())
                    for (const auto& r : patternFeatureRefs(pt->def())) {
                        const auto t = typeOf(r.id);
                        if (!t) continue;
                        const bool ok = r.expected == "tool"                ? isPatternSource(*t)
                                        : r.path.rfind("/end/to/", 0) == 0 ? kindMatches(*t, r.expected, true)
                                        : r.expected == "curves"           ? kindMatches(*t, r.expected, true)
                                                                            : featureTypeName(*t) == r.expected;
                        if (!ok) return bad(fp + r.path, r.id, r.expected == "curves" ? "sketch" : r.expected.c_str());
                    }
                if (const auto* rv = f.revolve(); rv && !rv->axisFeature().empty())
                    if (auto t = typeOf(rv->axisFeature()); t && *t != FeatureType::Axis) return bad(fp + "/axis/feature", rv->axisFeature(), "axis");
                if (const auto* rv = f.revolve()) {
                    std::vector<FeatureRefInDef> refs;
                    axisRefFeatureRefs(rv->axisRef(), "/axis", refs);
                    csysFeatureRefs(rv->axisRef(), "/axis", refs);
                    for (const auto& r : refs)
                        if (auto t = typeOf(r.id); t && !kindMatches(*t, r.expected, true)) return bad(fp + r.path, r.id, r.expected == "curves" ? "sketch" : r.expected.c_str());
                }
                if (const auto* x = f.extrude()) {
                    for (const auto* list : {&x->upTo(), &x->end2UpTo()}) {
                        std::vector<FeatureRefInDef> refs;
                        const std::string at = list == &x->upTo() ? "/end/to/" : "/end2/to/";
                        for (size_t r = 0; r < list->size(); ++r) targetRefFeatureRefs((*list)[r], at + std::to_string(r), refs);
                        for (const auto& r : refs)
                            if (auto t = typeOf(r.id); t && !kindMatches(*t, r.expected, list->size() == 1))
                                return bad(fp + r.path, r.id, r.expected == "target" ? "plane" : r.expected == "curves" ? "sketch" : r.expected.c_str());
                    }
                    if (x->startFrom().is_object() && x->startFrom().contains("feature") && x->startFrom()["feature"].is_string())
                        if (auto t = typeOf(x->startFrom()["feature"].get<std::string>()); t && *t != FeatureType::Plane)
                            return bad(fp + "/start/from/feature", x->startFrom()["feature"].get<std::string>(), "plane");
                }
                std::string sk;
                if (const auto* x = f.extrude()) sk = x->sketch();
                if (const auto* rv = f.revolve()) sk = rv->sketch();
                if (!sk.empty()) {
                    const auto* at = index.feature(sk);
                    if (at && index.featureAt(*at).type() != FeatureType::Sketch)
                        return bad(fp + "/sketch", sk, "sketch");
                }
                if (const auto* rv = f.revolve(); rv && !rv->axisSketchLine().empty()) {
                    if (const auto* line = index.entity(rv->axisSketchLine())) {
                        const std::string path = fp + "/axis/sketchLine";
                        if (line->entity->type != sketch::EntityType::Line && line->entity->type != sketch::EntityType::Projected)
                            return bad(path, rv->axisSketchLine(), "line");
                        const auto* sit = index.feature(rv->sketch());
                        if (sit && (line->element != sit->first || line->feature != sit->second))
                            return bad(path, rv->axisSketchLine(), "sameSketch");
                    }
                }
                if (f.type() == FeatureType::Sweep && f.pattern()) {
                    const Json& def = f.pattern()->def();
                    if (def.contains("axis") && def["axis"].is_object() && def["axis"].contains("sketchLine") && def["axis"]["sketchLine"].is_string() &&
                        def.contains("sketch") && def["sketch"].is_string()) {
                        const std::string id = def["axis"]["sketchLine"].get<std::string>();
                        const auto* line = index.entity(id);
                        const auto* sit = index.feature(def["sketch"].get<std::string>());
                        if (line && sit && (line->element != sit->first || line->feature != sit->second))
                            return bad(fp + "/axis/sketchLine", id, "sameSketch");
                    }
                }
            }
        }
    }
    return okStatus();
}

Status checkSketchEntities(const Document& d, size_t e0, size_t e1) {
    if (auto st = forEachSketchEntity(d, e0, e1, [&](const SketchEntityAt& at) -> Status {
            if (!sketch::isSplineType(at.value.type)) return okStatus();
            const std::string bad = spline::validate(sketch::splineCurve(at.value, {}));
            if (!bad.empty()) return docError("DOC_SCHEMA", fPath(at.element, at.feature) + "/entities/" + std::to_string(at.entity)).with("name", bad).with("detail", std::string("invalid spline structure"));
            if (const auto& fm = at.value.formula) {
                const bool byCurve = !fm->curve.empty();
                const bool ok = at.value.type == sketch::EntityType::BSpline && !at.value.periodic && at.value.weights.empty() &&
                                (byCurve || (!fm->from.empty() && !fm->to.empty() && !fm->x.empty() && !fm->y.empty() && !fm->param.empty()));
                if (!ok)
                    return docError("DOC_SCHEMA", fPath(at.element, at.feature) + "/entities/" + std::to_string(at.entity) + "/formula")
                        .with("name", std::string("formula")).with("detail", std::string("an open bspline without weights; by formulas — from, to, x, y, param"));
                if (const auto& m = fm->transform) {
                    const bool finite = std::all_of(m->begin(), m->end(), [](double v) { return std::isfinite(v); });
                    const bool rigid = finite && std::abs((*m)[0] * (*m)[0] + (*m)[2] * (*m)[2] - 1) <= 1e-9 &&
                                       std::abs((*m)[1] * (*m)[1] + (*m)[3] * (*m)[3] - 1) <= 1e-9 &&
                                       std::abs((*m)[0] * (*m)[1] + (*m)[2] * (*m)[3]) <= 1e-9;
                    if (!rigid)
                        return docError("DOC_SCHEMA", fPath(at.element, at.feature) + "/entities/" + std::to_string(at.entity) + "/formula/transform")
                            .with("name", std::string("transform")).with("detail", std::string("not a rigid motion of the plane"));
                }
            }
            return okStatus();
        });
        !st)
        return st;
    if (auto st = forEachSketchEntity(d, e0, e1, [&](const SketchEntityAt& at) -> Status {
            const sketch::Entity& e = at.value;
            if (e.type != sketch::EntityType::Text) return okStatus();
            const std::string ep = fPath(at.element, at.feature) + "/entities/" + std::to_string(at.entity);
            for (unsigned char ch : e.text)
                if (ch < 32 && ch != '\n') return docError("DOC_SCHEMA", ep + "/text").with("name", std::string("text")).with("detail", std::string("control characters not allowed"));
            if (const int i = invalidStyleSpan(e.styles, e.text); i >= 0)
                return docError("DOC_SCHEMA", ep + "/styles/" + std::to_string(i)).with("name", std::string("styles")).with("detail", std::string("fragment outside the text or without a style"));
            return okStatus();
        });
        !st)
        return st;
    return okStatus();
}

Status checkSheetContent(const Document& d, size_t e0, size_t e1) {
    for (size_t ei = e0; ei < e1; ++ei)
        for (size_t si = 0; si < d.elements()[ei].sheets().size(); ++si)
            for (size_t ti = 0; ti < d.elements()[ei].sheets()[si].texts().size(); ++ti) {
                const SheetText& t = d.elements()[ei].sheets()[si].texts()[ti];
                if (t.view().empty() == t.target().has_value())
                    return docError("DOC_SCHEMA", "/elements/" + std::to_string(ei) + "/sheets/" + std::to_string(si) + "/texts/" + std::to_string(ti))
                        .with("name", std::string(t.target() ? "view" : "target")).with("detail", std::string("view and target only together"));
                if (const int i = invalidStyleSpan(t.styles(), t.text()); i >= 0)
                    return docError("DOC_SCHEMA", "/elements/" + std::to_string(ei) + "/sheets/" + std::to_string(si) + "/texts/" +
                                                      std::to_string(ti) + "/styles/" + std::to_string(i))
                        .with("name", std::string("styles")).with("detail", std::string("fragment outside the text or without a style"));
            }

    for (size_t ei = e0; ei < e1; ++ei)
        for (size_t si = 0; si < d.elements()[ei].sheets().size(); ++si) {
            const Sheet& sh = d.elements()[ei].sheets()[si];
            for (size_t ti = 0; ti < sh.tables().size(); ++ti) {
                const SheetTable& t = sh.tables()[ti];
                const std::string tp = "/elements/" + std::to_string(ei) + "/sheets/" + std::to_string(si) + "/tables/" + std::to_string(ti);
                if (!t.view().empty() && sh.viewIndex(t.view()) < 0) return docError("DOC_SCHEMA", tp + "/view").with("name", std::string("view")).with("detail", std::string("no such view on the sheet"));
                if (!t.bends().empty() && sh.viewIndex(t.bends()) < 0) return docError("DOC_SCHEMA", tp + "/bends").with("name", std::string("bends")).with("detail", std::string("no such view on the sheet"));
                if (!t.cutList().empty() && !t.bends().empty())
                    return docError("DOC_SCHEMA", tp + "/cutList").with("name", std::string("cutList")).with("detail", std::string("not with bends"));
                if (!t.weldList().empty() && (!t.bends().empty() || !t.cutList().empty()))
                    return docError("DOC_SCHEMA", tp + "/weldList").with("name", std::string("weldList")).with("detail", std::string("not with bends or cutList"));
                if (!t.holes().empty() && sh.viewIndex(t.holes()) < 0) return docError("DOC_SCHEMA", tp + "/holes").with("name", std::string("holes")).with("detail", std::string("no such view on the sheet"));
                if (!t.holes().empty() && (!t.bends().empty() || !t.cutList().empty() || !t.weldList().empty()))
                    return docError("DOC_SCHEMA", tp + "/holes").with("name", std::string("holes")).with("detail", std::string("not with bends, cutList or weldList"));
                if (!t.holeOrigin().empty() && t.holes().empty())
                    return docError("DOC_SCHEMA", tp + "/holeOrigin").with("name", std::string("holeOrigin")).with("detail", std::string("only with holes"));
                if (t.computed() && !t.cells().empty()) return docError("DOC_SCHEMA", tp + "/cells").with("name", std::string("cells")).with("detail", std::string("not allowed in a computed table"));
                const int nr = int(t.rows().size()), nc = int(t.columns().size());
                std::vector<char> taken(size_t(std::max(nr, 0) * std::max(nc, 0)), 0);
                for (size_t ci = 0; ci < t.cells().size(); ++ci) {
                    const SheetTableCell& c = t.cells()[ci];
                    const std::string cp = tp + "/cells/" + std::to_string(ci);
                    auto bad = [&](const char* name, const char* detail) {
                        return docError("DOC_SCHEMA", cp + "/" + name).with("name", std::string(name)).with("detail", std::string(detail));
                    };
                    if (c.row < 0 || c.row >= nr) return bad("row", "outside the table");
                    if (c.col < 0 || c.col >= nc) return bad("col", "outside the table");
                    if (c.rowSpan < 1 || c.row + c.rowSpan > nr) return bad("rowSpan", "outside the table");
                    if (c.colSpan < 1 || c.col + c.colSpan > nc) return bad("colSpan", "outside the table");
                    for (int r = c.row; r < c.row + c.rowSpan; ++r)
                        for (int k = c.col; k < c.col + c.colSpan; ++k)
                            if (taken[size_t(r * nc + k)]++) return docError("DOC_SCHEMA", cp).with("name", std::string("cells")).with("detail", std::string("cells overlap"));
                    for (unsigned char ch : c.text)
                        if (ch < 32 && ch != '\n') return bad("text", "control characters not allowed");
                    if (const int i = invalidStyleSpan(c.styles, c.text); i >= 0)
                        return docError("DOC_SCHEMA", cp + "/styles/" + std::to_string(i)).with("name", std::string("styles")).with("detail", std::string("fragment outside the text or without a style"));
                }
            }
        }

    for (size_t ei = e0; ei < e1; ++ei)
        for (size_t si = 0; si < d.elements()[ei].sheets().size(); ++si)
            for (size_t ci = 0; ci < d.elements()[ei].sheets()[si].constructions().size(); ++ci) {
                const SheetConstruction& c = d.elements()[ei].sheets()[si].constructions()[ci];
                const std::string cp = "/elements/" + std::to_string(ei) + "/sheets/" + std::to_string(si) + "/constructions/" + std::to_string(ci);
                const size_t n = c.points.size();
                const bool count = c.kind == "line" || c.kind == "axis" ? n == 2
                                   : c.kind == "circle"                 ? (n == 1) == c.radius.has_value() && (n == 1 || n == 2)
                                   : c.kind == "arc"                    ? n == 3
                                                                        : n >= 3;
                if (!count) return docError("DOC_SCHEMA", cp + "/points").with("name", std::string("points")).with("detail", "wrong number of points for kind " + c.kind);
                if (c.radius && c.kind != "circle") return docError("DOC_SCHEMA", cp + "/radius").with("name", std::string("radius")).with("detail", std::string("only of a circle by one point"));
                for (size_t pi = 0; pi < n; ++pi) {
                    const auto& pt = c.points[pi];
                    const bool line = pt.bind == "edge" || pt.bind == "silhouette" || pt.bind == "cut" || pt.bind == "axis" ||
                                      pt.bind == "construction";
                    const bool relation = pt.bind == "parallel" || pt.bind == "perpendicular" || pt.bind == "tangent";
                    if ((pt.bind == "construction" || relation) && pt.name == c.id)
                        return docError("DOC_SCHEMA", cp + "/points/" + std::to_string(pi) + "/bind").with("name", pt.bind).with("detail", std::string("bound to itself"));
                    if (relation && !(pi == 1 && (c.kind == "line" || c.kind == "axis" || (pt.bind == "tangent" && c.kind == "circle" && n == 2))))
                        return docError("DOC_SCHEMA", cp + "/points/" + std::to_string(pi) + "/bind").with("name", pt.bind).with("detail", std::string("only the second point of a line or an axis"));
                    if (pt.at && (!line || !(*pt.at >= 0 && *pt.at <= 1)))
                        return docError("DOC_SCHEMA", cp + "/points/" + std::to_string(pi) + "/bind/at").with("name", std::string("at")).with("detail", std::string("only with an edge binding, in [0, 1]"));
                }
            }
    return okStatus();
}

Status checkSharedPoints(const Document& d, size_t e0, size_t e1) {
    for (size_t ei = e0; ei < e1; ++ei)
        for (size_t fi = 0; fi < d.elements()[ei].features().size(); ++fi) {
            const auto* s = d.elements()[ei].features()[fi]->sketchData();
            if (!s) continue;
            std::map<std::string, std::vector<std::string>> users;
            for (size_t k = 0; k < s->entities.size(); ++k)
                for (const auto& [field, ref] : entityRefs(s->entities[k])) {
                    auto& u = users[ref];
                    u.push_back(s->entities[k].id);
                    if (u.size() == 2) {
                        std::vector<std::string> all;
                        for (const auto& e : s->entities)
                            for (const auto& [f2, r2] : entityRefs(e))
                                if (r2 == ref) all.push_back(e.id);
                        return docError("DOC_SHARED_POINT",
                                        fPath(ei, fi) + "/entities/" + std::to_string(k) + "/" + field)
                            .with("id", ref)
                            .with("ids", all);
                    }
                }
        }
    return okStatus();
}

Status checkBranches(const Document& d, size_t e0, size_t e1, const RefIndex& index) {
    for (size_t ei = e0; ei < e1; ++ei)
        for (size_t fi = 0; fi < d.elements()[ei].features().size(); ++fi) {
            const auto* s = d.elements()[ei].features()[fi]->sketchData();
            if (!s) continue;
            for (size_t k = 0; k < s->constraints.size(); ++k) {
                const sketch::Constraint& c = s->constraints[k];
                const std::string path = fPath(ei, fi) + "/constraints/" + std::to_string(k);
                auto kindOf = [&](size_t i) -> std::optional<sketch::EntityType> {
                    if (i >= c.refs.size() || c.refs[i] == "origin") return sketch::EntityType::Point;
                    const auto* e = index.entity(c.refs[i]);
                    if (!e) return std::nullopt;
                    return e->entity->type;
                };
                auto branchError = [&]() { return Status(docError("DOC_SCHEMA", path).with("name", std::string("branch")).with("detail", std::string("branch does not fit the references"))); };
                if (c.type == "distance" && c.refs.size() == 2) {
                    const auto k0 = kindOf(0), k1 = kindOf(1);
                    auto curve = [](std::optional<sketch::EntityType> k) {
                        return k == sketch::EntityType::Circle || k == sketch::EntityType::Arc;
                    };
                    auto ell = [](std::optional<sketch::EntityType> k) {
                        return k == sketch::EntityType::Ellipse || k == sketch::EntityType::EllipseArc;
                    };
                    auto spl = [](std::optional<sketch::EntityType> k) { return k && sketch::isSplineType(*k); };
                    const bool inside = c.arc && (*c.arc == "inside" || *c.arc == "insideFar");
                    const bool needSide = k1 == sketch::EntityType::Line || (curve(k1) && !curve(k0)) ||
                                          (inside && curve(k0) && (curve(k1) || ell(k1))) ||
                                          ((ell(k1) || spl(k1)) && k0 == sketch::EntityType::Line);
                    if (k1 && k1 != sketch::EntityType::Projected && k0 && k0 != sketch::EntityType::Projected) {
                        if (inside && !(curve(k0) && (curve(k1) || ell(k1)))) return Status(docError("DOC_SCHEMA", path).with("name", std::string("arc")).with("detail", std::string("does not fit the references")));
                        if (needSide && (!c.branch || c.branch->kind != sketch::Branch::Kind::Side)) return branchError();
                        if (!needSide && c.branch) return branchError();
                        if ((curve(k1) || ell(k1) || spl(k1)) != c.arc.has_value())
                            return Status(docError("DOC_SCHEMA", path).with("name", std::string("arc")).with("detail", std::string("does not fit the references")));
                        if (c.diametral && !(k0 == sketch::EntityType::Point && (k1 == sketch::EntityType::Line || k1 == sketch::EntityType::Point)))
                            return Status(docError("DOC_SCHEMA", path).with("name", std::string("diametral")).with("detail", std::string("only point–segment or point–point")));
                    }
                }
                auto splineRef = [&](size_t i) {
                    const auto k = kindOf(i);
                    return k && sketch::isSplineType(*k);
                };
                if (c.type == "tangent" && ((c.refs.size() == 2 && splineRef(1)) || c.refs.size() == 3)) {
                    if (c.branch) return branchError();
                } else if (c.type == "tangent" && !c.refs.empty()) {
                    const auto k0 = kindOf(0);
                    if (!c.branch) return branchError();
                    if (k0 == sketch::EntityType::Line && c.branch->kind != sketch::Branch::Kind::Side) return branchError();
                    if (k0 && k0 != sketch::EntityType::Line && k0 != sketch::EntityType::Projected &&
                        c.branch->kind != sketch::Branch::Kind::Contact)
                        return branchError();
                }
            }
        }
    return okStatus();
}

Status checkDuplicateNames(const Document& d, bool all) {
    if (all) {
        std::set<std::string> names;
        for (size_t i = 0; i < d.variables().size(); ++i)
            if (!names.insert(d.variables()[i].name).second)
                return docError("DOC_DUPLICATE_NAME", "/variables/" + std::to_string(i) + "/name")
                    .with("name", d.variables()[i].name);
        for (size_t ti = 0; ti < d.variantTables().size(); ++ti) {
            std::set<std::string> rows;
            for (size_t r = 0; r < d.variantTables()[ti].variants.size(); ++r)
                if (!rows.insert(d.variantTables()[ti].variants[r].name).second)
                    return docError("DOC_DUPLICATE_NAME", "/variantTables/" + std::to_string(ti) + "/variants/" + std::to_string(r) + "/name")
                        .with("name", d.variantTables()[ti].variants[r].name);
        }
    }
    return okStatus();
}

Status checkRollback(const Document& d, size_t e0, size_t e1) {
    for (size_t ei = e0; ei < e1; ++ei) {
        const Element& el = d.elements()[ei];
        if (el.rollback().kind == Rollback::Kind::After && el.indexOf(el.rollback().feature) < 0)
            return docError("DOC_BAD_ROLLBACK", elPath(ei) + "/rollback").with("id", el.rollback().feature);
    }
    return okStatus();
}

Status semanticCheck(const Document& d, size_t e0, size_t e1) {
    const bool all = e0 == 0 && e1 == d.elements().size();
    if (auto st = checkElementGroupsAndFolders(d, e0, e1); !st) return st;
    const RefIndex index(d, e0, e1);
    if (auto st = checkVariablesAndTables(d, e0, e1, all); !st) return st;
    if (auto st = checkAppearances(d, e0, e1, all); !st) return st;
    if (auto st = checkExplodedViews(d, e0, e1); !st) return st;
    if (auto st = checkLibraryCopies(d, e0, e1, all); !st) return st;
    if (auto st = checkFreeForms(d, e0, e1); !st) return st;
    if (auto st = checkFrames(d, e0, e1); !st) return st;
    if (auto st = checkSolutionCopies(d, e0, e1, all); !st) return st;
    if (auto st = checkIdsAndCounters(d, e0, all); !st) return st;
    if (auto st = checkStudies(d, e0, e1); !st) return st;
    if (auto st = checkDrawings(d, e0, e1); !st) return st;
    if (auto st = checkBodyImport(d, e0, e1); !st) return st;
    if (auto st = checkMachining(d, e0, e1); !st) return st;
    if (auto st = checkMates(d, e0, e1); !st) return st;
    if (auto st = checkFeatureFields(d, e0, e1); !st) return st;
    if (auto st = checkAnnotations(d, e0, e1); !st) return st;
    if (auto st = checkWelds(d, e0, e1); !st) return st;
    if (auto st = checkFrozenContext(d, e0, e1); !st) return st;
    if (auto st = checkAssemblyFeatures(d, e0, e1); !st) return st;
    if (auto st = checkInstanceRotation(d, e0, e1); !st) return st;
    if (auto st = checkDanglingRefs(d, e0, e1, all, index); !st) return st;
    if (auto st = checkRefKinds(d, e0, e1, all, index); !st) return st;
    if (auto st = checkSketchEntities(d, e0, e1); !st) return st;
    if (auto st = checkSheetContent(d, e0, e1); !st) return st;
    if (auto st = checkSharedPoints(d, e0, e1); !st) return st;
    if (auto st = checkBranches(d, e0, e1, index); !st) return st;
    if (auto st = checkDuplicateNames(d, all); !st) return st;
    if (auto st = checkRollback(d, e0, e1); !st) return st;
    return okStatus();
}

}

Status semanticValidate(const Document& d) { return semanticCheck(d, 0, d.elements().size()); }

Status semanticValidateElement(const Document& d, size_t changed) {
    if (changed >= d.elements().size()) return semanticValidate(d);
    return semanticCheck(d, changed, changed + 1);
}

}

}
