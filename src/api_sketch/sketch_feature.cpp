// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_sketch/sketch_feature.h"

#include "api/errors.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"

#include <algorithm>
#include <cstdint>

namespace construe::api_sketch {

using api::invalidDefinition;
using api::notFound;

namespace {

bool substituteAux(Json& j, const std::vector<std::string>& ids) {
    if (j.is_object()) {
        if (j.size() == 1 && j.contains("aux")) {
            if (!j["aux"].is_number_integer() || j["aux"].get<long long>() < 0 || j["aux"].get<size_t>() >= ids.size()) return false;
            j = Json{{"feature", ids[j["aux"].get<size_t>()]}};
            return true;
        }
        for (auto it = j.begin(); it != j.end(); ++it)
            if (!substituteAux(it.value(), ids)) return false;
    } else if (j.is_array()) {
        for (auto& x : j)
            if (!substituteAux(x, ids)) return false;
    }
    return true;
}

}

int insertionIndex(const doc::Element& el) {
    switch (el.rollback().kind) {
        case doc::Rollback::Kind::End: return static_cast<int>(el.features().size());
        case doc::Rollback::Kind::Start: return 0;
        case doc::Rollback::Kind::After: return el.indexOf(el.rollback().feature) + 1;
    }
    return static_cast<int>(el.features().size());
}

namespace {

Status checkRefs(const doc::Document& d, const Json& def, const std::string& featureId, int position) {
    std::vector<std::string> refs;
    if (def.value("type", std::string()) != "sketch")
        for (const auto& fr : doc::refGeomFeatureRefs(def)) refs.push_back(fr.id);
    std::vector<doc::FeatureRefInDef> cs;
    doc::csysFeatureRefs(def, "", cs);
    for (const auto& fr : cs) refs.push_back(fr.id);
    for (const char* key : {"plane", "axis"})
        if (def.contains(key) && def[key].is_object() && def[key].contains("feature") && def[key]["feature"].is_string())
            refs.push_back(def[key]["feature"]);
    for (const auto& id : refs) {
        const int i = d.active().indexOf(id);
        if (i < 0) return notFound(id);
        if (i >= position) return Error("API_ORDER_VIOLATION").with("id", featureId).with("ids", std::vector<std::string>{id});
    }
    return okStatus();
}

Error recordError(const Error& e, const std::string& id, const std::string& recordPath) {
    if (e.code == "DOC_DANGLING_REF") {
        const std::string* ref = e.stringParam("id");
        return Error("API_ORDER_VIOLATION").with("id", id).with("ids", std::vector<std::string>{ref ? *ref : ""});
    }
    if (e.code != "DOC_SCHEMA") {
        Error out = e;
        out.path.reset();
        return out;
    }
    std::string path = api::schemaPathIn(e, recordPath);
    const std::string* detail = e.stringParam("detail");
    Error out = invalidDefinition(detail ? *detail : std::string("invalid value"), path);
    if (path.size() > 1) out.with("name", path.substr(1, path.find('/', 1) == std::string::npos ? std::string::npos : path.find('/', 1) - 1));
    return out;
}

Result<doc::Document> putRecord(const doc::Document& d, const std::string& id, const Json& fj, int index, bool replace) {
    const int ei = d.activeIndex();
    Json el = d.unknownFields().empty() ? doc::elementToJsonValue(d.active()) : doc::documentToJsonValue(d)["elements"][size_t(ei)];
    if (!el.contains("features") || el["features"].is_null()) el["features"] = Json::array();
    Json& rs = el["features"];
    const size_t idx = std::min(size_t(index), rs.size());
    if (replace && idx < rs.size()) rs[idx] = fj;
    else rs.insert(rs.begin() + std::ptrdiff_t(idx), fj);
    const std::string recordPath = "/elements/" + std::to_string(ei) + "/features/" + std::to_string(idx);
    auto r = doc::replaceElementJson(d, size_t(ei), el, "features", idx);
    if (!r) return recordError(r.error(), id, recordPath);
    r->activeElement() = d.activeElement();
    return r;
}

Json featureRecord(const Json& def, const std::string& id, const std::string& name) {
    Json fj = def;
    fj["id"] = id;
    fj["name"] = name;
    fj["suppressed"] = false;
    return fj;
}

}

Result<doc::Document> applyFeatureJson(const doc::Document& d, const std::string& id, const Json& fj, int index, bool replace) {
    return putRecord(d, id, fj, index, replace);
}

Result<std::pair<doc::Document, std::string>> insertSketchFeature(const doc::Document& d, const Json& plane,
                                                                  const std::vector<Json>& aux) {
    doc::Document nd = d;
    std::vector<std::string> auxIds;
    for (size_t i = 0; i < aux.size(); ++i) auxIds.push_back(doc::allocate(nd, doc::IdKind::Feature));
    Json def = Json::object();
    def["type"] = "sketch";
    def["plane"] = plane;
    def["entities"] = Json::array();
    def["constraints"] = Json::array();
    if (!substituteAux(def, auxIds)) return invalidDefinition("aux index", "/aux");
    int pos = insertionIndex(nd.active());
    const bool markerAtEnd = nd.active().rollback().kind == doc::Rollback::Kind::End;
    const std::string id = doc::allocate(nd, doc::IdKind::Feature);
    for (size_t i = 0; i < aux.size(); ++i) {
        Json ad = aux[i];
        if (!ad.is_object() || !ad.contains("type") || (ad["type"] != "plane" && ad["type"] != "axis"))
            return invalidDefinition("aux type", "/aux/" + std::to_string(i) + "/type");
        if (!substituteAux(ad, auxIds)) return invalidDefinition("aux index", "/aux/" + std::to_string(i));
        for (const char* k : {"id", "name", "suppressed"})
            if (ad.contains(k)) return invalidDefinition(std::string(k) + " not allowed", std::string("/") + k);
        ad["owner"] = id;
        const auto type = ad["type"] == "plane" ? doc::FeatureType::Plane : doc::FeatureType::Axis;
        const std::string name = doc::defaultFeatureName(nd.active(), type, std::string());
        if (auto s = checkRefs(nd, ad, auxIds[i], pos + int(i)); !s) return s.error();
        auto r = putRecord(nd, auxIds[i], featureRecord(ad, auxIds[i], name), pos + int(i), false);
        if (!r) return r.error();
        nd = std::move(*r);
    }
    pos += int(aux.size());
    const std::string name = doc::defaultFeatureName(nd.active(), doc::FeatureType::Sketch, std::string());
    if (auto s = checkRefs(nd, def, id, pos); !s) return s.error();
    auto r = putRecord(nd, id, featureRecord(def, id, name), pos, false);
    if (!r) return r.error();
    if (!markerAtEnd) r->active().rollback() = {doc::Rollback::Kind::After, id};
    return std::make_pair(std::move(*r), id);
}

doc::Document replaceFeature(doc::Document d, const doc::Feature& f) {
    for (auto& p : d.active().features())
        if (p->id() == f.id()) p = std::make_shared<doc::Feature>(f);
    return d;
}

}
