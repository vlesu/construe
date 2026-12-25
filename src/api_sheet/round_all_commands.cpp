// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_sheet/sheet.h"
#include "base_util/number_format.h"
#include "doc/document_io.h"
#include "doc/naming.h"
#include "regen/names.h"
#include "regen/rebuild.h"
#include "regen/refs.h"
#include "regen/sheet_part.h"
#include "sketch/data.h"

#include <algorithm>
#include <cctype>
#include <map>
#include <set>

namespace construe::api {

using namespace sheet_detail;

namespace {

bool nameMentions(const std::string& name, const std::string& id) {
    for (size_t at = name.find(id); at != std::string::npos; at = name.find(id, at + 1)) {
        const bool startOk = at == 0 || !(std::isalnum(static_cast<unsigned char>(name[at - 1])) || name[at - 1] == '_');
        const size_t end = at + id.size();
        if (startOk && end < name.size() && name[end] == '.') return true;
    }
    return false;
}

std::set<std::pair<int, int>> edgeKeys(const regen::PartState& st, const regen::RefResolution& r) {
    std::set<std::pair<int, int>> out;
    if (r.fate != naming::RefFate::Resolved) return out;
    for (const auto& e : r.entities)
        if (e.kind == naming::EntityKind::Edge && e.index >= 0 && size_t(e.index) < st.names.edges.size())
            out.insert({st.names.edges[size_t(e.index)].body, st.names.edges[size_t(e.index)].logical});
    return out;
}

struct NameSite {
    std::string stored, name;
    naming::EntityKind kind = naming::EntityKind::Face;
};

void addSite(const std::string& stored, const std::string& name, std::vector<NameSite>& out) {
    if (name.empty() || naming::hasPath(name)) return;
    const auto p = naming::parse(name);
    if (!p || !p->set.empty()) return;
    for (const auto& s : out)
        if (s.stored == stored) return;
    out.push_back({stored, name, p->kind});
}

void collectSites(const Json& j, const std::string& key, std::vector<NameSite>& out) {
    if (j.is_string()) {
        const std::string& v = j.get_ref<const std::string&>();
        if (key == "face" || key == "edge" || key == "vertex" || key == "faces" || key == "edges" || key == "excludeEdges")
            addSite(v, v, out);
        else if (key == "source")
            addSite(v, sketch::projectionSourceRef(v), out);
        return;
    }
    if (j.is_object()) {
        for (auto it = j.begin(); it != j.end(); ++it)
            if (it.key() != "refHints" && it.key() != "tolerances") collectSites(it.value(), it.key(), out);
    } else if (j.is_array()) {
        for (const auto& x : j) collectSites(x, key, out);
    }
}

std::vector<NameSite> nameSites(const doc::Feature& f) {
    Json def = doc::featureToJsonValue(f);
    for (const char* k : {"id", "name", "suppressed"}) def.erase(k);
    std::vector<NameSite> out;
    collectSites(def, "", out);
    return out;
}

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
        for (auto it = j.begin(); it != j.end(); ++it)
            if (it.key() != "refHints") keys.push_back(it.key());
        std::sort(keys.begin(), keys.end());
        for (const auto& k : keys) collectPaths(j.at(k), at + "/" + pointerToken(k), value, out);
    } else if (j.is_array()) {
        for (size_t i = 0; i < j.size(); ++i) collectPaths(j[i], at + "/" + std::to_string(i), value, out);
    }
}

std::map<std::string, regen::StatePtr> contextStates(const doc::Element& el, const regen::PartResult& r) {
    std::map<std::string, regen::StatePtr> out;
    regen::StatePtr context = r.initial;
    for (const auto& f : el.features()) {
        out[f->id()] = context;
        if (const auto a = r.after.find(f->id()); a != r.after.end() && a->second) context = a->second;
    }
    return out;
}

}

Result<RoundAllReport> SheetApi::sheetRoundAll(const std::string& radius) {
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (auto s = self().requireFeatureHost(); !s) return s.error();
    const doc::Element& cur = self().doc().active();
    if (cur.isAssembly() || cur.kind() != "part") return Error("API_NOT_PART").with("id", cur.id());
    int ai = -1;
    for (size_t i = 0; i < cur.features().size(); ++i)
        if (const auto* e = cur.features()[i]->edgeFeature(); e && e->autoRound() && cur.features()[i]->type() == doc::FeatureType::Fillet) ai = int(i);
    const doc::FeaturePtr A = ai >= 0 ? cur.features()[size_t(ai)] : nullptr;
    const bool alreadyLast = A && insertionIndex(cur) == ai + 1;

    doc::Document nd = self().doc();
    doc::Element& el = nd.active();
    const bool markerAtEnd = el.rollback().kind == doc::Rollback::Kind::End;
    if (A) {
        if (el.rollback().kind == doc::Rollback::Kind::After && el.rollback().feature == A->id())
            el.rollback() = ai > 0 ? doc::Rollback{doc::Rollback::Kind::After, el.features()[size_t(ai - 1)]->id()} : doc::Rollback{doc::Rollback::Kind::Start, {}};
        el.features().erase(el.features().begin() + ai);
    }
    const int p = insertionIndex(el);
    regen::Rebuild rg(self().kernel());
    const auto r = rg.regenerate(nd, 0);
    if (!r) return Error("API_STATE_UNAVAILABLE");
    const regen::StatePtr S = r->final ? r->final : r->initial;
    auto cand = regen::roundAllEdges(self().kernel(), S);
    if (!cand) return cand.error();

    RoundAllReport rep;
    std::set<std::pair<int, int>> have;
    std::vector<std::string> edges;
    if (A) {
        const regen::RefHintsScope hints(A->refHints() ? &*A->refHints() : nullptr);
        for (const auto& name : A->edgeFeature()->edges()) {
            const auto res = regen::resolveRef(self().kernel(), *S, name, naming::EntityKind::Edge, regen::SplitPolicy::All);
            const auto keys = edgeKeys(*S, res);
            const bool corner = !res.entities.empty() && std::all_of(res.entities.begin(), res.entities.end(), [&](const naming::EntityRef& e) {
                return e.kind == naming::EntityKind::Edge && regen::roundAllCorner(self().kernel(), *S, S->names.edges.at(size_t(e.index))).has_value();
            });
            if (keys.empty() || !corner) {
                rep.dropped.push_back(name);
                continue;
            }
            edges.push_back(name);
            have.insert(keys.begin(), keys.end());
        }
    }
    for (const auto& name : *cand) {
        const auto keys = edgeKeys(*S, regen::resolveRef(self().kernel(), *S, name, naming::EntityKind::Edge, regen::SplitPolicy::None));
        if (!keys.empty() && std::all_of(keys.begin(), keys.end(), [&](const auto& key) { return have.count(key) > 0; })) continue;
        have.insert(keys.begin(), keys.end());
        rep.added.push_back(name);
        edges.push_back(name);
    }
    if (!A && rep.added.empty()) return Error("SHEET_ROUND_ALL_NONE");
    if (A && edges.empty()) return Error("SHEET_ROUND_ALL_NONE");
    rep.radiusChanged = A && !radius.empty() && radius != A->edgeFeature()->size();
    if (A && rep.added.empty() && rep.dropped.empty() && !rep.radiusChanged && alreadyLast) {
        rep.feature = A->id();
        return rep;
    }

    if (A) {
        const auto contexts = contextStates(nd.active(), *r);
        std::vector<doc::FeaturePtr> below(nd.active().features().begin() + ai, nd.active().features().end());
        for (const doc::FeaturePtr& f : below) {
            if (!doc::featureDependencies(*f).count(A->id())) continue;
            Json def = doc::featureToJsonValue(*f);
            for (const char* key : {"id", "name", "suppressed"}) def.erase(key);
            const auto c = contexts.find(f->id());
            const regen::RefHintsScope hints(f->refHints() ? &*f->refHints() : nullptr);
            bool rewritten = false;
            for (const auto& s : nameSites(*f)) {
                if (!nameMentions(s.name, A->id())) continue;
                std::vector<std::string> paths;
                collectPaths(def, "", s.stored, paths);
                std::optional<std::string> to;
                if (c != contexts.end() && c->second) {
                    const regen::PartState& ctx = *c->second;
                    const auto res = regen::resolveRef(self().kernel(), ctx, s.name, s.kind, regen::SplitPolicy::None);
                    if (res.fate == naming::RefFate::Resolved && res.entities.size() == 1) {
                        const auto& e = res.entities.front();
                        const std::string& full = e.kind == naming::EntityKind::Face   ? ctx.names.faces.at(size_t(e.index)).full
                                                  : e.kind == naming::EntityKind::Edge ? ctx.names.edges.at(size_t(e.index)).full
                                                                                       : ctx.names.vertices.at(size_t(e.index)).full;
                        if (!nameMentions(full, A->id())) to = s.stored.substr(0, s.stored.size() - s.name.size()) + full;
                    }
                }
                if (!to) {
                    rep.broken.push_back({f->id(), s.stored, paths});
                    continue;
                }
                for (const auto& path : paths) def[Json::json_pointer(path)] = *to;
                rep.restored.push_back({f->id(), s.stored, *to});
                rewritten = true;
            }
            if (!rewritten) continue;
            auto fj = featureJsonFromDefinition(def, f->id(), f->name(), f->suppressed());
            if (!fj) return fj.error();
            auto next = applyFeatureJson(nd, f->id(), *fj, nd.active().indexOf(f->id()), true);
            if (!next) return next.error();
            nd = std::move(*next);
        }
    }

    Json def;
    std::string id, name;
    bool suppressed = false;
    if (A) {
        def = doc::featureToJsonValue(*A);
        id = A->id(), name = A->name(), suppressed = A->suppressed();
        for (const char* key : {"id", "name", "suppressed"}) def.erase(key);
        def["edges"] = edges;
        if (rep.radiusChanged) def["radius"] = radius;
    } else {
        std::string rad = radius;
        if (rad.empty()) rad = canonicalNumber(S->sheet->model->params.thickness) + " mm";
        def = Json{{"type", "fillet"}, {"edges", edges}, {"radius", rad}, {"auto", true}};
        id = doc::allocate(nd, doc::IdKind::Feature);
        name = doc::defaultFeatureName(nd.active(), doc::FeatureType::Fillet, "auto");
        rep.created = true;
    }
    auto fj = featureJsonFromDefinition(def, id, name, suppressed);
    if (!fj) return fj.error();
    auto next = applyFeatureJson(nd, id, *fj, p, false);
    if (!next) return next.error();
    nd = std::move(*next);
    if (!markerAtEnd) nd.active().rollback() = {doc::Rollback::Kind::After, id};
    if (auto s = self().commit(std::move(nd), "undo.sheetRoundAll", {}, id); !s) return s.error();
    rep.feature = id;
    rep.changed = true;
    return rep;
}

}
