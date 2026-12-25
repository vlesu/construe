// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_sheet/host.h"

#include "doc/document_io.h"
#include "regen/results.h"

#include <algorithm>
#include <utility>

namespace construe::api {

SheetHost::SheetHost(Session& s) : h_(s) {}

const doc::Document& SheetHost::doc() const {
    auto d = h_.document();
    if (held_.empty() || held_.back() != d) held_.push_back(std::move(d));
    return *held_.back();
}

const kernel::Kernel& SheetHost::kernel() const { return h_.kernel(); }

uint64_t SheetHost::revision() const { return h_.revision(); }

std::optional<std::string> SheetHost::openSketch() const { return h_.editContext().sketch; }

Status SheetHost::checkNoDrag() const { return h_.checkNoDrag(); }

std::string SheetHost::selfPath() const { return h_.selfPath(); }

const regen::LinkMap& SheetHost::links() const { return h_.links(); }

Status SheetHost::requireAssembly() const {
    const doc::Element& a = doc().active();
    if (!a.isAssembly()) return sheet_detail::notAssembly(a.id());
    return okStatus();
}

Status SheetHost::requireFeatureHost() const {
    const doc::Element& a = doc().active();
    if (a.isBody() || a.isDrawing() || a.isSpecification()) return sheet_detail::notPart(a.id());
    return okStatus();
}

PartResultPtr SheetHost::regenResult() const { return h_.result(); }

regen::AssemblyPtr SheetHost::assembly() const {
    const auto r = h_.result();
    if (!r || !doc().active().isAssembly()) return nullptr;
    return r->assembly;
}

regen::StatePtr SheetHost::assemblyVirtual() const {
    const auto r = h_.result();
    if (!r || !r->assembly || !doc().active().isAssembly()) return nullptr;
    return r->final;
}

Result<doc::Document> SheetHost::exportDocument(const std::string& element) const { return h_.exportDocument(element); }

Result<PartResultPtr> SheetHost::elementResult(const doc::Document& d) const { return h_.elementResult(d); }

void SheetHost::placeNewInstance(const doc::Element& el, doc::Instance& in, const std::string& base,
                                 const std::optional<std::array<double, 3>>& position) const {
    h_.placeNewInstance(el, in, base, position);
}

Result<std::string> SheetHost::addPointsConnection(doc::Document& nd, const regen::PartState& state, const std::string& packageId,
                                                   const Json& inputs, const Json& choices) const {
    return h_.addPointsConnection(nd, state, packageId, inputs, choices);
}

void SheetHost::materializeConnections(doc::Document& nd, const std::vector<std::string>& connections) const {
    h_.materializeConnections(nd, connections);
}

Status SheetHost::commit(doc::Document nd, const std::string& labelKey, std::vector<std::string> touched,
                         const std::string& subject, bool changed, const std::string& labelName) {
    CommitOptions o;
    o.subject = subject;
    o.labelName = labelName;
    o.touchedSketches = std::move(touched);
    o.changed = changed;
    return h_.commit(std::move(nd), labelKey, o);
}

namespace sheet_detail {

Error apiError(const char* code) { return Error(code); }
Error notFound(const std::string& id) { return Error("API_NOT_FOUND").with("id", id); }
Error badArg(const std::string& name) { return Error("API_INVALID_ARGUMENT").with("name", name); }
Error notPart(const std::string& id) { return Error("API_NOT_PART").with("id", id); }
Error notAssembly(const std::string& id) { return Error("API_NOT_ASSEMBLY").with("id", id); }
Error invalidDefinition(const std::string& detail, const std::string& path) {
    Error e("API_INVALID_DEFINITION");
    e.with("detail", detail);
    if (!path.empty()) e.at(path);
    return e;
}

namespace {

Json activeElementTree(const doc::Document& d) {
    if (!d.unknownFields().empty()) return doc::documentToJsonValue(d)["elements"][size_t(d.activeIndex())];
    return doc::elementToJsonValue(d.active());
}

Result<doc::Document> applyRecordInto(const doc::Document& base, Json el, const std::string& collection, const Json& record,
                                      size_t index, bool replace, std::string* recordPath) {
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

std::string schemaPathIn(const Error& e, const std::string& prefix) {
    const std::string p = e.path.value_or("");
    return p.rfind(prefix, 0) == 0 ? p.substr(prefix.size()) : std::string();
}

}

Error recordError(const Error& e, const std::string& recordPath, RecordErrors mode) {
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
    const bool atKey = given && path.size() > given->size() &&
                       path.compare(path.size() - given->size() - 1, std::string::npos, "/" + *given) == 0;
    const bool keyRule = schema && given && detail && path.size() > 1 && !atKey &&
                         (*detail == "missing required key" || detail->rfind("only with ", 0) == 0 ||
                          detail->rfind("exactly one of ", 0) == 0);
    if (keyRule) field = *given;
    else if (path.size() > 1)
        field = path.substr(1, path.find('/', 1) == std::string::npos ? std::string::npos : path.find('/', 1) - 1);
    else if (given) field = *given;
    if (path.empty() && !field.empty()) path = "/" + field;
    if (const std::string* name = e.stringParam("name");
        schema && name && path != "/" + *name && e.stringParam("detail") && *e.stringParam("detail") == "unknown key") {
        path += "/";
        for (char c : *name) path += c == '~' ? std::string("~0") : c == '/' ? std::string("~1") : std::string(1, c);
    }
    Error out = invalidDefinition(detail ? *detail : schema ? std::string("invalid value") : e.code, path);
    if (!field.empty()) out.with("name", field);
    if (const auto it = e.params.find("allowed"); it != e.params.end()) out.params["allowed"] = it->second;
    return out;
}

Result<doc::Document> applyElementRecord(const doc::Document& base, const std::string& collection, const Json& record,
                                         bool replace, std::string* recordPath) {
    size_t idx = SIZE_MAX;
    Json el = activeElementTree(base);
    if (replace && record.contains("id") && el.contains(collection) && el[collection].is_array())
        for (size_t i = 0; i < el[collection].size(); ++i)
            if (el[collection][i]["id"] == record["id"]) idx = i;
    return applyRecordInto(base, std::move(el), collection, record, idx, idx != SIZE_MAX, recordPath);
}

}

}
