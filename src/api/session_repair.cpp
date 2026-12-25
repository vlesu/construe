// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api/session_state.h"

#include "api/body_mesh.h"

#include "api/errors.h"
#include "api/feature_commands.h"
#include "base_error/error.h"
#include "regen/names.h"
#include "kernel/history.h"
#include "kernel/kernel_fwd.h"
#include "kernel/shape.h"
#include "base_json/json.h"
#include "doc/types.h"
#include "doc/document_io.h"
#include "doc/traverse.h"
#include "regen/refs.h"
#include "base_geom/math.h"
#include "regen/assembly_model.h"
#include "regen/inactive.h"
#include "base_geom/approx.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "kernel/operation_params.h"
#include "kernel/projection.h"
#include "sheet/sheet_fwd.h"
#include "sketch/projection.h"
#include "sketch/result.h"
#include "regen/part_model.h"

#include <algorithm>
#include <map>
#include <set>

namespace construe::api {

namespace {

std::string pointerToken(const std::string& key) {
    std::string out;
    for (char c : key) {
        if (c == '~') out += "~0";
        else if (c == '/') out += "~1";
        else out += c;
    }
    return out;
}

void collectPaths(const Json& j, const std::string& at, const std::string& value, std::vector<std::string>& out) {
    if (j.is_string()) {
        if (j.get_ref<const std::string&>() == value) out.push_back(at);
    } else if (j.is_object()) {
        std::vector<std::string> keys;
        for (auto it = j.begin(); it != j.end(); ++it) keys.push_back(it.key());
        std::sort(keys.begin(), keys.end());
        for (const auto& k : keys) collectPaths(j.at(k), at + "/" + pointerToken(k), value, out);
    } else if (j.is_array()) {
        for (size_t i = 0; i < j.size(); ++i) collectPaths(j[i], at + "/" + std::to_string(i), value, out);
    }
}

std::optional<naming::EntityKind> referenceKind(const std::string& ref) {
    const auto p = naming::parse(naming::splitPath(ref).leaf);
    if (!p) return std::nullopt;
    return p->kind;
}

const char* kindName(std::optional<naming::EntityKind> k) {
    if (!k) return "unknown";
    switch (*k) {
        case naming::EntityKind::Face: return "face";
        case naming::EntityKind::Edge: return "edge";
        case naming::EntityKind::Vertex: return "vertex";
    }
    return "unknown";
}

std::optional<exchange::BodyMesh> ghostMesh(const kernel::Kernel& k, const regen::PartState& st, const std::string& ref,
                                      naming::EntityKind kind, const kernel::TessParams& params,
                                      std::map<int, exchange::BodyMesh>& meshes) {
    const auto rr = regen::resolveName(k, st, ref, kind);
    if (rr.status == naming::ResolveStatus::Lost || rr.entities.empty()) return std::nullopt;
    exchange::BodyMesh g;
    for (const auto& e : rr.entities) {
        int body = 0;
        std::string name;
        std::set<std::string> edgeNames;
        if (e.kind == naming::EntityKind::Face) {
            const auto& fe = st.names.faces.at(size_t(e.index));
            body = fe.body;
            name = fe.full;
            for (const auto& ee : st.names.edges)
                if (ee.f1 == e.index || ee.f2 == e.index) edgeNames.insert(ee.full);
        } else if (e.kind == naming::EntityKind::Edge) {
            const auto& ee = st.names.edges.at(size_t(e.index));
            body = ee.body;
            edgeNames.insert(ee.full);
        } else {
            const auto& ve = st.names.vertices.at(size_t(e.index));
            body = ve.body;
            name = ve.full;
        }
        auto it = meshes.find(body);
        if (it == meshes.end()) {
            auto m = bodyMesh(k, st, body, params);
            if (!m) return std::nullopt;
            it = meshes.emplace(body, std::move(*m)).first;
        }
        const exchange::BodyMesh& m = it->second;
        if (g.bodyId.empty()) g.bodyId = m.bodyId;
        g.chordTol = m.chordTol;
        if (e.kind == naming::EntityKind::Face)
            for (const auto& fr : m.faceRanges) {
                if (fr.name != name) continue;
                exchange::FaceRange out{fr.name, uint32_t(g.triangles.size() / 3), fr.count};
                std::map<uint32_t, uint32_t> remap;
                for (uint32_t t = fr.firstTriangle * 3; t < (fr.firstTriangle + fr.count) * 3; ++t) {
                    const uint32_t v = m.triangles[t];
                    auto [r, inserted] = remap.emplace(v, uint32_t(g.positions.size() / 3));
                    if (inserted)
                        for (int c = 0; c < 3; ++c) {
                            g.positions.push_back(m.positions[size_t(v) * 3 + size_t(c)]);
                            g.normals.push_back(m.normals[size_t(v) * 3 + size_t(c)]);
                        }
                    g.triangles.push_back(r->second);
                }
                g.faceRanges.push_back(out);
            }
        for (const auto& ep : m.edges)
            if (edgeNames.count(ep.name)) g.edges.push_back(ep);
        if (e.kind == naming::EntityKind::Vertex)
            for (const auto& vp : m.vertices)
                if (vp.name == name) g.vertices.push_back(vp);
    }
    return g;
}

const std::string* mateLostRef(const regen::MateStatus& m) {
    return m.error && m.error->code == "ASM_MATE_REF_LOST" ? m.error->stringParam("ref") : nullptr;
}

bool objectSite(doc::InstanceRefSite s) { return s != doc::InstanceRefSite::Connection && s != doc::InstanceRefSite::AssemblyFeature; }

const char* ownerName(doc::InstanceRefSite s) {
    using S = doc::InstanceRefSite;
    switch (s) {
        case S::Mate: return "mate";
        case S::Weld: return "weld";
        case S::Annotation: return "annotation";
        case S::PatternSource:
        case S::PatternRef: return "pattern";
        case S::SectionExclude: return "section";
        case S::ExplodedPlacement: return "exploded";
        default: return "feature";
    }
}

std::string ownerId(const doc::Element& el, const doc::InstanceRefAt& at) { return at.owner.empty() ? el.id() : at.owner; }

Json ownerRecord(const doc::Element& el, doc::InstanceRefSite site, const std::string& owner) {
    using S = doc::InstanceRefSite;
    Json rec;
    switch (site) {
        case S::Mate:
            for (const auto& m : el.mates())
                if (m.id() == owner) rec = doc::mateToJsonValue(m);
            break;
        case S::Weld:
            for (const auto& w : el.welds())
                if (w.value("id", std::string()) == owner) rec = w;
            break;
        case S::Annotation:
            for (const auto& a : el.annotations())
                if (a.value("id", std::string()) == owner) rec = a;
            break;
        case S::PatternSource:
        case S::PatternRef:
            for (const auto& p : el.patterns())
                if (p.id() == owner) rec = doc::instancePatternToJsonValue(p);
            break;
        case S::SectionExclude:
            for (const auto& sec : el.sections())
                if (sec.id == owner) rec = doc::sectionToJsonValue(sec);
            break;
        case S::ExplodedPlacement: {
            Json placements = Json::array();
            for (const auto& x : el.explodedViews())
                if (x.placements())
                    for (const auto& p : *x.placements()) placements.push_back(Json{{"instance", p.instance}});
            rec = Json{{"placements", placements}};
            break;
        }
        default: break;
    }
    if (rec.is_object())
        for (const char* key : {"id", "name", "suppressed"}) rec.erase(key);
    return rec;
}

struct AssemblyRefs {
    const doc::Element& el;
    const regen::AssemblyState* a;
    const naming::NameTable& names;
    const naming::NameTable& weldNames;

    bool lost(const doc::InstanceRefAt& at) const {
        using S = doc::InstanceRefSite;
        if (at.site == S::Mate) {
            const auto* st = a ? a->mate(at.owner) : nullptr;
            const std::string* ref = st ? mateLostRef(*st) : nullptr;
            return ref && *ref == at.value;
        }
        if (at.path) {
            if (at.value.find('/') == std::string::npos) return false;
            const auto kind = referenceKind(at.value).value_or(naming::EntityKind::Face);
            const auto rr = naming::resolve(at.value, kind, at.site == S::Weld ? weldNames : names);
            return rr.status == naming::ResolveStatus::Lost || rr.entities.empty();
        }
        if (!a) return false;
        if (a->find(at.value)) return false;
        if (at.site == S::PatternSource)
            for (const auto& p : el.patterns())
                if (p.id() == at.value) return false;
        return true;
    }
};

bool ownsFaceRecords(const doc::Element& el) { return el.kind() == "part" || el.isBody(); }

std::string faceRecordKey(const std::string& face) { return "face\n" + face; }

bool faceRecordResolves(const std::string& face, const naming::NameTable& names) {
    return naming::refFate(naming::resolve(face, naming::EntityKind::Face, names), true) == naming::RefFate::Resolved;
}

Json faceRecordsJson(const doc::Element& el) {
    Json rec = {{"faceColors", Json::array()}, {"faceAppearances", Json::array()}};
    for (const auto& [face, color] : el.faceColors()) rec["faceColors"].push_back({{"face", face}, {"color", color}});
    for (const auto& [face, ap] : el.faceAppearances()) rec["faceAppearances"].push_back({{"face", face}, {"appearance", ap}});
    return rec;
}

}

std::vector<std::string> nameBaseKeys() {
    std::vector<std::string> keys;
    for (const auto& kv : doc::builtinNameBases()) keys.push_back(kv.first);
    return keys;
}

void setNameBases(std::map<std::string, std::string> table) { doc::setNameBases(std::move(table)); }

std::string featureNameBaseKey(const Json& definition) {
    const auto t = definition.is_object() && definition.contains("type") && definition["type"].is_string()
                       ? doc::featureTypeFromName(definition["type"].get<std::string>())
                       : std::nullopt;
    return t ? doc::defaultFeatureBaseKey(*t, doc::definitionNameOperation(definition)) : std::string();
}

std::string featureCutBaseKey(const Json& definition) {
    const auto t = definition.is_object() && definition.contains("type") && definition["type"].is_string()
                       ? doc::featureTypeFromName(definition["type"].get<std::string>())
                       : std::nullopt;
    return t ? doc::cutBaseKey(*t) : std::string();
}

std::vector<std::string> lostReferenceIds(const regen::FeatureResult& fr) {
    std::vector<std::string> ids;
    for (const auto& m : fr.messages) {
        if (!m.error || m.e.code != "REGEN_REF_LOST") continue;
        auto it = m.e.params.find("ids");
        if (it == m.e.params.end()) continue;
        if (const auto* v = std::get_if<std::vector<std::string>>(&it->second)) {
            for (const auto& id : *v)
                if (std::find(ids.begin(), ids.end(), id) == ids.end()) ids.push_back(id);
        } else if (const auto* one = std::get_if<std::string>(&it->second)) {
            if (std::find(ids.begin(), ids.end(), *one) == ids.end()) ids.push_back(*one);
        }
    }
    return ids;
}

std::map<std::string, regen::StatePtr> referenceStates(const doc::Document& d, const regen::PartResult& r) {
    std::map<std::string, regen::StatePtr> out;
    regen::StatePtr context = r.initial;
    for (const auto& f : d.active().features()) {
        const auto st = r.featureStatus.find(f->id());
        const bool evaluated = st != r.featureStatus.end() && st->second.status != regen::FeatureStatus::Suppressed &&
                               st->second.status != regen::FeatureStatus::RolledBack;
        if (evaluated && context && lostReferenceIds(st->second).empty()) out[f->id()] = context;
        if (const auto a = r.after.find(f->id()); a != r.after.end() && a->second) context = a->second;
    }
    if (r.final && !d.active().isAssembly() && ownsFaceRecords(d.active())) {
        for (const auto& [face, _] : d.active().faceColors())
            if (faceRecordResolves(face, r.final->names)) out[faceRecordKey(face)] = r.final;
        for (const auto& [face, _] : d.active().faceAppearances())
            if (faceRecordResolves(face, r.final->names)) out[faceRecordKey(face)] = r.final;
    }
    if (r.assembly && r.final && d.active().isAssembly()) {
        const doc::Element& el = d.active();
        const AssemblyRefs refs{el, r.assembly.get(), r.final->names, r.final->names};
        std::set<std::string> owners, lost;
        doc::forEachInstanceReference(el, [&](const doc::InstanceRefAt& at) {
            if (!objectSite(at.site)) return;
            owners.insert(ownerId(el, at));
            if (refs.lost(at)) lost.insert(ownerId(el, at));
        });
        for (const auto& o : owners)
            if (!lost.count(o)) out[o] = r.final;
    }
    return out;
}

Result<std::vector<LostReference>> SessionState::lostReferences(const kernel::TessParams& params) const {
    if (auto s = checkChordTol(params.chordTol); !s) return s.error();
    PartResultPtr pr;
    std::map<std::string, regen::StatePtr> ghosts;
    {
        std::lock_guard lk(mu_);
        pr = published_;
        ghosts = ghostStates_;
    }
    std::vector<LostReference> out;
    if (!pr) return out;
    for (const auto& f : doc().active().features()) {
        const auto st = pr->featureStatus.find(f->id());
        if (st == pr->featureStatus.end()) continue;
        const auto ids = lostReferenceIds(st->second);
        if (ids.empty()) continue;
        Json def = doc::featureToJsonValue(*f);
        for (const char* key : {"id", "name", "suppressed"}) def.erase(key);
        const auto g = ghosts.find(f->id());
        std::map<int, exchange::BodyMesh> meshes;
        for (const auto& id : ids) {
            LostReference lr;
            lr.feature = f->id();
            lr.ref = id;
            collectPaths(def, "", id, lr.paths);
            const auto kind = referenceKind(id);
            lr.kind = kindName(kind);
            if (kind && g != ghosts.end() && g->second) lr.ghost = ghostMesh(k_, *g->second, id, *kind, params, meshes);
            out.push_back(std::move(lr));
        }
    }
    const doc::Element& el = doc().active();
    if (pr->final && !el.isAssembly() && ownsFaceRecords(el)) {
        std::map<const regen::PartState*, std::map<int, exchange::BodyMesh>> meshes;
        auto addFace = [&](const char* owner, const char* key, size_t i, const std::string& face) {
            if (faceRecordResolves(face, pr->final->names)) return;
            LostReference lr;
            lr.owner = owner;
            lr.feature = el.id();
            lr.ref = face;
            lr.paths = {std::string("/") + key + "/" + std::to_string(i) + "/face"};
            lr.kind = "face";
            const auto g = ghosts.find(faceRecordKey(face));
            if (g != ghosts.end() && g->second)
                lr.ghost = ghostMesh(k_, *g->second, face, naming::EntityKind::Face, params, meshes[g->second.get()]);
            out.push_back(std::move(lr));
        };
        for (size_t i = 0; i < el.faceColors().size(); ++i) addFace("faceColor", "faceColors", i, el.faceColors()[i].first);
        for (size_t i = 0; i < el.faceAppearances().size(); ++i) addFace("faceAppearance", "faceAppearances", i, el.faceAppearances()[i].first);
        return out;
    }
    if (!el.isAssembly() || !pr->final) return out;
    auto add = [&](const std::string& owner, const std::string& id, const std::string& ref, const Json& record) {
        LostReference lr;
        lr.owner = owner;
        lr.feature = id;
        lr.ref = ref;
        collectPaths(record, "", ref, lr.paths);
        const auto kind = referenceKind(ref);
        lr.kind = kindName(kind);
        const auto g = ghosts.find(id);
        std::map<int, exchange::BodyMesh> meshes;
        if (kind && g != ghosts.end() && g->second) lr.ghost = ghostMesh(k_, *g->second, ref, *kind, params, meshes);
        out.push_back(std::move(lr));
    };
    const regen::StatePtr wv = el.welds().empty() ? nullptr : weldVirtual();
    const AssemblyRefs refs{el, pr->assembly.get(), pr->final->names, wv ? wv->names : pr->final->names};
    std::set<std::pair<std::string, std::string>> seen;
    doc::forEachInstanceReference(el, [&](const doc::InstanceRefAt& at) {
        if (!objectSite(at.site) || !refs.lost(at)) return;
        if (pr->assembly && regen::refersToSuppressedInstance(el, *pr->assembly, at.value)) return;
        const std::string owner = ownerId(el, at);
        if (!seen.insert({owner, at.value}).second) return;
        add(ownerName(at.site), owner, at.value, ownerRecord(el, at.site, at.owner));
    });
    return out;
}

static Result<Json> replacedRecord(Json rec, const std::vector<Rebind>& replacements) {
    std::set<std::string> seen;
    for (const auto& r : replacements) {
        if (r.path.empty() || r.path == "/type" || !seen.insert(r.path).second) return badArg("path");
        if (r.ref.empty()) return badArg("ref");
        Json::json_pointer ptr;
        try {
            ptr = Json::json_pointer(r.path);
        } catch (const std::exception&) {
            return badArg("path");
        }
        if (!rec.contains(ptr) || !rec[ptr].is_string()) return badArg("path");
        rec[ptr] = r.ref;
    }
    return rec;
}

Status SessionState::rebindAssemblyObject(const std::string& id, const std::vector<Rebind>& replacements) {
    const doc::DocumentPtr held = docPtr();
    const doc::Element& el = held->active();
    const doc::Mate* mate = nullptr;
    for (const auto& m : el.mates())
        if (m.id() == id) mate = &m;
    const int wi = el.isAssembly() ? el.weldIndex(id) : -1;
    if (mate || wi >= 0) {
        if (replacements.empty()) return okStatus();
        Json rec = mate ? doc::mateToJsonValue(*mate) : el.welds()[size_t(wi)];
        for (const char* key : {"id", "name", "suppressed"}) rec.erase(key);
        auto next = replacedRecord(rec, replacements);
        if (!next) return next.error();
        Json changed = Json::object();
        for (auto it = next->begin(); it != next->end(); ++it)
            if (!rec.contains(it.key()) || rec[it.key()] != it.value()) changed[it.key()] = it.value();
        UndoGroup group(*this, "undo.rebindReferences");
        return group.finish(mate ? mateUpdateHook(id, changed) : updateWeld(id, changed));
    }
    if (!el.isAssembly()) return notFound(id);
    std::optional<doc::InstanceRefSite> site;
    doc::forEachInstanceReference(el, [&](const doc::InstanceRefAt& at) {
        if (!site && objectSite(at.site) && at.site != doc::InstanceRefSite::Mate && at.site != doc::InstanceRefSite::Weld &&
            ownerId(el, at) == id)
            site = at.site;
    });
    if (!site) return notFound(id);
    if (replacements.empty()) return okStatus();
    const Json rec = ownerRecord(el, *site, id == el.id() ? std::string() : id);
    auto next = replacedRecord(rec, replacements);
    if (!next) return next.error();
    std::map<std::string, std::string> to;
    for (const auto& r : replacements) to[rec[Json::json_pointer(r.path)].get<std::string>()] = r.ref;
    doc::Document d = *held;
    doc::rewriteInstanceReferences(d.active(), [&](const doc::InstanceRefAt& at) -> std::optional<std::string> {
        if (!objectSite(at.site) || at.site == doc::InstanceRefSite::Mate || at.site == doc::InstanceRefSite::Weld) return std::nullopt;
        if (ownerId(d.active(), at) != id) return std::nullopt;
        if (auto it = to.find(at.value); it != to.end()) return it->second;
        return std::nullopt;
    });
    return commit(std::move(d), "undo.rebindReferences", {}, id);
}

static Status rebindFaceRecords(doc::Element& el, const std::vector<Rebind>& replacements) {
    const Json rec = faceRecordsJson(el);
    std::map<std::string, std::set<size_t>> rebound;
    for (const auto& r : replacements) {
        size_t i = 0;
        std::string key;
        for (const char* k : {"faceColors", "faceAppearances"}) {
            const std::string prefix = std::string("/") + k + "/";
            if (r.path.rfind(prefix, 0) != 0 || r.path.size() < prefix.size() + 6 || r.path.compare(r.path.size() - 5, 5, "/face") != 0) continue;
            const std::string index = r.path.substr(prefix.size(), r.path.size() - 5 - prefix.size());
            if (index.empty() || index.size() > 9 || !std::all_of(index.begin(), index.end(), [](char c) { return c >= '0' && c <= '9'; })) continue;
            key = k;
            i = size_t(std::stoul(index));
        }
        if (key.empty() || i >= rec[key].size()) return badArg("path");
        const auto pn = naming::parse(naming::splitPath(r.ref).leaf);
        if (!pn || pn->kind != naming::EntityKind::Face) return badArg("ref");
        rebound[key].insert(i);
    }
    auto next = replacedRecord(rec, replacements);
    if (!next) return next.error();
    auto merged = [&](const char* key, const char* value) {
        std::map<std::string, Json> byFace;
        const auto& arr = (*next)[key];
        const auto& mine = rebound[key];
        for (size_t i = 0; i < arr.size(); ++i)
            if (!mine.count(i)) byFace[arr[i]["face"].get<std::string>()] = arr[i][value];
        for (size_t i : mine) byFace[arr[i]["face"].get<std::string>()] = arr[i][value];
        return byFace;
    };
    el.faceColors().clear();
    for (const auto& [face, c] : merged("faceColors", "color")) el.faceColors().push_back({face, c.get<std::string>()});
    el.faceAppearances().clear();
    for (const auto& [face, a] : merged("faceAppearances", "appearance")) el.faceAppearances().push_back({face, a});
    return okStatus();
}

size_t SessionState::undoDepth() const { return undo_->index(); }

Status SessionState::rebindReferences(const std::string& id, const std::vector<Rebind>& replacements) {
    if (auto s = checkNoDrag(); !s) return s;
    if (auto s = requireFeatureHost(); !s) return s;
    doc::Document d = doc();
    const int pos = d.active().indexOf(id);
    if (pos < 0 && id == d.active().id() && ownsFaceRecords(d.active())) {
        if (replacements.empty()) return okStatus();
        if (auto s = rebindFaceRecords(d.active(), replacements); !s) return s;
        return commit(std::move(d), "undo.rebindReferences", {}, id);
    }
    if (pos < 0) return rebindAssemblyObject(id, replacements);
    if (auto s = checkOwnedFeature(id, false); !s) return s;
    if (replacements.empty()) return okStatus();
    const doc::Feature& old = *d.active().features()[size_t(pos)];
    Json def = doc::featureToJsonValue(old);
    for (const char* key : {"id", "name", "suppressed"}) def.erase(key);
    auto replaced = replacedRecord(std::move(def), replacements);
    if (!replaced) return replaced.error();
    def = std::move(*replaced);
    auto fj = featureJsonFromDefinition(def, id, old.name(), old.suppressed());
    if (!fj) return fj.error();
    if (auto s = checkDefinitionRefs(d, def, id, pos); !s) return s;
    auto r = applyFeatureJson(d, id, *fj, pos, true);
    if (!r) return r.error();
    std::vector<std::string> touched;
    if (old.type() == doc::FeatureType::Sketch) touched.push_back(id);
    return commit(std::move(*r), "undo.rebindReferences", touched, id);
}

}
