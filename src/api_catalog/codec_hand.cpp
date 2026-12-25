// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_catalog/codec_hand.h"

#include "api_catalog/catalog.h"
#include "api_catalog/generated_types.h"

#include "base_util/base64.h"
#include "doc/document_io.h"
#include "regen/part_model.h"

#include <algorithm>
#include <map>
#include <set>

namespace construe::api::catalog {

std::string pointerToken(const std::string& key) {
    std::string out;
    for (char c : key) {
        if (c == '~') out += "~0";
        else if (c == '/') out += "~1";
        else out += c;
    }
    return out;
}

void fail(const std::string& path, const std::string& detail, const std::vector<std::string>& allowed) {
    throw DecodeError{path, detail, allowed};
}

namespace {
std::set<std::string>& recordsInSchema() {
    thread_local std::set<std::string> titles;
    return titles;
}
}

bool enterRecordSchema(const std::string& title) { return recordsInSchema().insert(title).second; }

void leaveRecordSchema(const std::string& title) { recordsInSchema().erase(title); }

const char* kindOf(const Json& j) {
    switch (j.type()) {
        case Json::value_t::null: return "null";
        case Json::value_t::boolean: return "boolean";
        case Json::value_t::string: return "string";
        case Json::value_t::array: return "array";
        case Json::value_t::object: return "object";
        case Json::value_t::number_integer:
        case Json::value_t::number_unsigned:
        case Json::value_t::number_float: return "number";
        default: return "value";
    }
}

namespace {

Json recordSchema(const char* title) {
    return {{"type", "object"}, {"title", title}, {"description", "the record of the document file (document.md)"}};
}

template <class F>
auto readRecord(const Json& j, const std::string& path, F&& read) {
    if (!j.is_object()) fail(path, std::string("expected object, got ") + kindOf(j));
    try {
        return read(j);
    } catch (const DecodeError&) {
        throw;
    } catch (const std::exception&) {
        fail(path, "not a record of the document file: a field of a wrong kind");
    }
}

[[noreturn]] void notAParameter(const std::string& path, const char* type) {
    fail(path, std::string(type) + " is not accepted as a parameter");
}

Json motionJson(const regen::Motion3& m) {
    return {{"rotation", catalog::encode<Eigen::Matrix3d>(m.R)}, {"translation", catalog::encode<Eigen::Vector3d>(m.t)}};
}

Json bodyIds(const regen::PartState& s) {
    Json out = Json::array();
    for (const auto& b : s.bodies) out.push_back(b.id);
    return out;
}

Json mateStatusJson(const regen::MateStatus& m) {
    Json messages = Json::array();
    if (m.error) messages.push_back(errorToJson(*m.error));
    if (m.warning) messages.push_back(errorToJson(*m.warning));
    Json j = {{"id", m.id}, {"status", m.error ? "error" : m.warning ? "warning" : "ok"}, {"messages", messages}};
    if (!m.name.empty()) j["name"] = m.name;
    return j;
}

Json summarySchema() {
    const Json transform = Codec<Transform3>::schema();
    return {{"type", "object"},
            {"properties",
             {{"instances", arrayOf<void>({{"type", "object"}, {"properties", {{"id", {{"type", "string"}}}, {"transform", transform}}}})},
              {"bodies", arrayOf<void>({{"type", "string"}})}}}};
}

}

Json errorToJson(const Error& e) {
    Json params = Json::object();
    for (const auto& [k, v] : e.params) {
        if (const auto* s = std::get_if<std::string>(&v)) params[k] = *s;
        else if (const auto* d = std::get_if<double>(&v)) params[k] = *d;
        else params[k] = std::get<std::vector<std::string>>(v);
    }
    Json out = {{"code", e.code}, {"params", params}};
    if (e.path) out["path"] = *e.path;
    return out;
}

Error errorFromJson(const Json& j, const std::string& path) {
    if (!j.is_object()) fail(path, std::string("expected object, got ") + kindOf(j));
    Error e(catalog::decode<std::string>(j.value("code", Json()), path + "/code"));
    if (j.contains("params")) {
        const Json& p = j["params"];
        if (!p.is_object()) fail(path + "/params", "expected object");
        for (auto it = p.begin(); it != p.end(); ++it) {
            const std::string at = path + "/params/" + pointerToken(it.key());
            if (it->is_string()) e.params[it.key()] = it->get<std::string>();
            else if (it->is_number()) e.params[it.key()] = it->get<double>();
            else if (it->is_array()) e.params[it.key()] = catalog::decode<std::vector<std::string>>(*it, at);
            else fail(at, "expected string, number or array of strings");
        }
    }
    for (auto it = j.begin(); it != j.end(); ++it)
        if (it.key() != "code" && it.key() != "params" && it.key() != "path")
            fail(path + "/" + pointerToken(it.key()), "unknown field " + it.key(), {"code", "params", "path"});
    if (j.contains("path") && !j["path"].is_null()) e.path = catalog::decode<std::string>(j["path"], path + "/path");
    return e;
}

Json Codec<Error>::encode(const Error& v) { return errorToJson(v); }
Error Codec<Error>::decode(const Json& j, const std::string& path) { return errorFromJson(j, path); }
Json Codec<Error>::schema() {
    return {{"type", "object"},
            {"title", "Error"},
            {"properties",
             {{"code", {{"type", "string"}}},
              {"params", {{"type", "object"}, {"additionalProperties", {{"anyOf", Json::array({Json{{"type", "string"}}, Json{{"type", "number"}}, arrayOf<void>({{"type", "string"}})})}}}}},
              {"path", {{"type", "string"}}}}},
            {"required", Json::array({"code"})}};
}

Json Codec<Unit>::encode(const Unit&) { return nullptr; }
Unit Codec<Unit>::decode(const Json&, const std::string&) { return {}; }
Json Codec<Unit>::schema() { return {{"type", "null"}}; }

Json Codec<StateRef>::encode(const StateRef& v) {
    switch (v.kind) {
        case StateRef::Kind::Initial: return "initial";
        case StateRef::Kind::Final: return "final";
        case StateRef::Kind::After: return {{"after", v.id}};
        case StateRef::Kind::Preview: return {{"preview", v.id}};
        case StateRef::Kind::PreviewTool: return {{"previewTool", v.id}};
        case StateRef::Kind::Flat: return v.id.empty() ? Json("flat") : Json{{"flat", v.id}};
    }
    return "final";
}
StateRef Codec<StateRef>::decode(const Json& j, const std::string& path) {
    auto r = StateRef::fromJson(j);
    if (!r) fail(path, "not a state reference (core-api.md §5.1): " + r.error().code);
    return *r;
}
Json Codec<StateRef>::schema() {
    return {{"title", "StateRef"},
            {"anyOf", Json::array({Json{{"enum", Json::array({"initial", "final", "flat"})}},
                                   Json{{"type", "object"}, {"properties", {{"after", {{"type", "string"}}}, {"preview", {{"type", "string"}}}, {"previewTool", {{"type", "string"}}}, {"flat", {{"type", "string"}}}}}}})}};
}

Json Codec<kernel::TessParams>::encode(const kernel::TessParams& v) { return {{"chordTol", v.chordTol}, {"angleTol", v.angleTol}}; }
kernel::TessParams Codec<kernel::TessParams>::decode(const Json& j, const std::string& path) {
    if (!j.is_object()) fail(path, std::string("expected object, got ") + kindOf(j));
    for (auto it = j.begin(); it != j.end(); ++it)
        if (it.key() != "chordTol" && it.key() != "angleTol")
            fail(path + "/" + pointerToken(it.key()), "unknown field " + it.key(), {"chordTol", "angleTol"});
    if (!j.contains("chordTol")) fail(path + "/chordTol", "missing required field");
    if (!j.contains("angleTol")) fail(path + "/angleTol", "missing required field");
    return kernel::TessParams(catalog::decode<double>(j["chordTol"], path + "/chordTol"), catalog::decode<double>(j["angleTol"], path + "/angleTol"));
}
Json Codec<kernel::TessParams>::schema() {
    return {{"type", "object"}, {"title", "kernel::TessParams"}, {"properties", {{"chordTol", {{"type", "number"}}}, {"angleTol", {{"type", "number"}}}}}, {"required", Json::array({"chordTol", "angleTol"})}};
}

Json Codec<doc::Document>::encode(const doc::Document& v) { return doc::documentToJsonValue(v); }
doc::Document Codec<doc::Document>::decode(const Json& j, const std::string& path) {
    if (!j.is_object()) fail(path, std::string("expected object, got ") + kindOf(j));
    auto r = doc::readDocumentJson(j);
    if (!r) fail(path + (r.error().path ? *r.error().path : std::string()), "not a document: " + r.error().code);
    return std::move(*r);
}
Json Codec<doc::Document>::schema() {
    Json s = recordSchema("doc::Document");
    s["examples"] = Json::array({doc::documentToJsonValue(doc::createNew("mm", "deg"))});
    return s;
}

Json Codec<doc::DocumentBox>::encode(const doc::DocumentBox& v) { return doc::documentToJsonValue(*v); }
doc::DocumentBox Codec<doc::DocumentBox>::decode(const Json& j, const std::string& path) {
    return doc::DocumentBox(Codec<doc::Document>::decode(j, path));
}
Json Codec<doc::DocumentBox>::schema() { return Codec<doc::Document>::schema(); }

Json Codec<doc::Element>::encode(const doc::Element& v) { return doc::elementToJsonValue(v); }
doc::Element Codec<doc::Element>::decode(const Json&, const std::string& path) { notAParameter(path, "doc::Element"); }
Json Codec<doc::Element>::schema() { return recordSchema("doc::Element"); }

Json Codec<doc::Feature>::encode(const doc::Feature& v) { return doc::featureToJsonValue(v); }
doc::Feature Codec<doc::Feature>::decode(const Json&, const std::string& path) { notAParameter(path, "doc::Feature"); }
Json Codec<doc::Feature>::schema() { return recordSchema("doc::Feature"); }

Json Codec<doc::SheetDimension>::encode(const doc::SheetDimension& v) { return doc::dimensionToJsonValue(v); }
doc::SheetDimension Codec<doc::SheetDimension>::decode(const Json& j, const std::string& path) {
    return readRecord(j, path, [](const Json& x) { return doc::dimensionFromJsonValue(x); });
}
Json Codec<doc::SheetDimension>::schema() { return recordSchema("doc::SheetDimension"); }

Json Codec<doc::SheetMark>::encode(const doc::SheetMark& v) { return doc::sheetMarkToJsonValue(v); }
doc::SheetMark Codec<doc::SheetMark>::decode(const Json& j, const std::string& path) {
    return readRecord(j, path, [](const Json& x) { return doc::sheetMarkFromJsonValue(x); });
}
Json Codec<doc::SheetMark>::schema() { return recordSchema("doc::SheetMark"); }

Json Codec<doc::SheetText>::encode(const doc::SheetText& v) { return doc::sheetTextToJsonValue(v); }
doc::SheetText Codec<doc::SheetText>::decode(const Json& j, const std::string& path) {
    return readRecord(j, path, [](const Json& x) { return doc::sheetTextFromJsonValue(x); });
}
Json Codec<doc::SheetText>::schema() { return recordSchema("doc::SheetText"); }

Json Codec<doc::SheetConstruction>::encode(const doc::SheetConstruction& v) { return doc::sheetConstructionToJsonValue(v); }
doc::SheetConstruction Codec<doc::SheetConstruction>::decode(const Json& j, const std::string& path) {
    return readRecord(j, path, [](const Json& x) { return doc::sheetConstructionFromJsonValue(x); });
}
Json Codec<doc::SheetConstruction>::schema() { return recordSchema("doc::SheetConstruction"); }

Json Codec<doc::Section>::encode(const doc::Section& v) { return doc::sectionToJsonValue(v); }
doc::Section Codec<doc::Section>::decode(const Json& j, const std::string& path) {
    return readRecord(j, path, [](const Json& x) { return doc::sectionFromJsonValue(x); });
}
Json Codec<doc::Section>::schema() { return recordSchema("doc::Section"); }

Json Codec<doc::Mate>::encode(const doc::Mate& v) { return doc::mateToJsonValue(v); }
doc::Mate Codec<doc::Mate>::decode(const Json& j, const std::string& path) {
    return readRecord(j, path, [](const Json& x) { return doc::mateFromJsonValue(x); });
}
Json Codec<doc::Mate>::schema() { return recordSchema("doc::Mate"); }

Json Codec<doc::InstancePattern>::encode(const doc::InstancePattern& v) { return doc::instancePatternToJsonValue(v); }
doc::InstancePattern Codec<doc::InstancePattern>::decode(const Json& j, const std::string& path) {
    return readRecord(j, path, [](const Json& x) { return doc::instancePatternFromJsonValue(x); });
}
Json Codec<doc::InstancePattern>::schema() { return recordSchema("doc::InstancePattern"); }

Json Codec<doc::DrawingView>::encode(const doc::DrawingView& v) { return doc::viewToJsonValue(v); }
doc::DrawingView Codec<doc::DrawingView>::decode(const Json& j, const std::string& path) {
    return readRecord(j, path, [](const Json& x) { return doc::viewFromJsonValue(x); });
}
Json Codec<doc::DrawingView>::schema() { return recordSchema("doc::DrawingView"); }

Json Codec<doc::Sheet>::encode(const doc::Sheet& v) { return doc::sheetToJsonValue(v); }
doc::Sheet Codec<doc::Sheet>::decode(const Json& j, const std::string& path) {
    return readRecord(j, path, [](const Json& x) { return doc::sheetFromJsonValue(x); });
}
Json Codec<doc::Sheet>::schema() { return recordSchema("doc::Sheet"); }

Json Codec<DocumentInfo>::encode(const DocumentInfo& v) {
    return {{"text", v.document ? doc::serialize(*v.document) : std::string()}, {"revision", v.revision}, {"modified", v.modified}};
}
Json Codec<DocumentInfo>::schema() {
    return {{"type", "object"},
            {"title", "api::DocumentInfo"},
            {"properties", {{"text", {{"type", "string"}}}, {"revision", {{"type", "integer"}}}, {"modified", {{"type", "boolean"}}}}}};
}

Json Codec<regen::PartResult>::encode(const regen::PartResult& v) {
    Json features = Json::array();
    for (const auto& [id, r] : v.featureStatus) {
        Json messages = Json::array();
        for (const auto& m : r.messages) messages.push_back({{"error", m.error}, {"message", errorToJson(m.e)}});
        features.push_back({{"id", id}, {"status", regen::featureStatusName(r.status)}, {"messages", messages}});
    }
    return {{"revision", v.revision}, {"features", features}, {"bodies", v.final ? bodyIds(*v.final) : Json::array()}};
}
Json Codec<regen::PartResult>::schema() {
    return {{"type", "object"},
            {"title", "regen::PartResult"},
            {"properties",
             {{"revision", {{"type", "integer"}}},
              {"features", arrayOf<void>({{"type", "object"}, {"properties", {{"id", {{"type", "string"}}}, {"status", {{"type", "string"}}}, {"messages", arrayOf<void>({{"type", "object"}, {"properties", {{"error", {{"type", "boolean"}}}, {"message", Codec<Error>::schema()}}}})}}}})},
              {"bodies", arrayOf<void>({{"type", "string"}})}}}};
}

Json Codec<regen::PartState>::encode(const regen::PartState& v) { return {{"bodies", bodyIds(v)}}; }
Json Codec<regen::PartState>::schema() {
    return {{"type", "object"}, {"title", "regen::PartState"}, {"properties", {{"bodies", arrayOf<void>({{"type", "string"}})}}}};
}

Json errorRecord(const Error& e) { return errorToJson(e); }

Json motionRecord(const regen::Motion3& m) { return motionJson(m); }

Json mateStatusRecord(const regen::MateStatus& m) { return mateStatusJson(m); }

Json assemblySummarySchema() {
    Json s = summarySchema();
    s["title"] = "regen::AssemblyState";
    const Json status = {{"type", "string"}, {"enum", {"ok", "warning", "error"}}};
    const Json messages = arrayOf<void>(Codec<Error>::schema());
    const Json mate = {{"type", "object"},
                       {"properties", {{"id", {{"type", "string"}}}, {"name", {{"type", "string"}}}, {"status", status}, {"messages", messages}}}};
    s["properties"]["mates"] = arrayOf<void>(mate);
    s["properties"]["nestedMates"] = arrayOf<void>(mate);
    s["properties"]["patterns"] = arrayOf<void>(
        {{"type", "object"},
         {"properties", {{"id", {{"type", "string"}}}, {"status", status}, {"messages", messages}, {"children", {{"type", "integer"}}}}}});
    return s;
}

Json featureStatusSchema() {
    return {{"type", "object"},
            {"title", "api::FeatureStatusInfo"},
            {"properties",
             {{"evaluated", {{"type", "boolean"}}},
              {"status", {{"anyOf", Json::array({{{"type", "string"}, {"enum", {"ok", "warning", "error", "suppressed", "rolledBack"}}}, {{"type", "null"}}})}}},
              {"messages", arrayOf<void>({{"type", "object"}, {"properties", {{"error", {{"type", "boolean"}}}, {"message", Codec<Error>::schema()}}}})}}}};
}

Json Codec<sketch::Underlay>::encode(const sketch::Underlay& v) {
    return {{"image", base64Encode(v.bytes)}, {"mime", v.mime}, {"origin", Json::array({v.x, v.y})}, {"width", v.width},
            {"opacity", v.opacity}, {"visible", v.visible}};
}

sketch::Underlay Codec<sketch::Underlay>::decode(const Json& j, const std::string& path) {
    if (!j.is_object()) fail(path, std::string("expected object, got ") + kindOf(j));
    static const std::vector<std::string> keys = {"image", "mime", "origin", "width", "opacity", "visible"};
    for (auto it = j.begin(); it != j.end(); ++it)
        if (std::find(keys.begin(), keys.end(), it.key()) == keys.end()) fail(path + "/" + pointerToken(it.key()), "unknown field " + it.key(), keys);
    sketch::Underlay u;
    if (!j.contains("image")) fail(path + "/image", "missing required key image", keys);
    auto bytes = base64Decode(catalog::decode<std::string>(j["image"], path + "/image"));
    if (!bytes) fail(path + "/image", "expected Base64 text");
    u.bytes = std::move(*bytes);
    if (j.contains("mime")) {
        u.mime = catalog::decode<std::string>(j["mime"], path + "/mime");
    } else {
        for (const char* m : {"image/png", "image/jpeg"})
            if (sketch::underlayBytesMatch(m, u.bytes)) u.mime = m;
    }
    if (j.contains("origin")) {
        const auto o = catalog::decode<std::array<double, 2>>(j["origin"], path + "/origin");
        u.x = o[0];
        u.y = o[1];
    }
    if (!j.contains("width")) fail(path + "/width", "missing required key width", keys);
    u.width = catalog::decode<double>(j["width"], path + "/width");
    if (j.contains("opacity")) u.opacity = catalog::decode<double>(j["opacity"], path + "/opacity");
    if (j.contains("visible")) u.visible = catalog::decode<bool>(j["visible"], path + "/visible");
    return u;
}

Json Codec<sketch::Underlay>::schema() {
    return {{"type", "object"},
            {"title", "sketch::Underlay"},
            {"additionalProperties", false},
            {"required", Json::array({"image", "width"})},
            {"properties",
             {{"image", {{"type", "string"}, {"contentEncoding", "base64"}, {"description", "the PNG or JPEG file, Base64"}}},
              {"mime", {{"enum", Json::array({"image/png", "image/jpeg"})}, {"description", "the type of the image; none — by its signature"}}},
              {"origin", {{"type", "array"}, {"prefixItems", Json::array({{{"type", "number"}}, {{"type", "number"}}})}, {"minItems", 2}, {"maxItems", 2},
                          {"description", "the lower left corner in the sketch, mm; none — [0, 0]"}}},
              {"width", {{"type", "number"}, {"exclusiveMinimum", 0}, {"description", "the width in the sketch, mm; the height follows the aspect of the image"}}},
              {"opacity", {{"type", "number"}, {"exclusiveMinimum", 0}, {"maximum", 1}, {"description", "none — 0.5"}}},
              {"visible", {{"type", "boolean"}, {"description", "none — true"}}}}}};
}

namespace {

const char* curveKindName(kernel::Curve2::Kind k) {
    switch (k) {
        case kernel::Curve2::Kind::Point: return "Point";
        case kernel::Curve2::Kind::Line: return "Line";
        case kernel::Curve2::Kind::Arc: return "Arc";
        case kernel::Curve2::Kind::Circle: return "Circle";
        case kernel::Curve2::Kind::Spline: return "Spline";
        case kernel::Curve2::Kind::Ellipse: return "Ellipse";
        case kernel::Curve2::Kind::EllipseArc: return "EllipseArc";
    }
    return "Point";
}

const std::vector<std::pair<kernel::Curve2::Kind, std::vector<std::string>>>& curveKinds() {
    using K = kernel::Curve2::Kind;
    static const std::vector<std::pair<K, std::vector<std::string>>> kinds = {
        {K::Point, {"p"}},
        {K::Line, {"p1", "p2"}},
        {K::Arc, {"center", "radius", "start", "end"}},
        {K::Circle, {"center", "radius"}},
        {K::Spline, {"p1", "p2", "spline"}},
        {K::Ellipse, {"center", "radius", "minor", "angle"}},
        {K::EllipseArc, {"center", "radius", "minor", "angle", "start", "end"}}};
    return kinds;
}

}

Json Codec<kernel::Curve2>::encode(const kernel::Curve2& v) {
    Json out = {{"kind", curveKindName(v.kind)}};
    for (const auto& [kind, fields] : curveKinds()) {
        if (kind != v.kind) continue;
        for (const auto& f : fields) {
            if (f == "p") out[f] = catalog::encode<Point2>(v.p);
            else if (f == "p1") out[f] = catalog::encode<Point2>(v.p1);
            else if (f == "p2") out[f] = catalog::encode<Point2>(v.p2);
            else if (f == "center") out[f] = catalog::encode<Point2>(v.center);
            else if (f == "start") out[f] = catalog::encode<Point2>(v.start);
            else if (f == "end") out[f] = catalog::encode<Point2>(v.end);
            else if (f == "radius") out[f] = v.radius;
            else if (f == "minor") out[f] = v.minor;
            else if (f == "angle") out[f] = v.angle;
            else if (f == "spline") out[f] = catalog::encode<spline::Curve>(v.spline);
        }
    }
    return out;
}

kernel::Curve2 Codec<kernel::Curve2>::decode(const Json& j, const std::string& path) {
    if (!j.is_object()) fail(path, std::string("expected object, got ") + kindOf(j));
    kernel::Curve2 v;
    std::vector<std::string> kinds;
    const std::vector<std::string>* fields = nullptr;
    const std::string kind = j.contains("kind") && j["kind"].is_string() ? j["kind"].get<std::string>() : std::string();
    for (const auto& [k, f] : curveKinds()) {
        kinds.push_back(curveKindName(k));
        if (kind == curveKindName(k)) v.kind = k, fields = &f;
    }
    if (!fields) fail(path + "/kind", "expected one of the kinds", kinds);
    for (auto it = j.begin(); it != j.end(); ++it) {
        const std::string& f = it.key();
        const std::string at = path + "/" + pointerToken(f);
        if (f == "kind") continue;
        if (std::find(fields->begin(), fields->end(), f) == fields->end()) fail(at, "unknown field " + f, *fields);
        if (f == "p") v.p = catalog::decode<Point2>(it.value(), at);
        else if (f == "p1") v.p1 = catalog::decode<Point2>(it.value(), at);
        else if (f == "p2") v.p2 = catalog::decode<Point2>(it.value(), at);
        else if (f == "center") v.center = catalog::decode<Point2>(it.value(), at);
        else if (f == "start") v.start = catalog::decode<Point2>(it.value(), at);
        else if (f == "end") v.end = catalog::decode<Point2>(it.value(), at);
        else if (f == "radius") v.radius = catalog::decode<double>(it.value(), at);
        else if (f == "minor") v.minor = catalog::decode<double>(it.value(), at);
        else if (f == "angle") v.angle = catalog::decode<double>(it.value(), at);
        else if (f == "spline") v.spline = catalog::decode<spline::Curve>(it.value(), at);
    }
    return v;
}

Json Codec<kernel::Curve2>::schema() {
    const Json point = schemaOf<Point2>();
    const std::map<std::string, Json> field = {
        {"p", point},
        {"p1", point},
        {"p2", point},
        {"center", point},
        {"start", point},
        {"end", point},
        {"radius", {{"type", "number"}, {"description", "mm; of an ellipse — the semi-axis along angle"}}},
        {"minor", {{"type", "number"}, {"description", "the other semi-axis of the ellipse, mm"}}},
        {"angle", {{"type", "number"}, {"description", "the direction of the semi-axis radius, rad"}}},
        {"spline", schemaOf<spline::Curve>()}};
    Json variants = Json::array();
    for (const auto& [k, fields] : curveKinds()) {
        Json props = {{"kind", {{"const", curveKindName(k)}}}};
        Json required = Json::array({"kind"});
        for (const auto& f : fields) {
            props[f] = field.at(f);
            required.push_back(f);
        }
        variants.push_back({{"type", "object"}, {"additionalProperties", false}, {"required", required}, {"properties", props}});
    }
    return {{"title", "kernel::Curve2"},
            {"description", "a plane curve in the coordinates of its plane, mm (an arc counterclockwise from start to end)"},
            {"oneOf", variants}};
}

}
