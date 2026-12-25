// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api/feature_commands.h"

#include "api/errors.h"
#include "api/element_record.h"
#include "sketch/data.h"

#include <map>
#include <set>

namespace construe::api {

namespace {

struct DefRefs {
    std::string sketch;
    std::string sketchLine;
};
DefRefs defRefs(const Json& def) {
    DefRefs r;
    if (def.contains("sketch") && def["sketch"].is_string()) r.sketch = def["sketch"];
    if (def.contains("axis") && def["axis"].is_object() && def["axis"].contains("sketchLine") &&
        def["axis"]["sketchLine"].is_string())
        r.sketchLine = def["axis"]["sketchLine"];
    return r;
}

}

doc::Document replaceFeature(doc::Document d, const doc::Feature& f) {
    auto& feats = d.active().features();
    for (auto& p : feats)
        if (p->id() == f.id()) p = std::make_shared<doc::Feature>(f);
    return d;
}

Result<doc::Document> applyFeatureJson(const doc::Document& base, const std::string& id, Json fj, int insertIndex, bool replace) {
    std::string prefix;
    auto r = applyElementRecordAt(base, "features", fj, size_t(insertIndex), replace, &prefix);
    if (r) return r;
    Error e = r.error();
    if (e.code == "DOC_DANGLING_REF") {
        const std::string* ref = e.stringParam("id");
        return Error("API_ORDER_VIOLATION").with("id", id).with("ids", std::vector<std::string>{ref ? *ref : ""});
    }
    return recordError(e, prefix, RecordErrors::Schema);
}

Result<Json> featureJsonFromDefinition(const Json& def, const std::string& id, const std::string& name, bool suppressed) {
    if (!def.is_object()) return invalidDefinition("definition must be an object");
    if (!def.contains("type") || !def["type"].is_string()) return invalidDefinition("type required", "/type");
    for (const char* k : {"id", "name", "suppressed"})
        if (def.contains(k)) return invalidDefinition(std::string(k) + " not allowed", std::string("/") + k);
    Json fj = Json::object();
    fj["id"] = id;
    fj["type"] = def["type"];
    fj["name"] = name;
    fj["suppressed"] = suppressed;
    for (auto it = def.begin(); it != def.end(); ++it)
        if (it.key() != "type") fj[it.key()] = it.value();
    return fj;
}

Status assignSketch3dIds(doc::Document& d, Json& def, const Json* previous, std::map<std::string, std::string>* renamed) {
    std::set<std::string> keptEntities, keptConstraints;
    if (previous && previous->is_object()) {
        for (const auto& [list, kept] : {std::pair{"entities", &keptEntities}, std::pair{"constraints", &keptConstraints}})
            if (previous->contains(list) && (*previous)[list].is_array())
                for (const auto& item : (*previous)[list])
                    if (item.is_object() && item.contains("id") && item["id"].is_string()) kept->insert(item["id"].get<std::string>());
    }
    std::map<std::string, std::string> rename;
    if (def.contains("entities") && def["entities"].is_array())
        for (size_t i = 0; i < def["entities"].size(); ++i) {
            Json& e = def["entities"][i];
            const std::string path = "/entities/" + std::to_string(i) + "/id";
            if (!e.is_object() || !e.contains("id") || !e["id"].is_string()) return invalidDefinition("id required", path);
            const std::string id = e["id"].get<std::string>();
            if (rename.count(id)) return invalidDefinition("duplicate id", path);
            rename[id] = keptEntities.count(id) ? id : doc::allocate(d, doc::IdKind::Entity);
            e["id"] = rename[id];
        }
    if (renamed)
        for (const auto& [from, to] : rename)
            if (!keptEntities.count(from)) (*renamed)[from] = to;
    auto ref = [&](Json& v, const std::string& path) -> Status {
        if (!v.is_string()) return okStatus();
        const auto it = rename.find(v.get<std::string>());
        if (it == rename.end()) return invalidDefinition("unknown entity", path);
        v = it->second;
        return okStatus();
    };
    std::vector<Json> shared;
    if (def.contains("entities") && def["entities"].is_array()) {
        std::map<std::string, const Json*> points;
        for (const auto& e : def["entities"])
            if (e.is_object() && e.value("type", std::string()) == "point") points[e["id"].get<std::string>()] = &e;
        std::set<std::string> owned;
        Json out = Json::array();
        std::vector<Json> before;
        for (size_t i = 0; i < def["entities"].size(); ++i) {
            Json e = def["entities"][i];
            const std::string base = "/entities/" + std::to_string(i) + "/";
            const std::string curveId = e.value("id", std::string());
            const std::string original = [&] {
                for (const auto& [from, to] : rename)
                    if (to == curveId) return from;
                return curveId;
            }();
            before.clear();
            std::map<std::string, std::string> used;
            for (const char* k : {"p1", "p2", "center", "start", "end"}) {
                if (!e.contains(k)) continue;
                if (auto s = ref(e[k], base + k); !s) return s;
                if (!e[k].is_string()) continue;
                const std::string pt = e[k].get<std::string>();
                if (const auto [u, fresh] = used.emplace(pt, k); !fresh)
                    return invalidDefinition("one point for two points of a curve", base + k);
                if (!owned.insert(pt).second) {
                    const auto pi = points.find(pt);
                    if (pi == points.end()) continue;
                    Json np = *pi->second;
                    np.erase("construction");
                    np["id"] = doc::allocate(d, doc::IdKind::Entity);
                    const std::string cid = doc::allocate(d, doc::IdKind::Constraint);
                    shared.push_back(Json{{"id", cid}, {"type", "coincident"}, {"refs", {np["id"], pt}}});
                    if (renamed) {
                        (*renamed)[original + "." + k] = np["id"].get<std::string>();
                        (*renamed)[original + "." + k + ".coincident"] = cid;
                    }
                    e[k] = np["id"];
                    before.push_back(std::move(np));
                }
            }
            if (e.contains("poles") && e["poles"].is_array())
                for (size_t k = 0; k < e["poles"].size(); ++k)
                    if (auto s = ref(e["poles"][k], base + "poles/" + std::to_string(k)); !s) return s;
            for (auto& np : before) out.push_back(std::move(np));
            out.push_back(std::move(e));
        }
        def["entities"] = std::move(out);
    }
    if (def.contains("constraints") && def["constraints"].is_array())
        for (size_t i = 0; i < def["constraints"].size(); ++i) {
            Json& c = def["constraints"][i];
            if (!c.is_object()) continue;
            const std::string base = "/constraints/" + std::to_string(i) + "/";
            const bool keep = c.contains("id") && c["id"].is_string() && keptConstraints.count(c["id"].get<std::string>());
            if (!keep) {
                const std::string given = c.contains("id") && c["id"].is_string() ? c["id"].get<std::string>() : std::string();
                c["id"] = doc::allocate(d, doc::IdKind::Constraint);
                if (renamed && !given.empty()) (*renamed)[given] = c["id"].get<std::string>();
            }
            if (c.contains("refs") && c["refs"].is_array())
                for (size_t k = 0; k < c["refs"].size(); ++k)
                    if (auto s = ref(c["refs"][k], base + "refs/" + std::to_string(k)); !s) return s;
        }
    if (!shared.empty()) {
        if (!def.contains("constraints") || !def["constraints"].is_array()) def["constraints"] = Json::array();
        for (auto& c : shared) def["constraints"].push_back(std::move(c));
    }
    return okStatus();
}

doc::FeatureType featureTypeFromName(const std::string& t) {
    return doc::featureTypeFromName(t).value_or(doc::FeatureType::Sketch);
}

Status checkDefinitionRefs(const doc::Document& d, const Json& def, const std::string& featureId, int position) {
    std::vector<std::string> featureRefs;
    if (def.contains("type") && (def["type"] == "plane" || def["type"] == "axis" || def["type"] == "csys" || def["type"] == "point"))
        for (const auto& fr : doc::refGeomFeatureRefs(def)) featureRefs.push_back(fr.id);
    else {
        std::vector<doc::FeatureRefInDef> cs;
        doc::csysFeatureRefs(def, "", cs);
        for (const auto& fr : cs) featureRefs.push_back(fr.id);
    }
    if (def.contains("type") && (def["type"] == "pattern" || def["type"] == "mirror" || def["type"] == "draft" ||
                                 def["type"] == "sweep" || def["type"] == "loft" ||
                                 def["type"] == "hole" || def["type"] == "sheetWall" || def["type"] == "sheetBend" ||
                                 def["type"] == "sheetCut" || def["type"] == "rib" || def["type"] == "sheetForm" || def["type"] == "sketch3d"))
        for (const auto& fr : doc::patternFeatureRefs(def)) featureRefs.push_back(fr.id);
    if (def.value("type", std::string()) == "frame")
        for (const auto& fr : doc::frameFeatureRefs(def)) featureRefs.push_back(fr.id);
    for (const char* key : {"plane", "axis"})
        if (def.contains(key) && def[key].is_object() && def[key].contains("feature") && def[key]["feature"].is_string())
            featureRefs.push_back(def[key]["feature"]);
    if (def.value("type", std::string()) == "extrude" && def.contains("end") && def["end"].is_object() && def["end"].contains("to") &&
        def["end"]["to"].is_array())
        for (const auto& r : def["end"]["to"])
            if (r.is_object() && r.contains("feature") && r["feature"].is_string()) featureRefs.push_back(r["feature"]);
    for (const auto& id : featureRefs) {
        const int i = d.active().indexOf(id);
        if (i < 0) return notFound(id);
        if (i >= position) return Error("API_ORDER_VIOLATION").with("id", featureId).with("ids", std::vector<std::string>{id});
    }
    const DefRefs r = defRefs(def);
    if (!r.sketch.empty()) {
        const int si = d.active().indexOf(r.sketch);
        if (si < 0) return notFound(r.sketch);
        if (si >= position)
            return Error("API_ORDER_VIOLATION").with("id", featureId).with("ids", std::vector<std::string>{r.sketch});
        if (!r.sketchLine.empty()) {
            const auto* s = d.active().features()[si]->sketchData();
            if (s && !s->findEntity(r.sketchLine)) {
                bool elsewhere = false;
                for (const auto& f : d.active().features())
                    if (f->sketchData() && f->sketchData()->findEntity(r.sketchLine)) elsewhere = true;
                if (!elsewhere) return notFound(r.sketchLine);
            }
        }
    }
    return okStatus();
}

int insertionIndex(const doc::Element& el) {
    switch (el.rollback().kind) {
        case doc::Rollback::Kind::End: return static_cast<int>(el.features().size());
        case doc::Rollback::Kind::Start: return 0;
        case doc::Rollback::Kind::After: return el.indexOf(el.rollback().feature) + 1;
    }
    return static_cast<int>(el.features().size());
}

}
