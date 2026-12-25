// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api/session_state.h"

#include "api/errors.h"
#include "api/ref_sites.h"
#include "regen/sheet_part.h"
#include "base_error/error.h"
#include "kernel/kernel_fwd.h"
#include "kernel/shape.h"
#include "base_geom/math.h"
#include "regen/assembly_model.h"
#include "base_geom/approx.h"
#include "base_json/json.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "kernel/operation_params.h"
#include "kernel/projection.h"
#include "regen/names.h"
#include "kernel/history.h"
#include "sheet/sheet_fwd.h"
#include "sketch/projection.h"
#include "sketch/result.h"
#include "regen/part_model.h"
#include "sheet/bodies.h"
#include "sheet/features.h"
#include "sheet/layouts.h"
#include "sheet/model.h"
#include "doc/types.h"
#include "regen/refs.h"
#include "sketch/data.h"

#include <algorithm>
#include <set>

namespace construe::api {

namespace refsites {

namespace {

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
        if (key == "face" || key == "edge" || key == "vertex" || key == "faces" || key == "edges" || key == "excludeEdges") addSite(v, v, out);
        else if (key == "source") addSite(v, sketch::projectionSourceRef(v), out);
        return;
    }
    if (j.is_object()) {
        for (auto it = j.begin(); it != j.end(); ++it)
            if (it.key() != "refHints" && it.key() != "tolerances") collectSites(it.value(), it.key(), out);
    } else if (j.is_array()) {
        for (const auto& x : j) collectSites(x, key, out);
    }
}

}

std::vector<NameSite> nameSites(const doc::Feature& f) {
    Json def = doc::featureToJsonValue(f);
    for (const char* k : {"id", "name", "suppressed"}) def.erase(k);
    std::vector<NameSite> out;
    collectSites(def, "", out);
    return out;
}

namespace {

void collectRegionSites(const Json& j, std::vector<RegionSite>& out) {
    const auto add = [&](const std::string& sk, const Json& v) {
        if (!v.is_string()) return;
        const std::string& rid = v.get_ref<const std::string&>();
        for (const auto& s : out)
            if (s.sketch == sk && s.region == rid) return;
        out.push_back({sk, rid});
    };
    if (j.is_object()) {
        if (j.contains("sketch") && j["sketch"].is_string()) {
            const std::string sk = j["sketch"].get<std::string>();
            if (j.contains("profiles") && j["profiles"].is_array())
                for (const auto& v : j["profiles"]) add(sk, v);
            if (j.contains("region")) add(sk, j["region"]);
        }
        for (auto it = j.begin(); it != j.end(); ++it)
            if (it.key() != "refHints" && it.key() != "tolerances") collectRegionSites(it.value(), out);
    } else if (j.is_array()) {
        for (const auto& x : j) collectRegionSites(x, out);
    }
}

}

std::vector<RegionSite> regionSites(const doc::Feature& f) {
    Json def = doc::featureToJsonValue(f);
    for (const char* k : {"id", "name", "suppressed"}) def.erase(k);
    std::vector<RegionSite> out;
    collectRegionSites(def, out);
    return out;
}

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

using refsites::collectPaths;
using refsites::contextStates;
using refsites::nameSites;
using refsites::regionSites;

namespace {

bool sameFeature(const doc::Feature& a, const doc::Feature& b) {
    return &a == &b || doc::serializeFeature(a) == doc::serializeFeature(b);
}

std::string withoutHints(const doc::Feature& f) {
    if (!f.refHints()) return doc::serializeFeature(f);
    doc::Feature plain = f;
    plain.refHints().reset();
    return doc::serializeFeature(plain);
}

}

void SessionState::captureRefHints(doc::Document& nd) {
    {
        const doc::Element& el = nd.active();
        const doc::Element& oel = doc().active();
        bool needed = false;
        for (const auto& f : el.features()) {
            if (needed) break;
            const doc::FeaturePtr old = oel.find(f->id());
            if (old && withoutHints(*old) == withoutHints(*f)) continue;
            const auto hinted = [&](const std::string& key) {
                return (old && old->refHints() && old->refHints()->contains(key)) || (f->refHints() && f->refHints()->contains(key));
            };
            for (const auto& st : nameSites(*f))
                if (!hinted(st.name)) needed = true;
            for (const auto& rs : regionSites(*f))
                if (!hinted(regen::regionHintKey(rs.sketch, rs.region))) needed = true;
        }
        if (!needed) return;
    }
    bool current = false;
    {
        std::lock_guard lk(mu_);
        current = published_ && published_->revision == currentRevision_;
    }
    if (!current && !hintSource_) runner_.waitIdle(refHintWaitMs_);
    PartResultPtr pr;
    std::shared_ptr<const doc::Document> pd;
    {
        std::lock_guard lk(mu_);
        pr = published_;
        pd = publishedDoc_;
    }
    const bool trusted = hintSource_ != nullptr;
    if (trusted) pr = hintSource_;
    if (!pr || !pd || pr->assembly || nd.activeIndex() != doc().activeIndex()) return;
    doc::Element& el = nd.active();
    const doc::Element& oel = doc().active();
    const doc::Element* pel = nullptr;
    for (const auto& e : pd->elements())
        if (e.id() == el.id()) pel = &e;
    if (el.id() != oel.id() || el.isAssembly() || !pel || pel->id() != pd->active().id()) return;
    size_t prefix = 0;
    while (prefix < el.features().size() && prefix < pel->features().size() &&
           sameFeature(*el.features()[prefix], *pel->features()[prefix]))
        ++prefix;
    for (size_t i = 0; i < el.features().size(); ++i) {
        const doc::FeaturePtr f = el.features()[i];
        const doc::FeaturePtr old = oel.find(f->id());
        if (old && withoutHints(*old) == withoutHints(*f)) continue;
        regen::StatePtr ctx;
        if (trusted || i <= prefix) {
            ctx = pr->initial;
            for (size_t j = i; j-- > 0;)
                if (const auto a = pr->after.find(el.features()[j]->id()); a != pr->after.end() && a->second) {
                    ctx = a->second;
                    break;
                }
        }
        if (ctx && f->sketchData() && f->sketchData()->plane.sheetFlat) ctx = regen::flatSketchInput(k_, ctx);
        Json hints = Json::object();
        for (const auto& st : nameSites(*f)) {
            if (hints.contains(st.name)) continue;
            const Json* prev = old && old->refHints() && old->refHints()->contains(st.name) ? &(*old->refHints())[st.name]
                               : f->refHints() && f->refHints()->contains(st.name)        ? &(*f->refHints())[st.name]
                                                                                      : nullptr;
            if (prev) {
                hints[st.name] = *prev;
                continue;
            }
            if (!ctx) continue;
            const auto rr = naming::resolve(st.name, st.kind, ctx->names);
            if (rr.error || rr.status != naming::ResolveStatus::Exact || rr.entities.size() != 1) continue;
            hints[st.name] = regen::hintToJson(regen::refHint(k_, *ctx, rr.entities.front()));
        }
        for (const auto& rs : regionSites(*f)) {
            const std::string key = regen::regionHintKey(rs.sketch, rs.region);
            if (hints.contains(key)) continue;
            const Json* prev = old && old->refHints() && old->refHints()->contains(key) ? &(*old->refHints())[key]
                               : f->refHints() && f->refHints()->contains(key)        ? &(*f->refHints())[key]
                                                                                  : nullptr;
            if (prev) {
                hints[key] = *prev;
                continue;
            }
            if (!ctx) continue;
            const auto sk = ctx->sketches.find(rs.sketch);
            if (sk == ctx->sketches.end()) continue;
            if (const sketch::Region* r = sk->second.result.profiles.find(rs.region)) hints[key] = regen::regionHintJson(*r);
        }
        const std::optional<Json> next = hints.empty() ? std::nullopt : std::optional<Json>(hints);
        if (next != f->refHints()) {
            auto nf = std::make_shared<doc::Feature>(*f);
            nf->refHints() = next;
            el.features()[i] = nf;
        }
    }
}

std::vector<RemappedReference> SessionState::remappedReferences(const std::string& id) const {
    PartResultPtr pr;
    uint64_t current = 0;
    {
        std::lock_guard lk(mu_);
        pr = published_;
        current = currentRevision_;
    }
    std::vector<RemappedReference> out;
    const doc::Element& el = doc().active();
    if (!pr || pr->revision != current || pr->assembly || el.isAssembly()) return out;
    const auto contexts = contextStates(el, *pr);
    for (const auto& f : el.features()) {
        if (!id.empty() && f->id() != id) continue;
        const auto st = pr->featureStatus.find(f->id());
        if (st == pr->featureStatus.end() || st->second.status == regen::FeatureStatus::Suppressed ||
            st->second.status == regen::FeatureStatus::RolledBack)
            continue;
        const auto c = contexts.find(f->id());
        if (c == contexts.end() || !c->second) continue;
        const regen::StatePtr cs = f->sketchData() && f->sketchData()->plane.sheetFlat ? regen::flatSketchInput(k_, c->second) : c->second;
        const regen::PartState& ctx = *cs;
        Json def = doc::featureToJsonValue(*f);
        for (const char* key : {"id", "name", "suppressed"}) def.erase(key);
        const regen::RefHintsScope hints(f->refHints() ? &*f->refHints() : nullptr);
        for (const auto& s : nameSites(*f)) {
            const auto r = regen::resolveRef(k_, ctx, s.name, s.kind, regen::SplitPolicy::None);
            if (r.fate != naming::RefFate::Resolved || r.rr.status != naming::ResolveStatus::Remapped || r.entities.size() != 1) continue;
            const auto& e = r.entities.front();
            const std::string& full = e.kind == naming::EntityKind::Face   ? ctx.names.faces.at(size_t(e.index)).full
                                      : e.kind == naming::EntityKind::Edge ? ctx.names.edges.at(size_t(e.index)).full
                                                                           : ctx.names.vertices.at(size_t(e.index)).full;
            if (full == s.name) continue;
            RemappedReference rr;
            rr.feature = f->id();
            rr.ref = s.stored;
            rr.to = s.stored.substr(0, s.stored.size() - s.name.size()) + full;
            collectPaths(def, "", s.stored, rr.paths);
            rr.how = r.rr.geometric ? "geometric" : r.rr.merged ? "merged" : r.rr.ordinal ? "ordinal" : "remapped";
            if (!rr.paths.empty()) out.push_back(std::move(rr));
        }
        for (const auto& rs : regionSites(*f)) {
            const auto sk = ctx.sketches.find(rs.sketch);
            if (sk == ctx.sketches.end()) continue;
            bool geometric = false;
            const sketch::Region* r = regen::findRegion(sk->second.result.profiles, rs.sketch, rs.region, &geometric);
            if (!r || !geometric || r->regionId == rs.region) continue;
            RemappedReference rr;
            rr.feature = f->id();
            rr.ref = rs.region;
            rr.to = r->regionId;
            collectPaths(def, "", rs.region, rr.paths);
            rr.how = "geometric";
            if (!rr.paths.empty()) out.push_back(std::move(rr));
        }
    }
    return out;
}

Result<int> SessionState::updateReferences(const std::vector<std::string>& ids) {
    if (auto s = checkNoDrag(); !s) return s.error();
    if (auto s = requireFeatureHost(); !s) return s.error();
    if (doc().active().isAssembly()) return Error("API_NOT_PART").with("id", doc().active().id());
    for (const auto& id : ids) {
        if (doc().active().indexOf(id) < 0) return notFound(id);
        if (auto s = checkOwnedFeature(id, false); !s) return s.error();
    }
    std::vector<std::pair<std::string, std::vector<Rebind>>> work;
    int count = 0;
    for (const auto& rr : remappedReferences()) {
        if (!ids.empty() && std::find(ids.begin(), ids.end(), rr.feature) == ids.end()) continue;
        if (work.empty() || work.back().first != rr.feature) work.push_back({rr.feature, {}});
        for (const auto& p : rr.paths) work.back().second.push_back({p, rr.to});
        ++count;
    }
    if (work.empty()) return 0;
    {
        std::lock_guard lk(mu_);
        hintSource_ = published_;
    }
    struct Reset {
        PartResultPtr& p;
        ~Reset() { p.reset(); }
    } reset{hintSource_};
    UndoGroup group(*this, "undo.updateReferences");
    Status s = okStatus();
    for (const auto& [feature, replacements] : work)
        if (s = rebindReferences(feature, replacements); !s) break;
    if (!s) return group.finish(Result<int>(s.error()));
    return group.finish(Result<int>(count));
}

}
