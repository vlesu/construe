// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "doc/schema_ops.h"
#include "doc/document.h"

#include "base_util/number_format.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>
#include <regex>
#include <set>
#include <vector>

namespace construe::doc {

namespace {

const unsigned char kSchemaData[] = {
#include "doc/schema_data.inc"
};

const std::regex& compiledPattern(const std::string& pattern) {
    static std::mutex mu;
    static std::map<std::string, std::regex> cache;
    std::lock_guard<std::mutex> lock(mu);
    auto it = cache.find(pattern);
    if (it == cache.end()) it = cache.emplace(pattern, std::regex(pattern, std::regex::ECMAScript)).first;
    return it->second;
}

size_t codePoints(const std::string& s) {
    size_t n = 0;
    for (unsigned char c : s)
        if ((c & 0xC0) != 0x80) ++n;
    return n;
}

bool jsonEqual(const Json& a, const Json& b) {
    if (a.is_number() && b.is_number()) return a.get<double>() == b.get<double>();
    return a == b;
}

Error schemaError(const std::string& path, const std::string& detail, const std::string& name = {}) {
    Error e("DOC_SCHEMA");
    e.at(path.empty() ? "" : path);
    e.with("detail", detail);
    if (!name.empty()) e.with("name", name);
    return e;
}

std::string allowedText(const Json& v) { return v.is_string() ? v.get<std::string>() : v.dump(); }

Error withAllowed(Error e, std::vector<std::string> allowed) {
    if (!allowed.empty()) e.with("allowed", std::move(allowed));
    return e;
}

bool typeOk(const std::string& t, const Json& v) {
    if (t == "object") return v.is_object();
    if (t == "array") return v.is_array();
    if (t == "string") return v.is_string();
    if (t == "boolean") return v.is_boolean();
    if (t == "null") return v.is_null();
    if (t == "number") return v.is_number();
    if (t == "integer") {
        if (!v.is_number()) return false;
        const double d = v.get<double>();
        return std::isfinite(d) && std::floor(d) == d;
    }
    return false;
}

bool isKeyChoice(const Json& s, const char* key) {
    if (!s.contains(key) || !s[key].is_array() || s[key].empty()) return false;
    for (const auto& v : s[key]) {
        if (!v.is_object() || !v.contains("required") || !v["required"].is_array() || v["required"].empty()) return false;
        for (auto it = v.begin(); it != v.end(); ++it)
            if (it.key() != "required" && it.key() != "description") return false;
    }
    return true;
}

std::string joined(const std::vector<std::string>& parts) {
    std::string out;
    for (const auto& p : parts) out += (out.empty() ? "" : ", ") + p;
    return out;
}

std::optional<Error> keyChoiceError(const Json& variants, const Json& inst, const std::string& path, bool exactlyOne) {
    std::vector<std::string> allowed;
    size_t present = 0;
    for (const auto& v : variants) {
        bool all = true;
        std::vector<std::string> keys;
        for (const auto& r : v["required"]) {
            keys.push_back(r.get<std::string>());
            all = all && inst.contains(r.get<std::string>());
        }
        present += all ? 1 : 0;
        allowed.push_back(joined(keys));
    }
    const std::string first = variants[0]["required"][0].get<std::string>();
    if (present == 0) return withAllowed(schemaError(path, "missing required key", first), allowed);
    if (exactlyOne && present > 1) return withAllowed(schemaError(path, "exactly one of " + joined(allowed), first), allowed);
    return std::nullopt;
}

std::string variantForm(const Json& v) {
    if (v.contains("const")) return v["const"].dump();
    if (v.contains("enum")) return v["enum"].dump();
    if (v.contains("properties") || v.contains("required")) {
        std::string out, kind;
        if (v.contains("properties"))
            for (const char* k : {"type", "mode", "kind"})
                if (kind.empty() && v["properties"].contains(k) && (v["properties"][k].contains("const") || v["properties"][k].contains("enum"))) {
                    kind = k;
                    const Json& t = v["properties"][k];
                    std::string values;
                    for (const auto& x : t.contains("const") ? Json::array({t["const"]}) : t["enum"]) values += (values.empty() ? "" : " | ") + x.dump();
                    out = kind + ": " + values;
                }
        for (const auto& r : v.value("required", Json::array()))
            if (r.get<std::string>() != kind) out += (out.empty() ? "" : ", ") + r.get<std::string>();
        return "{" + out + "}";
    }
    if (v.contains("type") && v["type"].is_string()) return v["type"].get<std::string>();
    return "value";
}

const std::set<std::string> kInlineArrays = {"variables", "entities", "constraints", "groups", "variants", "variantRows", "overrides", "placements", "form", "linePoints"};

}

struct Schema::Impl {
    explicit Impl(Json root) : root_(std::move(root)) {}

    Json root_;

    Status validate(const Json& instance) const;
    Status validateDef(const Json& instance, const std::string& defName) const;
    Status validateElement(const Json& element, const std::string& path, const std::string& collection, size_t record) const;
    std::string writeCanonical(const Json& instance) const;
    std::string writeCompact(const Json& instance, const std::string& defName) const;
    UnknownFields extractUnknown(Json& tree) const;
    void forEachObject(const Json& instance, const ObjectVisitor& visit) const;
    void normalizeFeatureIntegers(Json& tree) const;

    const Json& resolve(const Json& s) const;
    const Json* chooseVariant(const Json& s, const Json& inst, bool lax = false) const;
    const Json* chooseVariantImpl(const Json& s, const Json& inst, bool lax) const;
    size_t unknownKeyCount(const Json& variant, const Json& inst) const;
    bool matches(const Json& s, const Json& inst, bool lax = false) const;
    void check(const Json& s, const Json& inst, const std::string& path, std::optional<Error>& err,
               bool lax = false) const;
    void collectUnknown(const Json& s, Json& inst, std::vector<UnknownStep>& anchor, UnknownFields& sink,
                        bool keep) const;
    void walkObjects(const Json& s, const Json& inst, const std::string& at, const ObjectVisitor& visit,
                     const std::function<const std::string&(const Json*)>& schemaAt) const;
    void normalizeIntegers(const Json& s, Json& inst, bool inFeature) const;
    void write(const Json& s, const Json& inst, int indent, bool inlineMode, const std::string& key,
               std::string& out) const;
};

std::string pointerSegment(const std::string& key) {
    std::string out;
    for (char c : key) {
        if (c == '~') out += "~0";
        else if (c == '/') out += "~1";
        else out.push_back(c);
    }
    return out;
}

Schema embeddedSchema(const unsigned char* data, size_t size) {
    auto j = parseJsonStrict(std::string(reinterpret_cast<const char*>(data), size));
    return Schema(j.ok() ? *j : Json::object());
}

const Json& documentSchemaJson() {
    static const Json j = [] {
        auto r = parseJsonStrict(std::string(reinterpret_cast<const char*>(kSchemaData), sizeof(kSchemaData)));
        return r.ok() ? *r : Json::object();
    }();
    return j;
}

const Schema& Schema::document() {
    static const Schema s = embeddedSchema(kSchemaData, sizeof(kSchemaData));
    return s;
}

Schema::Schema(Json root) : impl_(std::make_shared<const Impl>(std::move(root))) {}

Status Schema::validate(const Json& instance) const { return impl_->validate(instance); }
Status Schema::validateDef(const Json& instance, const std::string& defName) const { return impl_->validateDef(instance, defName); }
std::string Schema::writeCanonical(const Json& instance) const { return impl_->writeCanonical(instance); }
std::string Schema::writeCompact(const Json& instance, const std::string& defName) const {
    return impl_->writeCompact(instance, defName);
}
void Schema::forEachObject(const Json& instance, const ObjectVisitor& visit) const { impl_->forEachObject(instance, visit); }

const Schema::Impl& SchemaAccess::impl(const Schema& s) { return *s.impl_; }

Status validateElement(const Schema& schema, const Json& element, const std::string& path, const std::string& collection,
                       size_t record) {
    return SchemaAccess::impl(schema).validateElement(element, path, collection, record);
}
UnknownFields extractUnknown(const Schema& schema, Json& tree) { return SchemaAccess::impl(schema).extractUnknown(tree); }
void normalizeFeatureIntegers(const Schema& schema, Json& tree) { SchemaAccess::impl(schema).normalizeFeatureIntegers(tree); }

const Json& Schema::Impl::resolve(const Json& s) const {
    const Json* cur = &s;
    while (cur->is_object() && cur->contains("$ref")) {
        const std::string ref = (*cur)["$ref"];
        if (ref == "#") {
            cur = &root_;
            continue;
        }
        const std::string prefix = "#/$defs/";
        cur = &root_["$defs"][ref.substr(prefix.size())];
    }
    return *cur;
}

bool Schema::Impl::matches(const Json& s, const Json& inst, bool lax) const {
    std::optional<Error> err;
    check(s, inst, "", err, lax);
    return !err;
}

size_t Schema::Impl::unknownKeyCount(const Json& v, const Json& inst) const {
    if (!inst.is_object() || !v.contains("properties")) return 0;
    size_t n = 0;
    for (auto it = inst.begin(); it != inst.end(); ++it)
        if (!v["properties"].contains(it.key())) ++n;
    return n;
}

const Json* Schema::Impl::chooseVariant(const Json& s, const Json& inst, bool lax) const {
    if (const Json* v = chooseVariantImpl(s, inst, false); v || !lax) return v;
    return chooseVariantImpl(s, inst, true);
}

const Json* Schema::Impl::chooseVariantImpl(const Json& s, const Json& inst, bool lax) const {
    auto firstMatch = [&](const Json& variants) -> const Json* {
        const Json* best = nullptr;
        size_t bestUnknown = 0;
        for (const auto& v0 : variants) {
            const Json& v = resolve(v0);
            if (!matches(v, inst, lax)) continue;
            if (!lax) return &v;
            const size_t n = unknownKeyCount(v, inst);
            if (!best || n < bestUnknown) best = &v, bestUnknown = n;
        }
        return best;
    };
    const Json& variants = s["oneOf"];
    if (inst.is_object()) {
        auto keyMatches = [&](auto&& self, const Json& v, const std::string& key, bool& hasKey) -> bool {
            if (v.contains("oneOf")) {
                bool any = false;
                for (const auto& w0 : v["oneOf"]) any = self(self, resolve(w0), key, hasKey) || any;
                return any;
            }
            if (!v.contains("properties") || !v["properties"].contains(key)) return false;
            const Json& t = v["properties"][key];
            if (!t.contains("const") && !t.contains("enum")) return false;
            hasKey = true;
            if (!inst.contains(key)) return false;
            if (t.contains("const")) return jsonEqual(t["const"], inst[key]);
            for (const auto& e : t["enum"])
                if (jsonEqual(e, inst[key])) return true;
            return false;
        };
        std::vector<const Json*> cands;
        for (const auto& v0 : variants) cands.push_back(&resolve(v0));
        bool filtered = false;
        for (const char* key : {"type", "mode", "kind"}) {
            bool discriminated = false;
            std::vector<const Json*> hits;
            for (const Json* v : cands)
                if (keyMatches(keyMatches, *v, key, discriminated)) hits.push_back(v);
            if (!discriminated) continue;
            if (!inst.contains(key)) return nullptr;
            cands = hits;
            filtered = true;
            if (cands.size() <= 1) break;
        }
        if (filtered) return cands.empty() ? nullptr : cands.front();
        const Json* byKey = nullptr;
        const Json* byKeyLax = nullptr;
        for (const auto& v0 : variants) {
            const Json& v = resolve(v0);
            if (v.contains("oneOf") && !v.contains("required")) {
                if (matches(v, inst, lax)) return &v;
                continue;
            }
            if (v.contains("required") && v["required"].size() == 1 && inst.contains(v["required"][0].get<std::string>())) {
                if (matches(v, inst, lax)) return &v;
                if (!byKeyLax && matches(v, inst, true)) byKeyLax = &v;
                if (!byKey) byKey = &v;
            }
        }
        if (byKeyLax) return byKeyLax;
        if (byKey) return byKey;
        return firstMatch(variants);
    }
    return firstMatch(variants);
}

void Schema::Impl::check(const Json& s0, const Json& inst, const std::string& path, std::optional<Error>& err, bool lax) const {
    if (err) return;
    const Json& s = resolve(s0);
    if (inst.is_object())
        for (const char* key : {"oneOf", "anyOf"})
            if (isKeyChoice(s, key)) {
                err = keyChoiceError(s[key], inst, path, std::string(key) == "oneOf");
                return;
            }
    if (s.contains("oneOf")) {
        const Json* v = chooseVariant(s, inst, lax);
        if (!v) {
            std::vector<std::string> kinds;
            auto collect = [&](auto&& self, const Json& vs) -> void {
                for (const auto& v0 : vs) {
                    const Json& vv = resolve(v0);
                    if (vv.contains("oneOf") && !vv.contains("properties")) self(self, vv["oneOf"]);
                    else if (vv.contains("properties") && vv["properties"].contains("type")) {
                        const Json& t = vv["properties"]["type"];
                        if (t.contains("const")) kinds.push_back(allowedText(t["const"]));
                        for (const auto& e : t.value("enum", Json::array())) kinds.push_back(allowedText(e));
                    }
                }
            };
            collect(collect, s["oneOf"]);
            if (inst.is_object() && !inst.contains("type")) {
                if (!kinds.empty()) {
                    err = withAllowed(schemaError(path, "missing discriminator", "type"), kinds);
                    return;
                }
            }
            if (inst.is_object() && inst.contains("type")) {
                err = withAllowed(schemaError(path + "/type", "unknown variant"), kinds);
                return;
            }
            auto jsonType = [](const Json& j) -> std::string {
                if (j.is_array()) return "array";
                if (j.is_string()) return "string";
                if (j.is_boolean()) return "boolean";
                if (j.is_number()) return "number";
                if (j.is_null()) return "null";
                return "object";
            };
            const Json* sameType = nullptr;
            int count = 0;
            for (const auto& v0 : s["oneOf"]) {
                const Json& vv = resolve(v0);
                std::string t;
                if (vv.contains("type") && vv["type"].is_string()) t = vv["type"].get<std::string>();
                else if (vv.contains("const")) t = jsonType(vv["const"]);
                if (t == "integer") t = "number";
                if (t == jsonType(inst)) {
                    sameType = &vv;
                    ++count;
                }
            }
            if (count == 1 && !inst.is_object()) {
                check(*sameType, inst, path, err, lax);
                if (err) return;
            }
            std::vector<std::string> forms;
            for (const auto& v0 : s["oneOf"]) forms.push_back(variantForm(resolve(v0)));
            err = withAllowed(schemaError(path, "no matching variant"), forms);
            return;
        }
        check(*v, inst, path, err, lax);
        return;
    }
    if (s.contains("const") && !jsonEqual(s["const"], inst)) {
        err = withAllowed(schemaError(path, "value must be " + s["const"].dump()), {allowedText(s["const"])});
        return;
    }
    if (s.contains("enum")) {
        bool found = false;
        std::vector<std::string> values;
        for (const auto& e : s["enum"]) {
            found = found || jsonEqual(e, inst);
            values.push_back(allowedText(e));
        }
        if (!found) {
            err = withAllowed(schemaError(path, "value not in enum"), values);
            return;
        }
    }
    if (s.contains("type") && !typeOk(s["type"].get<std::string>(), inst)) {
        err = schemaError(path, "expected " + s["type"].get<std::string>());
        return;
    }
    if (s.contains("anyOf") && s["anyOf"].is_array() && !s["anyOf"].empty() &&
        std::all_of(s["anyOf"].begin(), s["anyOf"].end(), [](const Json& v) { return v.is_object() && v.contains("type"); })) {
        std::vector<std::string> types;
        for (const auto& v : s["anyOf"]) {
            std::optional<Error> e;
            check(v, inst, path, e, lax);
            if (!e) return;
            types.push_back(v["type"].get<std::string>());
        }
        err = schemaError(path, "expected " + joined(types));
        return;
    }
    if (inst.is_string()) {
        const std::string str = inst;
        if (s.contains("minLength") && codePoints(str) < s["minLength"].get<size_t>()) {
            err = schemaError(path, "string too short");
            return;
        }
        if (s.contains("maxLength") && codePoints(str) > s["maxLength"].get<size_t>()) {
            err = schemaError(path, "string too long");
            return;
        }
        if (s.contains("pattern")) {
            if (!std::regex_search(str, compiledPattern(s["pattern"].get<std::string>()))) {
                err = schemaError(path, "pattern mismatch");
                return;
            }
        }
    }
    if (inst.is_number()) {
        const double d = inst.get<double>();
        if (s.contains("minimum") && d < s["minimum"].get<double>()) err = schemaError(path, "below minimum");
        else if (s.contains("maximum") && d > s["maximum"].get<double>()) err = schemaError(path, "above maximum");
        else if (s.contains("exclusiveMinimum") && d <= s["exclusiveMinimum"].get<double>())
            err = schemaError(path, "not above exclusive minimum");
        if (err) return;
    }
    if (inst.is_object() && (s.contains("properties") || s.contains("required"))) {
        const Json empty = Json::object();
        const Json& props = s.contains("properties") ? s["properties"] : empty;
        std::set<std::string> required;
        if (s.contains("required"))
            for (const auto& r : s["required"]) required.insert(r.get<std::string>());
        for (auto it = props.begin(); it != props.end(); ++it)
            if (required.count(it.key()) && !inst.contains(it.key())) {
                err = schemaError(path, "missing required key", it.key());
                return;
            }
        for (const auto& r : required)
            if (!props.contains(r) && !inst.contains(r)) {
                err = schemaError(path, "missing required key", r);
                return;
            }
        if (!lax && s.contains("additionalProperties") && s["additionalProperties"] == false) {
            std::vector<std::string> unknown;
            for (auto it = inst.begin(); it != inst.end(); ++it)
                if (!props.contains(it.key())) unknown.push_back(it.key());
            if (!unknown.empty()) {
                std::sort(unknown.begin(), unknown.end());
                std::vector<std::string> keys;
                for (auto it = props.begin(); it != props.end(); ++it) keys.push_back(it.key());
                err = withAllowed(schemaError(path, "unknown key", unknown.front()), keys);
                return;
            }
        }
        for (auto it = props.begin(); it != props.end(); ++it)
            if (inst.contains(it.key())) {
                check(it.value(), inst[it.key()], path + "/" + pointerSegment(it.key()), err, lax);
                if (err) return;
            }
    }
    if (inst.is_object() && s.contains("additionalProperties") && s["additionalProperties"].is_object()) {
        const Json empty = Json::object();
        const Json& props = s.contains("properties") ? s["properties"] : empty;
        std::vector<std::string> members;
        for (auto it = inst.begin(); it != inst.end(); ++it)
            if (!props.contains(it.key())) members.push_back(it.key());
        std::sort(members.begin(), members.end());
        for (const std::string& key : members) {
            check(s["additionalProperties"], inst[key], path + "/" + pointerSegment(key), err, lax);
            if (err) return;
        }
    }
    if (inst.is_array()) {
        if (s.contains("minItems") && inst.size() < s["minItems"].get<size_t>()) {
            err = schemaError(path, "too few items");
            return;
        }
        if (s.contains("maxItems") && inst.size() > s["maxItems"].get<size_t>()) {
            err = schemaError(path, "too many items");
            return;
        }
        if (s.contains("uniqueItems") && s["uniqueItems"] == true)
            for (size_t i = 1; i < inst.size(); ++i)
                for (size_t k = 0; k < i; ++k)
                    if (jsonEqual(inst[k], inst[i])) {
                        err = schemaError(path + "/" + std::to_string(i), "duplicate item");
                        return;
                    }
        if (s.contains("items"))
            for (size_t i = 0; i < inst.size(); ++i) {
                check(s["items"], inst[i], path + "/" + std::to_string(i), err, lax);
                if (err) return;
            }
    }
    if (inst.is_object() && s.contains("dependentRequired"))
        for (auto it = s["dependentRequired"].begin(); it != s["dependentRequired"].end(); ++it)
            if (inst.contains(it.key()))
                for (const auto& r : it.value())
                    if (!inst.contains(r.get<std::string>())) {
                        err = withAllowed(schemaError(path, "only with " + r.get<std::string>(), it.key()), {r.get<std::string>()});
                        return;
                    }
    if (s.contains("allOf"))
        for (const auto& sub : s["allOf"]) {
            check(sub, inst, path, err, lax);
            if (err) return;
        }
}

Status Schema::Impl::validate(const Json& instance) const {
    std::optional<Error> err;
    check(root_, instance, "", err);
    if (err) return *err;
    return okStatus();
}

Status Schema::Impl::validateDef(const Json& instance, const std::string& defName) const {
    std::optional<Error> err;
    check(root_["$defs"][defName], instance, "", err);
    if (err) return *err;
    return okStatus();
}

Status Schema::Impl::validateElement(const Json& element, const std::string& path, const std::string& collection, size_t record) const {
    std::optional<Error> err;
    const Json& items = root_["properties"]["elements"]["items"];
    if (!collection.empty() && element.is_object() && element.contains(collection) && element[collection].is_array() &&
        record < element[collection].size()) {
        const Json& is = resolve(items);
        const Json* v = is.contains("oneOf") ? chooseVariant(is, element) : &is;
        const Json* vs = v ? &resolve(*v) : nullptr;
        if (vs && !vs->contains("oneOf") && vs->contains("properties") && (*vs)["properties"].contains(collection)) {
            const Json& cs = resolve((*vs)["properties"][collection]);
            bool plain = cs.is_object() && cs.contains("items");
            for (auto it = cs.begin(); plain && it != cs.end(); ++it)
                plain = it.key() == "type" || it.key() == "items" || it.key() == "description";
            if (plain) {
                check(cs["items"], element[collection][record], path + "/" + pointerSegment(collection) + "/" + std::to_string(record), err);
                if (err) return *err;
                return okStatus();
            }
        }
    }
    check(items, element, path, err);
    if (err) return *err;
    return okStatus();
}

void Schema::Impl::collectUnknown(const Json& s0, Json& inst, std::vector<UnknownStep>& anchor, UnknownFields& sink,
                            bool keep) const {
    const Json& s = resolve(s0);
    if (&s == &root_ && anchor.size() >= 3) {
        const size_t n = anchor.size();
        if (anchor[n - 1].kind == UnknownStep::Kind::Key && anchor[n - 1].key == "document" &&
            anchor[n - 2].kind == UnknownStep::Kind::Id && anchor[n - 3].kind == UnknownStep::Kind::Key &&
            anchor[n - 3].key == "libraryParts") {
            std::vector<UnknownStep> sub;
            collectUnknown(s, inst, sub, sink.libraryDocuments[anchor[n - 2].key], keepsUnknownFields(inst));
            return;
        }
    }
    if (s.contains("oneOf")) {
        const Json* v = chooseVariant(s, inst, keep);
        if (v) collectUnknown(*v, inst, anchor, sink, keep);
        return;
    }
    if (s.contains("allOf"))
        for (const auto& sub : s["allOf"]) collectUnknown(sub, inst, anchor, sink, keep);
    if (inst.is_object() && (s.contains("properties") || s.contains("required"))) {
        const Json empty = Json::object();
        const Json& props = s.contains("properties") ? s["properties"] : empty;
        const bool closed = s.contains("additionalProperties") && s["additionalProperties"] == false;
        if (keep && closed) {
            std::vector<std::string> unknown;
            for (auto it = inst.begin(); it != inst.end(); ++it)
                if (!props.contains(it.key())) unknown.push_back(it.key());
            std::sort(unknown.begin(), unknown.end());
            for (const auto& k : unknown) {
                sink.own.push_back({anchor, k, inst[k]});
                inst.erase(k);
            }
        }
        for (auto it = props.begin(); it != props.end(); ++it)
            if (inst.contains(it.key())) {
                anchor.push_back({UnknownStep::Kind::Key, it.key(), 0, 0});
                collectUnknown(it.value(), inst[it.key()], anchor, sink, keep);
                anchor.pop_back();
            }
    }
    if (inst.is_object() && s.contains("additionalProperties") && s["additionalProperties"].is_object()) {
        const Json empty = Json::object();
        const Json& props = s.contains("properties") ? s["properties"] : empty;
        for (auto it = inst.begin(); it != inst.end(); ++it)
            if (!props.contains(it.key())) {
                anchor.push_back({UnknownStep::Kind::Key, it.key(), 0, 0});
                collectUnknown(s["additionalProperties"], it.value(), anchor, sink, keep);
                anchor.pop_back();
            }
    }
    if (inst.is_array() && s.contains("items"))
        for (size_t i = 0; i < inst.size(); ++i) {
            Json& item = inst[i];
            if (item.is_object() && item.contains("id") && item["id"].is_string())
                anchor.push_back({UnknownStep::Kind::Id, item["id"].get<std::string>(), 0, 0});
            else
                anchor.push_back({UnknownStep::Kind::Index, {}, i, inst.size()});
            collectUnknown(s["items"], item, anchor, sink, keep);
            anchor.pop_back();
        }
}

UnknownFields Schema::Impl::extractUnknown(Json& tree) const {
    UnknownFields out;
    std::vector<UnknownStep> anchor;
    collectUnknown(root_, tree, anchor, out, keepsUnknownFields(tree));
    return out;
}

void Schema::Impl::walkObjects(const Json& s0, const Json& inst, const std::string& at, const ObjectVisitor& visit,
                         const std::function<const std::string&(const Json*)>& schemaAt) const {
    const Json& s = resolve(s0);
    if (s.contains("oneOf")) {
        if (const Json* v = chooseVariant(s, inst)) walkObjects(*v, inst, at, visit, schemaAt);
        return;
    }
    if (s.contains("allOf"))
        for (const auto& sub : s["allOf"]) walkObjects(sub, inst, at, visit, schemaAt);
    if (inst.is_object()) {
        const Json empty = Json::object();
        const Json& props = s.contains("properties") && s["properties"].is_object() ? s["properties"] : empty;
        if (!props.empty()) visit(schemaAt(&s), s, inst, at);
        for (auto it = inst.begin(); it != inst.end(); ++it) {
            const std::string child = at + "/" + pointerSegment(it.key());
            if (props.contains(it.key())) walkObjects(props[it.key()], it.value(), child, visit, schemaAt);
            else if (s.contains("additionalProperties") && s["additionalProperties"].is_object())
                walkObjects(s["additionalProperties"], it.value(), child, visit, schemaAt);
        }
    }
    if (inst.is_array() && s.contains("items"))
        for (size_t i = 0; i < inst.size(); ++i) walkObjects(s["items"], inst[i], at + "/" + std::to_string(i), visit, schemaAt);
}

void toIntegerIfIntegral(Json& v) {
    if (!v.is_number_float()) return;
    const double d = v.get<double>();
    constexpr double maxExact = 9007199254740991.0;
    if (std::isfinite(d) && std::floor(d) == d && std::fabs(d) <= maxExact) v = static_cast<int64_t>(d);
}

void Schema::Impl::normalizeIntegers(const Json& s0, Json& inst, bool inFeature) const {
    inFeature = inFeature || (s0.contains("$ref") && s0["$ref"] == "#/$defs/feature");
    const Json& s = resolve(s0);
    if (s.contains("oneOf")) {
        if (const Json* v = chooseVariant(s, inst)) normalizeIntegers(*v, inst, inFeature);
        return;
    }
    if (s.contains("allOf"))
        for (const auto& sub : s["allOf"]) normalizeIntegers(sub, inst, inFeature);
    if (inFeature && inst.is_number() && s.contains("type") && s["type"] == "integer") toIntegerIfIntegral(inst);
    if (inst.is_object()) {
        const Json empty = Json::object();
        const Json& props = s.contains("properties") && s["properties"].is_object() ? s["properties"] : empty;
        for (auto it = inst.begin(); it != inst.end(); ++it) {
            if (props.contains(it.key())) normalizeIntegers(props[it.key()], it.value(), inFeature);
            else if (s.contains("additionalProperties") && s["additionalProperties"].is_object())
                normalizeIntegers(s["additionalProperties"], it.value(), inFeature);
        }
    }
    if (inst.is_array() && s.contains("items"))
        for (auto& item : inst) normalizeIntegers(s["items"], item, inFeature);
}

void Schema::Impl::normalizeFeatureIntegers(Json& tree) const { normalizeIntegers(root_, tree, false); }

void Schema::Impl::forEachObject(const Json& instance, const ObjectVisitor& visit) const {
    std::map<const Json*, std::string> where;
    auto index = [&](auto&& self, const Json& node, const std::string& at) -> void {
        if (node.is_object()) {
            where.emplace(&node, at);
            for (auto it = node.begin(); it != node.end(); ++it) self(self, it.value(), at + "/" + pointerSegment(it.key()));
        } else if (node.is_array()) {
            for (size_t i = 0; i < node.size(); ++i) self(self, node[i], at + "/" + std::to_string(i));
        }
    };
    index(index, root_, "");
    static const std::string none;
    walkObjects(root_, instance, "", visit, [&](const Json* s) -> const std::string& {
        const auto it = where.find(s);
        return it == where.end() ? none : it->second;
    });
}

std::string Schema::writeInline(const Json& value) {
    static const Schema none{Json::object()};
    std::string out;
    SchemaAccess::impl(none).write(Json::object(), value, 0, true, {}, out);
    return out;
}

void Schema::Impl::write(const Json& s0, const Json& inst, int indent, bool inlineMode, const std::string& key,
                   std::string& out) const {
    const Json* s = &resolve(s0);
    while (s->contains("oneOf")) {
        const Json* v = chooseVariant(*s, inst);
        if (!v || v == s) break;
        s = v;
    }
    const std::string pad(static_cast<size_t>(indent), ' ');
    const std::string pad2(static_cast<size_t>(indent + 2), ' ');
    if (inst.is_object()) {
        if (inst.empty()) {
            out += "{}";
            return;
        }
        std::vector<std::string> keys;
        if (s->contains("properties"))
            for (auto it = (*s)["properties"].begin(); it != (*s)["properties"].end(); ++it)
                if (inst.contains(it.key())) keys.push_back(it.key());
        for (auto it = inst.begin(); it != inst.end(); ++it)
            if (std::find(keys.begin(), keys.end(), it.key()) == keys.end()) keys.push_back(it.key());
        const Json emptyProps = Json::object();
        const Json& props = s->contains("properties") ? (*s)["properties"] : emptyProps;
        out += inlineMode ? "{" : "{\n";
        for (size_t i = 0; i < keys.size(); ++i) {
            const Json& sub = props.contains(keys[i]) ? props[keys[i]] : emptyProps;
            if (!inlineMode) out += pad2;
            out += jsonString(keys[i]) + ": ";
            write(sub, inst[keys[i]], indent + 2, inlineMode, keys[i], out);
            if (i + 1 < keys.size()) out += inlineMode ? ", " : ",";
            if (!inlineMode) out += "\n";
        }
        if (!inlineMode) out += pad;
        out += "}";
        return;
    }
    if (inst.is_array()) {
        if (inst.empty()) {
            out += "[]";
            return;
        }
        const Json emptyItems = Json::object();
        const Json& items = s->contains("items") ? (*s)["items"] : emptyItems;
        if (inlineMode) {
            out += "[";
            for (size_t i = 0; i < inst.size(); ++i) {
                write(items, inst[i], indent, true, {}, out);
                if (i + 1 < inst.size()) out += ", ";
            }
            out += "]";
            return;
        }
        const bool elementsInline = kInlineArrays.count(key) != 0;
        out += "[\n";
        for (size_t i = 0; i < inst.size(); ++i) {
            out += pad2;
            write(items, inst[i], indent + 2, elementsInline, {}, out);
            if (i + 1 < inst.size()) out += ",";
            out += "\n";
        }
        out += pad + "]";
        return;
    }
    if (inst.is_string()) {
        out += jsonString(inst.get<std::string>());
    } else if (inst.is_boolean()) {
        out += inst.get<bool>() ? "true" : "false";
    } else if (inst.is_null()) {
        out += "null";
    } else if (inst.is_number()) {
        out += canonicalNumber(inst.get<double>());
    }
}

std::string Schema::Impl::writeCanonical(const Json& instance) const {
    std::string out;
    write(root_, instance, 0, false, {}, out);
    out += "\n";
    return out;
}

std::string Schema::Impl::writeCompact(const Json& instance, const std::string& defName) const {
    std::string out;
    write(root_["$defs"][defName], instance, 0, true, {}, out);
    return out;
}

}
