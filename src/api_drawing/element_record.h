// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/errors.h"
#include "base_error/error.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/unknown_fields.h"

#include <algorithm>
#include <cstdint>
#include <functional>
#include <string>

namespace construe::api_drawing {

using namespace construe::api;

using Json = construe::Json;

inline Json activeElementTree(const doc::Document& d) {
    if (!d.unknownFields().empty()) return doc::documentToJsonValue(d)["elements"][size_t(d.activeIndex())];
    return doc::elementToJsonValue(d.active());
}

inline Result<doc::Document> applyElementRecordInto(const doc::Document& base, Json el, const std::string& collection,
                                                    const Json& record, size_t index, bool replace, std::string* recordPath) {
    const int ei = base.activeIndex();
    if (!el.contains(collection) || el[collection].is_null()) el[collection] = Json::array();
    Json& rs = el[collection];
    const size_t idx = std::min(index, rs.size());
    if (replace && idx < rs.size()) rs[idx] = record;
    else rs.insert(rs.begin() + std::ptrdiff_t(idx), record);
    if (recordPath) *recordPath = "/elements/" + std::to_string(ei) + "/" + collection + "/" + std::to_string(idx);
    auto r = doc::replaceElementJson(base, size_t(ei), el, collection, idx);
    if (!r) return r.error();
    r->activeElement() = base.activeElement();
    return r;
}

inline Result<doc::Document> applyElementRecordAt(const doc::Document& base, const std::string& collection, const Json& record,
                                                  size_t index, bool replace, std::string* recordPath = nullptr) {
    return applyElementRecordInto(base, activeElementTree(base), collection, record, index, replace, recordPath);
}

inline Result<doc::Document> applyElementRecord(const doc::Document& base, const std::string& collection, const Json& record,
                                                bool replace, std::string* recordPath = nullptr) {
    size_t idx = SIZE_MAX;
    Json el = activeElementTree(base);
    if (replace && record.contains("id") && el.contains(collection) && el[collection].is_array())
        for (size_t i = 0; i < el[collection].size(); ++i)
            if (el[collection][i]["id"] == record["id"]) idx = i;
    return applyElementRecordInto(base, std::move(el), collection, record, idx, idx != SIZE_MAX, recordPath);
}

enum class RecordErrors { Schema, All };
inline Error recordError(const Error& e, const std::string& recordPath, RecordErrors mode) {
    const bool schema = e.code == "DOC_SCHEMA";
    if (!schema && mode == RecordErrors::Schema) {
        Error out = e;
        out.path.reset();
        return out;
    }
    std::string path = schemaPathIn(e, recordPath);
    std::string field;
    const std::string* given = e.stringParam("name");
    const std::string* detail = e.stringParam("detail");
    const bool atKey = given && path.size() > given->size() && path.compare(path.size() - given->size() - 1, std::string::npos, "/" + *given) == 0;
    const bool keyRule = schema && given && detail && path.size() > 1 && !atKey &&
                         (*detail == "missing required key" || detail->rfind("only with ", 0) == 0 || detail->rfind("exactly one of ", 0) == 0);
    if (keyRule) field = *given;
    else if (path.size() > 1) field = path.substr(1, path.find('/', 1) == std::string::npos ? std::string::npos : path.find('/', 1) - 1);
    else if (given) field = *given;
    if (path.empty() && !field.empty()) path = "/" + field;
    if (const std::string* name = e.stringParam("name"); schema && name && path != "/" + *name && e.stringParam("detail") &&
                                                         *e.stringParam("detail") == "unknown key") {
        path += "/";
        for (char c : *name) path += c == '~' ? std::string("~0") : c == '/' ? std::string("~1") : std::string(1, c);
    }
    Error out = invalidDefinition(detail ? *detail : schema ? std::string("invalid value") : e.code, path);
    if (!field.empty()) out.with("name", field);
    if (const auto it = e.params.find("allowed"); it != e.params.end()) out.params["allowed"] = it->second;
    return out;
}

inline Result<doc::Document> applyElementFields(const doc::Document& base, const std::function<void(Json&)>& edit) {
    Json el = activeElementTree(base);
    const int ei = base.activeIndex();
    edit(el);
    auto r = doc::replaceElementJson(base, size_t(ei), el);
    if (!r) return recordError(r.error(), "/elements/" + std::to_string(ei), RecordErrors::Schema);
    r->activeElement() = base.activeElement();
    return r;
}

}
