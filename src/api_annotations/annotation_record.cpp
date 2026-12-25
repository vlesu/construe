// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_annotations/annotation_record.h"

#include "api/errors.h"
#include "doc/document_io.h"

#include <algorithm>
#include <cstdint>

namespace construe::api_annotations {

namespace {

Json activeElementTree(const doc::Document& d) {
    if (!d.unknownFields().empty()) return doc::documentToJsonValue(d)["elements"][size_t(d.activeIndex())];
    return doc::elementToJsonValue(d.active());
}

}

Result<doc::Document> applyElementRecord(const doc::Document& base, const std::string& collection, const Json& record,
                                         bool replace, std::string* recordPath) {
    Json el = activeElementTree(base);
    if (!el.contains(collection) || el[collection].is_null()) el[collection] = Json::array();
    Json& rs = el[collection];
    size_t idx = rs.size();
    bool found = false;
    if (replace && record.contains("id"))
        for (size_t i = 0; i < rs.size(); ++i)
            if (rs[i]["id"] == record["id"]) idx = i, found = true;
    if (found) rs[idx] = record;
    else rs.insert(rs.begin() + std::ptrdiff_t(idx), record);
    const int ei = base.activeIndex();
    if (recordPath) *recordPath = "/elements/" + std::to_string(ei) + "/" + collection + "/" + std::to_string(idx);
    auto r = doc::replaceElementJson(base, size_t(ei), el, collection, idx);
    if (!r) return r.error();
    r->activeElement() = base.activeElement();
    return r;
}

Error recordError(const Error& e, const std::string& recordPath) {
    const bool schema = e.code == "DOC_SCHEMA";
    std::string path = api::schemaPathIn(e, recordPath);
    std::string field;
    const std::string* given = e.stringParam("name");
    const std::string* detail = e.stringParam("detail");
    const bool atKey = given && path.size() > given->size() &&
                       path.compare(path.size() - given->size() - 1, std::string::npos, "/" + *given) == 0;
    const bool keyRule = schema && given && detail && path.size() > 1 && !atKey &&
                         (*detail == "missing required key" || detail->rfind("only with ", 0) == 0 ||
                          detail->rfind("exactly one of ", 0) == 0);
    if (keyRule) field = *given;
    else if (path.size() > 1) field = path.substr(1, path.find('/', 1) == std::string::npos ? std::string::npos : path.find('/', 1) - 1);
    else if (given) field = *given;
    if (path.empty() && !field.empty()) path = "/" + field;
    if (schema && given && path != "/" + *given && detail && *detail == "unknown key") {
        path += "/";
        for (char c : *given) path += c == '~' ? std::string("~0") : c == '/' ? std::string("~1") : std::string(1, c);
    }
    Error out = api::invalidDefinition(detail ? *detail : schema ? std::string("invalid value") : e.code, path);
    if (!field.empty()) out.with("name", field);
    if (const auto it = e.params.find("allowed"); it != e.params.end()) out.params["allowed"] = it->second;
    return out;
}

}
