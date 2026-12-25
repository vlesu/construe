// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_freeform/record_edit.h"

#include "doc/document_io.h"

#include <algorithm>
#include <vector>

namespace construe::api_freeform {

namespace {

Error invalidDefinition(const std::string& detail, const std::string& path = {}) {
    Error e("API_INVALID_DEFINITION");
    e.with("detail", detail);
    if (!path.empty()) e.at(path);
    return e;
}

Error recordError(const Error& e, const std::string& recordPath) {
    if (e.code != "DOC_SCHEMA") {
        Error out = e;
        out.path.reset();
        return out;
    }
    const std::string p = e.path.value_or("");
    std::string path = p.rfind(recordPath, 0) == 0 ? p.substr(recordPath.size()) : std::string();
    std::string field;
    const std::string* given = e.stringParam("name");
    const std::string* detail = e.stringParam("detail");
    const bool atKey = given && path.size() > given->size() &&
                       path.compare(path.size() - given->size() - 1, std::string::npos, "/" + *given) == 0;
    const bool keyRule = given && detail && path.size() > 1 && !atKey &&
                         (*detail == "missing required key" || detail->rfind("only with ", 0) == 0 ||
                          detail->rfind("exactly one of ", 0) == 0);
    if (keyRule) field = *given;
    else if (path.size() > 1) field = path.substr(1, path.find('/', 1) == std::string::npos ? std::string::npos : path.find('/', 1) - 1);
    else if (given) field = *given;
    if (path.empty() && !field.empty()) path = "/" + field;
    if (given && path != "/" + *given && detail && *detail == "unknown key") {
        path += "/";
        for (char c : *given) path += c == '~' ? std::string("~0") : c == '/' ? std::string("~1") : std::string(1, c);
    }
    Error out = invalidDefinition(detail ? *detail : std::string("invalid value"), path);
    if (!field.empty()) out.with("name", field);
    if (const auto it = e.params.find("allowed"); it != e.params.end()) out.params["allowed"] = it->second;
    return out;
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

Result<Json> featureRecord(const Json& def, const std::string& id, const std::string& name, bool suppressed) {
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

Result<doc::Document> applyFeatureRecord(const doc::Document& base, const std::string& id, const Json& fj, int index, bool replace) {
    const int ei = base.activeIndex();
    Json el = base.unknownFields().empty() ? doc::elementToJsonValue(base.active())
                                         : doc::documentToJsonValue(base)["elements"][size_t(ei)];
    if (!el.contains("features") || el["features"].is_null()) el["features"] = Json::array();
    Json& rs = el["features"];
    const size_t idx = std::min(size_t(std::max(index, 0)), rs.size());
    if (replace && idx < rs.size()) rs[idx] = fj;
    else rs.insert(rs.begin() + std::ptrdiff_t(idx), fj);
    auto r = doc::replaceElementJson(base, size_t(ei), el, "features", idx);
    if (!r) {
        const Error& e = r.error();
        if (e.code == "DOC_DANGLING_REF") {
            const std::string* ref = e.stringParam("id");
            return Error("API_ORDER_VIOLATION").with("id", id).with("ids", std::vector<std::string>{ref ? *ref : ""});
        }
        return recordError(e, "/elements/" + std::to_string(ei) + "/features/" + std::to_string(idx));
    }
    r->activeElement() = base.activeElement();
    return r;
}

}
