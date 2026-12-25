// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_sheet/weld_state.h"

#include "api/model_lookup.h"
#include "doc/document_io.h"
#include "pmi/weld.h"
#include "regen/assembly_model.h"
#include "regen/names.h"
#include "regen/part_queries.h"
#include "regen/section_cuts.h"

#include <algorithm>
#include <cstdio>
#include <map>
#include <set>

namespace construe::api::sheet_detail {

namespace {

Error weldDefError(const std::string& name, const std::string& detail) {
    return Error("API_INVALID_DEFINITION").with("name", name).with("detail", detail).at("/" + name);
}

std::optional<std::pair<double, double>> intermittentOf(const Json& weld, const drawing::WeldValues& v) {
    if (!weld.contains("intermittent") || !v.length || !v.pitch) return std::nullopt;
    return std::make_pair(*v.length, *v.pitch);
}

drawing::WeldBody bodyOfWeld(const kernel::Kernel& k, const regen::PartState& s, const drawing::WeldPath& path, const Json& type,
                         const Json& weld, const drawing::WeldValues& values) {
    if (drawing::weldSingleSpots(weld)) return drawing::weldSpotBody(k, path.spots, values.diameter.value_or(0));
    if (pmi::weldSpotType(type)) {
        if (!values.pitch) return {};
        const bool stag = weld.contains("spacing") && weld["spacing"].value("pattern", std::string()) == "staggered";
        return drawing::weldSpotBody(k, drawing::weldLineSpots(path, *values.pitch, stag), values.diameter.value_or(0));
    }
    if (pmi::weldSeamType(type)) return drawing::weldSeamBody(k, path, values.diameter.value_or(0));
    const bool staggered = weld.contains("intermittent") && weld["intermittent"].value("pattern", std::string()) == "staggered";
    return drawing::weldBodyAll(k, s, path, type["joint"].get<std::string>(), type["sides"].get<int>(), values.leg,
                                values.reverseLeg, intermittentOf(weld, values), staggered, type.value("bevel", 0));
}

std::optional<std::string> instanceRefPath(const doc::Element& el, const std::string& ref, naming::EntityKind kind) {
    if (const auto fm = regen::parseFrameMemberRef(ref))
        if (const auto f = el.find(fm->frame); f && f->type() == doc::FeatureType::Frame) {
            const auto name = naming::parse(fm->leaf);
            if (!name || name->kind != kind) return std::nullopt;
            return fm->path;
        }
    naming::PathName pn = naming::splitPath(ref);
    if (const auto slash = ref.find('/'); slash != std::string::npos && el.patternIndex(ref.substr(0, slash)) >= 0) {
        const auto last = ref.rfind('/');
        if (last == slash) return std::nullopt;
        pn = {ref.substr(0, last), ref.substr(last + 1)};
    }
    if (pn.path.empty()) return std::nullopt;
    const std::string top = pn.path.substr(0, pn.path.find('/'));
    if (std::none_of(el.instances().begin(), el.instances().end(), [&](const doc::Instance& i) { return i.id() == top; }) &&
        el.patternIndex(top) < 0)
        return std::nullopt;
    const auto name = naming::parse(pn.leaf);
    if (!name || name->kind != kind) return std::nullopt;
    return pn.path;
}

regen::StatePtr framedState(const kernel::Kernel& k, const regen::StatePtr& v, const regen::AssemblyState& a) {
    std::shared_ptr<regen::PartState> st;
    for (const auto& e : a.instances) {
        if (e.frame.empty() || !e.state || e.suppressed || e.error) continue;
        if (!st) st = std::make_shared<regen::PartState>(*v);
        regen::appendInstanceState(k, *st, e.path, *e.state, e.world);
    }
    return st ? regen::StatePtr(st) : v;
}

std::string weldFaces(const regen::PartState& v, const Json& weld) {
    std::string out;
    auto put = [&](const Point3& p) {
        char buf[96];
        std::snprintf(buf, sizeof buf, "%.6f,%.6f,%.6f;", p.x(), p.y(), p.z());
        out += buf;
    };
    auto refs = [&](const char* key, naming::EntityKind kind, auto&& each) {
        if (!weld.contains(key) || !weld[key].is_array()) return;
        for (const auto& r : weld[key]) {
            const auto es = r.is_string() ? naming::resolvedIndices(r.get<std::string>(), kind, v.names, true) : std::vector<int>{};
            if (es.empty()) out += "lost;";
            for (int e : es) each(e);
            out += "|";
        }
    };
    refs("faces", naming::EntityKind::Face, [&](int e) {
        put(v.names.faces[size_t(e)].key);
        for (const auto& ed : v.names.edges)
            if (ed.f1 == e || ed.f2 == e) put(ed.key);
    });
    refs("edges", naming::EntityKind::Edge, [&](int e) { put(v.names.edges[size_t(e)].key); });
    if (weld.contains("edges"))
        for (const auto& f : v.names.faces) put(f.key);
    refs("points", naming::EntityKind::Vertex, [&](int e) { put(v.names.vertices[size_t(e)].key); });
    if (weld.contains("facePoints") && weld["facePoints"].is_array())
        for (const auto& item : weld["facePoints"]) {
            const std::string ref = item.is_object() ? item.value("face", std::string()) : std::string();
            const auto es = naming::resolvedIndices(ref, naming::EntityKind::Face, v.names, false);
            if (es.empty()) out += "lost;";
            for (int e : es) put(v.names.faces[size_t(e)].key);
            if (item.is_object() && item.contains("sketchPoint") && item["sketchPoint"].is_object()) {
                const std::string sketch = item["sketchPoint"].value("sketch", std::string()), entity = item["sketchPoint"].value("entity", std::string());
                const std::string part = ref.substr(0, ref.rfind('/') == std::string::npos ? 0 : ref.rfind('/'));
                for (const auto& ap : v.assemblyParts) {
                    if (ap.path != part || !ap.local) continue;
                    const auto it = ap.local->sketches.find(sketch);
                    if (it == ap.local->sketches.end()) continue;
                    const auto pt = it->second.result.state.points.find(entity);
                    if (pt != it->second.result.state.points.end()) put(ap.world.apply(it->second.frame.toWorld(pt->second)));
                }
            }
            out += "|";
        }
    return out;
}

bool weldHostHidden(const regen::AssemblyState& a, const Json& weld, const std::string& prefix) {
    const Json* first = firstWeldRef(weld);
    if (!first || !first->is_string()) return false;
    const std::string ref = (prefix.empty() ? std::string() : prefix + "/") + first->get<std::string>();
    const auto r = regen::parseAssemblyRef(a, ref);
    return r.entry && (r.entry->hidden || r.entry->suppressed);
}

std::vector<std::pair<Json, std::string>> withPatternCopies(const doc::Element& el, const regen::AssemblyState& a,
                                                            const std::string& prefix, const std::vector<Json>& welds) {
    std::vector<std::pair<Json, std::string>> out;
    for (const auto& w : welds) out.emplace_back(w, std::string());
    std::map<std::string, std::set<std::string>> groups;
    for (const auto& p : el.patterns()) {
        std::set<std::string> group;
        const std::string src = p.source();
        if (const auto g = groups.find(src); g != groups.end()) {
            group = g->second;
            group.insert(src);
        } else {
            group.insert(src);
        }
        groups[p.id()] = group;
        const bool chain = el.patternIndex(src) >= 0;
        if (p.suppressed() || p.mode() == "mirror") continue;
        std::vector<std::string> labels;
        const std::string full = (prefix.empty() ? std::string() : prefix + "/") + p.id(), base = full + "/";
        for (const auto& e : a.instances) {
            if (e.pattern != full || e.path.compare(0, base.size(), base) != 0) continue;
            const std::string rest = e.path.substr(base.size());
            const std::string label = rest.substr(0, rest.find('/'));
            if (std::find(labels.begin(), labels.end(), label) == labels.end()) labels.push_back(label);
        }
        const size_t n = out.size();
        for (size_t i = 0; i < n; ++i)
            for (const auto& label : labels) {
                Json x = out[i].first;
                bool touched = false;
                for (const char* key : {"edges", "faces", "points"})
                    if (x.contains(key) && x[key].is_array())
                        for (auto& r : x[key]) {
                            if (!r.is_string()) continue;
                            const std::string v = r.get<std::string>();
                            const std::string head = v.substr(0, v.find('/'));
                            if (!group.count(head)) continue;
                            r = p.id() + "/" + label + "/" + (chain ? v : v.substr(head.size() + 1));
                            touched = true;
                        }
                if (x.contains("facePoints") && x["facePoints"].is_array())
                    for (auto& item : x["facePoints"]) {
                        if (!item.is_object() || !item.contains("face") || !item["face"].is_string()) continue;
                        const std::string v = item["face"].get<std::string>();
                        const std::string head = v.substr(0, v.find('/'));
                        if (!group.count(head)) continue;
                        item["face"] = p.id() + "/" + label + "/" + (chain ? v : v.substr(head.size() + 1));
                        touched = true;
                    }
                if (touched) out.emplace_back(std::move(x), p.id() + "/" + label + (out[i].second.empty() ? std::string() : "/" + out[i].second));
            }
    }
    return out;
}

struct Caches {
    std::mutex mu;
    regen::StatePtr virtualOf, virtualWith;
    std::map<std::string, std::shared_ptr<const WeldGeom>> geom;
};
Caches& caches() {
    static Caches c;
    return c;
}
constexpr size_t WELD_GEOM_CACHE_MAX = 512;

}

const Json* firstWeldRef(const Json& w) {
    const char* key = pmi::weldRefKey(w);
    if (!(w.contains(key) && w[key].is_array() && !w[key].empty())) return nullptr;
    const Json& first = w[key][0];
    if (first.is_object()) return first.contains("face") ? &first["face"] : nullptr;
    return &first;
}

regen::StatePtr weldVirtual(const SheetHost& h) {
    const auto v = h.assemblyVirtual();
    const auto a = h.assembly();
    if (!v || !a) return v;
    Caches& c = caches();
    std::lock_guard<std::mutex> lock(c.mu);
    if (c.virtualOf != v) {
        c.virtualOf = v;
        c.virtualWith = framedState(h.kernel(), v, *a);
    }
    return c.virtualWith;
}

std::shared_ptr<const WeldGeom> weldGeom(const SheetHost& h, const regen::StatePtr& v, const Json& weld, const doc::Document* d) {
    const auto values = drawing::weldValues(d ? *d : h.doc(), weld);
    const std::string key = weld.dump() + "|" + (values.leg ? std::to_string(*values.leg) : std::string()) + "|" +
                            (values.reverseLeg ? std::to_string(*values.reverseLeg) : std::string()) + "|" +
                            (values.diameter ? std::to_string(*values.diameter) : std::string()) + "|" +
                            (values.pitch ? std::to_string(*values.pitch) : std::string());
    const std::string faces = weldFaces(*v, weld);
    Caches& c = caches();
    {
        std::lock_guard<std::mutex> lock(c.mu);
        if (auto it = c.geom.find(key); it != c.geom.end() && it->second->faces == faces) return it->second;
    }
    auto g = std::make_shared<WeldGeom>();
    g->faces = faces;
    g->path = drawing::weldPath(h.kernel(), *v, weld);
    const Json* type = pmi::weldTypeInfo(weld.value("standard", std::string()), weld.value("type", std::string()));
    if (!g->path.error && type && pmi::weldJoining(weld).empty()) g->body = weldBody(h.kernel(), *v, g->path, *type, weld, values);
    std::lock_guard<std::mutex> lock(c.mu);
    if (c.geom.size() >= WELD_GEOM_CACHE_MAX) c.geom.clear();
    c.geom[key] = g;
    return g;
}

Result<doc::Document> withWeld(const SheetHost& h, const doc::Document& base, const Json& weld) {
    std::string prefix;
    auto r = applyElementRecord(base, "welds", weld, true, &prefix);
    if (!r) return recordError(r.error(), prefix, RecordErrors::All);
    const doc::Element& ne = r->active();
    if (weld.contains("edges"))
        for (size_t i = 0; i < weld["edges"].size(); ++i)
            if (!instanceRefPath(ne, weld["edges"][i].get<std::string>(), naming::EntityKind::Edge))
                return Error("API_INVALID_DEFINITION").with("name", std::string("edges")).with("index", double(i))
                    .with("detail", std::string("edge reference")).at("/edges/" + std::to_string(i));
    if (weld.contains("faces")) {
        std::set<std::string> paths;
        for (size_t i = 0; i < weld["faces"].size(); ++i) {
            const auto p = instanceRefPath(ne, weld["faces"][i].get<std::string>(), naming::EntityKind::Face);
            if (!p)
                return Error("API_INVALID_DEFINITION").with("name", std::string("faces")).with("index", double(i))
                    .with("detail", std::string("face reference")).at("/faces/" + std::to_string(i));
            paths.insert(*p);
        }
        if (paths.size() < 2) return weldDefError("faces", "parts");
    }
    if (weld.contains("points"))
        for (size_t i = 0; i < weld["points"].size(); ++i)
            if (!instanceRefPath(ne, weld["points"][i].get<std::string>(), naming::EntityKind::Vertex))
                return Error("API_INVALID_DEFINITION").with("name", std::string("points")).with("index", double(i))
                    .with("detail", std::string("vertex reference")).at("/points/" + std::to_string(i));
    if (weld.contains("facePoints"))
        for (size_t i = 0; i < weld["facePoints"].size(); ++i)
            if (!instanceRefPath(ne, weld["facePoints"][i].value("face", std::string()), naming::EntityKind::Face))
                return Error("API_INVALID_DEFINITION").with("name", std::string("facePoints")).with("index", double(i))
                    .with("detail", std::string("face reference")).at("/facePoints/" + std::to_string(i) + "/face");
    const auto v = drawing::weldValues(*r, weld);
    if (v.error) return weldDefError(*v.error->stringParam("name"), "value");
    if (const auto V = weldVirtual(h)) {
        for (const auto& [key, kind] : {std::pair{"edges", naming::EntityKind::Edge}, std::pair{"faces", naming::EntityKind::Face},
                                        std::pair{"points", naming::EntityKind::Vertex}})
            if (weld.contains(key))
                for (size_t i = 0; i < weld[key].size(); ++i)
                    if (naming::resolvedIndices(weld[key][i].get<std::string>(), kind, V->names, true).empty())
                        return Error("API_INVALID_DEFINITION").with("name", std::string(key)).with("index", double(i))
                            .with("detail", std::string("not found")).at(std::string("/") + key + "/" + std::to_string(i));
        if (weld.contains("facePoints"))
            for (size_t i = 0; i < weld["facePoints"].size(); ++i)
                if (naming::resolvedIndices(weld["facePoints"][i].value("face", std::string()), naming::EntityKind::Face, V->names, true).empty())
                    return Error("API_INVALID_DEFINITION").with("name", std::string("facePoints")).with("index", double(i))
                        .with("detail", std::string("not found")).at("/facePoints/" + std::to_string(i) + "/face");
    }
    return r;
}

std::vector<ShownWeld> collectShownWelds(const doc::Document& D, const regen::AssemblyState& a, const regen::LinkMap* links) {
    std::vector<ShownWeld> out;
    for (auto& [w, copy] : withPatternCopies(D.active(), a, {}, D.active().welds()))
        if (!weldHostHidden(a, w, {})) out.push_back({std::move(w), nullptr, copy});
    for (const auto& e : a.instances) {
        if (e.kind != "assembly" || e.suppressed || e.error || e.hidden) continue;
        const doc::Document* ED = &D;
        std::shared_ptr<const doc::Document> owner;
        if (!e.file.empty()) {
            const regen::LinkedDoc* ld = api::loadedLink(links, e.file);
            if (!ld) continue;
            ED = static_cast<const doc::Document*>(ld->doc);
            owner = std::shared_ptr<const doc::Document>(ld->keep, ED);
        }
        const int ei = ED->elementIndex(e.element);
        if (ei < 0) continue;
        const doc::Element& el = ED->elements()[size_t(ei)];
        for (auto& [w, copy] : withPatternCopies(el, a, e.path, el.welds())) {
            if (weldHostHidden(a, w, e.path)) continue;
            Json x = std::move(w);
            for (const char* key : {"edges", "faces", "points"})
                if (x.contains(key))
                    for (auto& r : x[key]) r = e.path + "/" + r.get<std::string>();
            if (x.contains("facePoints"))
                for (auto& item : x["facePoints"])
                    if (item.is_object() && item.contains("face")) item["face"] = e.path + "/" + item["face"].get<std::string>();
            out.push_back({std::move(x), owner, e.path + (copy.empty() ? std::string() : "/" + copy)});
        }
    }
    return out;
}

std::vector<ShownWeld> shownWelds(const SheetHost& h, const regen::AssemblyState& a) {
    return collectShownWelds(h.doc(), a, &h.links());
}

regen::StatePtr withFrameMembers(const kernel::Kernel& k, const regen::StatePtr& v, const regen::AssemblyState& a) {
    return framedState(k, v, a);
}

drawing::WeldBody weldBody(const kernel::Kernel& k, const regen::PartState& s, const drawing::WeldPath& path, const Json& type,
                           const Json& weld, const drawing::WeldValues& values) {
    return bodyOfWeld(k, s, path, type, weld, values);
}

std::optional<kernel::Shape> assemblyCutAway(const SheetHost& h, const regen::AssemblyState& a, const std::vector<Json>& defs,
                                             const std::string& top) {
    std::vector<doc::Section> all;
    for (const auto& def : defs)
        if (def.is_object()) all.push_back(doc::sectionFromJsonValue(def));
    const std::vector<doc::Section> active = regen::activeSections(all, top);
    if (active.empty()) return std::nullopt;
    const auto v = h.assemblyVirtual();
    const auto model = regen::SectionModel::ofAssembly(a, v.get());
    const regen::SectionFrame fr = regen::sectionFrame(h.kernel(), a);
    std::vector<kernel::Shape> tools;
    for (const auto& s : active)
        if (auto t = regen::sectionRegion(h.kernel(), model, h.doc(), s, fr)) tools.push_back(*t);
    return regen::commonCutAway(h.kernel(), tools);
}

}
