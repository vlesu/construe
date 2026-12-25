// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_catalog/catalog.h"

#include "api_catalog/forms.h"
#include "api_catalog/registration.h"
#include "api_catalog/registry.h"

#include "api/core.h"

#include <algorithm>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>

namespace construe::api::catalog {

namespace {

Json entrySchema(const Entry& e);

struct Theme {
    std::string name;
    std::vector<Entry> entries;
    std::map<std::string, api_catalog::CallFn> calls;
    std::set<std::string> ownWarnings;
    std::vector<Exclusion> exclusions;
    api_catalog::WarningsFn takeWarnings;
};

bool inArea(const std::string& name, const std::string& area) {
    return name.size() > area.size() + 1 && name.compare(0, area.size(), area) == 0 && name[area.size()] == '.';
}

struct Index {
    Registry registry;
    std::map<std::string, const Entry*> byName;
    std::map<std::string, Json> schemas;
    std::map<std::string, std::shared_ptr<const Theme>> themes;

    explicit Index(const std::map<std::string, std::shared_ptr<const Theme>>& registered) : themes(registered) {
        bindAll(registry);
        auto replaced = [&](const std::string& name) {
            return std::any_of(themes.begin(), themes.end(), [&](const auto& t) { return inArea(name, t.second->name); });
        };
        Registry merged;
        for (auto& e : registry.entries())
            if (!replaced(e.name)) merged.add(std::move(e));
        for (const auto& x : registry.exclusions())
            if (!replaced(x.name)) merged.exclude(x.name, x.reason);
        for (const auto& [n, t] : themes) {
            for (const auto& e : t->entries) merged.add(e);
            for (const auto& x : t->exclusions) merged.exclude(x.name, x.reason);
        }
        registry = std::move(merged);
        const Json& entries = notes().contains("entries") ? notes()["entries"] : Json::object();
        for (auto& e : registry.entries())
            for (auto& p : e.params)
                if (entries.contains(e.name) && entries[e.name].contains("params") && entries[e.name]["params"].contains(p.name))
                    p.base64 = entries[e.name]["params"][p.name].value("encoding", std::string()) == "base64";
        for (const auto& e : registry.entries()) byName.emplace(e.name, &e);
        for (const auto& [n, e] : byName) {
            Json s = entrySchema(*e);
            dropReferences(s);
            annotateUnits(s, n);
            schemas.emplace(n, std::move(s));
        }
    }

    const Theme* themeOf(const std::string& name) const {
        for (const auto& [key, t] : themes)
            if (inArea(name, t->name) && (t->calls.count(name) || std::any_of(t->exclusions.begin(), t->exclusions.end(),
                                                                                [&](const Exclusion& x) { return x.name == name; })))
                return t.get();
        return nullptr;
    }
};

struct State {
    std::mutex mutex;
    std::map<std::string, std::shared_ptr<const Theme>> themes;
    std::shared_ptr<const Index> index;
};

State& state() {
    static State s;
    return s;
}

std::shared_ptr<const Index> index() {
    State& s = state();
    std::lock_guard lock(s.mutex);
    if (!s.index) s.index = std::make_shared<const Index>(s.themes);
    return s.index;
}

Error unknownCommand(const std::string& name) { return Error("API_UNKNOWN_COMMAND").with("name", name); }

Error invalidParams(const std::string& path, const std::string& detail, const std::vector<std::string>& allowed = {}) {
    Error e("API_INVALID_PARAMS");
    e.with("detail", detail);
    if (!allowed.empty()) e.with("allowed", allowed);
    e.path = path;
    return e;
}

const Json& section(const Json& j, const char* key) {
    static const Json empty = Json::object();
    return j.is_object() && j.contains(key) ? j[key] : empty;
}

void annotateTypes(Json& s) {
    if (s.is_array()) {
        for (auto& x : s) annotateTypes(x);
        return;
    }
    if (!s.is_object()) return;
    const Json& n = notes();
    if (s.contains("title") && s["title"].is_string()) {
        const std::string title = s["title"];
        if (const Json& t = section(n, "titles"); t.contains(title)) {
            Json r = t[title];
            r["title"] = title;
            s = r;
            return;
        }
        if (const Json& f = section(n, "fields"); f.contains(title) && s.contains("properties"))
            for (auto it = f[title].begin(); it != f[title].end(); ++it) s["properties"][it.key()] = it.value();
    }
    for (auto it = s.begin(); it != s.end(); ++it)
        if (!it.value().is_string()) annotateTypes(it.value());
}

std::string paramDescription(const Json& entryNotes, const std::string& theme, const Param& p) {
    const Json& n = notes();
    if (const Json& ep = section(section(entryNotes, "params"), p.name.c_str()); ep.contains("description")) return ep["description"];
    if (const Json& tp = section(section(section(n, "themes"), theme.c_str()), "params"); tp.contains(p.name)) return tp[p.name];
    if (!p.description.empty()) return p.description;
    if (const Json& tt = section(n, "types"); p.schema.is_object() && p.schema.contains("title") && p.schema["title"].is_string() &&
                                              tt.contains(p.schema["title"].get<std::string>()))
        return tt[p.schema["title"].get<std::string>()];
    if (const Json& dp = section(n, "params"); dp.contains(p.name)) return dp[p.name];
    return "";
}

void markFilePath(Json& schema) {
    if (!schema.is_object()) return;
    for (const char* k : {"anyOf", "oneOf"})
        if (schema.contains(k) && schema[k].is_array())
            for (auto& v : schema[k]) markFilePath(v);
    if (schema.value("type", "") == "string") schema["format"] = "filePath";
    if (schema.value("type", "") == "array" && schema.contains("items")) markFilePath(schema["items"]);
}

void markFilePaths(const std::string& entry, Json& params) {
    const Json& places = section(section(notes(), "filePaths"), entry.c_str());
    if (!places.is_array()) return;
    for (const auto& place : places) {
        std::string rest = place.get<std::string>();
        const size_t slash = rest.find('/');
        const std::string name = rest.substr(0, slash);
        if (!params.contains(name)) continue;
        Json* node = &params[name]["schema"];
        rest = slash == std::string::npos ? std::string() : rest.substr(slash + 1);
        while (!rest.empty() && node) {
            const size_t next = rest.find('/');
            const std::string field = rest.substr(0, next);
            rest = next == std::string::npos ? std::string() : rest.substr(next + 1);
            node = node->contains("properties") && (*node)["properties"].contains(field) ? &(*node)["properties"][field] : nullptr;
        }
        if (node) markFilePath(*node);
    }
}

void collectFilePaths(const Json& schema, const Json& value, const std::string& pointer, std::vector<std::pair<std::string, std::string>>& out,
                      int depth) {
    if (depth > 48 || !schema.is_object()) return;
    const Json& s = resolved(schema);
    if (!s.is_object()) return;
    if (s.value("format", "") == "filePath" && value.is_string() && !value.get<std::string>().empty()) {
        if (std::none_of(out.begin(), out.end(), [&](const auto& x) { return x.first == pointer; })) out.emplace_back(pointer, value.get<std::string>());
        return;
    }
    for (const char* k : {"anyOf", "oneOf", "allOf"})
        if (s.contains(k) && s[k].is_array())
            for (const auto& v : s[k]) collectFilePaths(v, value, pointer, out, depth + 1);
    if (value.is_object() && s.contains("properties") && s["properties"].is_object())
        for (auto it = value.begin(); it != value.end(); ++it)
            if (s["properties"].contains(it.key())) collectFilePaths(s["properties"][it.key()], it.value(), pointer + "/" + it.key(), out, depth + 1);
    if (value.is_array() && s.contains("items") && s["items"].is_object())
        for (size_t i = 0; i < value.size(); ++i) collectFilePaths(s["items"], value[i], pointer + "/" + std::to_string(i), out, depth + 1);
}

Json entrySchema(const Entry& e) {
    const Json& n = notes();
    const Json& en = section(section(n, "entries"), e.name.c_str());
    const std::string theme = e.name.substr(0, e.name.find('.'));
    Json params = Json::object();
    Json example = Json::object();
    for (const auto& p : e.params) {
        const Json& pn = section(section(en, "params"), p.name.c_str());
        Json schema = p.schema;
        annotateTypes(schema);
        if (pn.contains("schema")) schema = pn["schema"];
        if (p.base64) schema["contentEncoding"] = "base64";
        params[p.name] = {{"schema", schema}, {"required", p.required}, {"description", paramDescription(en, theme, p)}};
        if (p.required) example[p.name] = exampleOf(schema);
    }
    markFilePaths(e.name, params);
    Json result = e.result;
    annotateTypes(result);
    const Json& rn = section(en, "result");
    if (rn.contains("schema")) result = rn["schema"];
    if (rn.contains("description")) result["description"] = rn["description"];
    Json ex = {{"setup", section(n, "defaultSetup").is_array() ? n["defaultSetup"] : Json::array()}, {"params", example}};
    if (const Json& x = section(en, "example"); x.contains("params") || x.contains("setup")) {
        if (x.contains("setup")) ex["setup"] = x["setup"];
        if (x.contains("params")) ex["params"] = x["params"];
        if (x.contains("library")) ex["library"] = x["library"];
    }
    std::string description = en.contains("description") ? en["description"].get<std::string>() : e.description;
    for (const auto& rule : section(en, "rules").is_array() ? en["rules"] : Json::array()) description += " " + rule.get<std::string>();
    return {{"name", e.name},     {"kind", e.query ? "query" : "command"}, {"description", description},
            {"params", params},   {"result", result},                       {"example", ex}};
}

Json setupsOf(const Json& setup) {
    Json out = Json::object();
    const Json& all = section(notes(), "setups");
    std::function<void(const Json&)> add = [&](const Json& list) {
        if (!list.is_array()) return;
        for (const auto& step : list)
            if (step.is_string() && step.get<std::string>().rfind('@', 0) == 0) {
                const std::string name = step.get<std::string>().substr(1);
                if (all.contains(name) && !out.contains(name)) {
                    out[name] = all[name];
                    add(all[name]);
                }
            }
    };
    add(setup);
    return out;
}

std::optional<Error> checkParams(const Entry& e, const Json& params) {
    if (!params.is_object()) return invalidParams("", std::string("parameters must be an object, got ") + kindOf(params));
    std::vector<std::string> names;
    for (const auto& p : e.params) names.push_back(p.name);
    for (auto it = params.begin(); it != params.end(); ++it)
        if (std::find(names.begin(), names.end(), it.key()) == names.end())
            return invalidParams("/" + pointerToken(it.key()), "unknown parameter " + it.key(), names);
    for (const auto& p : e.params)
        if (p.required && !params.contains(p.name)) return invalidParams("/" + p.name, "missing required parameter " + p.name, names);
    return std::nullopt;
}

std::optional<Answer> meta(const std::string& name, const Json& params) {
    if (name == "catalog.version") return Answer(Json{{"version", version()}});
    if (name == "catalog.list") return Answer(Json(names()));
    if (name == "catalog.schema") return Answer(schema());
    if (name == "catalog.excluded") return Answer(excluded());
    if (name == "catalog.describe") {
        if (!params.is_object() || !params.contains("name") || !params["name"].is_string())
            return Answer(invalidParams("/name", "missing required parameter"));
        auto d = describe(params["name"].get<std::string>());
        if (!d) return Answer(unknownCommand(params["name"].get<std::string>()));
        return Answer(*d);
    }
    return std::nullopt;
}

Json variableValue(const Index& idx, Session& session, const std::string& id) {
    const auto it = idx.byName.find("variables.variableValues");
    if (it == idx.byName.end()) return Json::object();
    const Theme* t = idx.themeOf(it->first);
    const Json none = Json::object();
    const Answer table = t ? t->calls.at(it->first)(session, none) : it->second->call(session, Args(it->second->params, none));
    if (!table || !table->contains("entries")) return Json::object();
    for (const auto& e : (*table)["entries"])
        if (e.value("id", "") == id && e.contains("value") && e["value"].is_object()) {
            Json out = e["value"];
            if (!e.value("text", "").empty()) {
                out["text"] = e["text"];
                if (out.contains("error") && out["error"].value("code", "") == "EXPR_TYPE") out.erase("error");
            }
            return out;
        }
    return Json::object();
}

Answer extendedAnswer(const Index& idx, Session& session, const std::string& name, const Json& params, Answer a) {
    if (!a) return a;
    if (name == "variables.addVariable" && a->is_string()) {
        Json out = variableValue(idx, session, a->get<std::string>());
        out["id"] = *a;
        return out;
    }
    if (name == "variables.updateVariable" && params.contains("id") && params["id"].is_string())
        return variableValue(idx, session, params["id"].get<std::string>());
    return a;
}

Result<Json> decodedParams(const Entry& e, const Json& params) {
    Json out = params;
    for (const auto& p : e.params)
        if (p.base64 && out.contains(p.name)) {
            if (!out[p.name].is_string())
                return invalidParams("/" + p.name, std::string("expected string, got ") + kindOf(out[p.name]));
            auto bytes = base64Decode(out[p.name].get<std::string>());
            if (!bytes) return invalidParams("/" + p.name, "expected Base64 text");
            out[p.name] = std::move(*bytes);
        }
    return out;
}

Answer invoke(const Index& idx, Session& session, const std::string& name, const Json& params) {
    if (auto m = meta(name, params)) return std::move(*m);
    const auto& byName = idx.byName;
    auto it = byName.find(name);
    if (it == byName.end()) return unknownCommand(name);
    const Entry& e = *it->second;
    if (auto bad = checkParams(e, params)) return *bad;
    try {
        if (const Theme* t = idx.themeOf(name)) {
            auto decoded = decodedParams(e, params);
            if (!decoded) return decoded.error();
            return extendedAnswer(idx, session, name, params, t->calls.at(name)(session, *decoded));
        }
        return extendedAnswer(idx, session, name, params, e.call(session, Args(e.params, params)));
    } catch (const DecodeError& d) {
        return invalidParams(d.path, d.detail, d.allowed);
    }
}

std::function<std::vector<Error>()> warningsOf(const Index& idx, Session& session, const std::string& name) {
    if (const Theme* t = idx.themeOf(name)) {
        if (!t->takeWarnings || t->ownWarnings.count(name) || !idx.byName.count(name)) return nullptr;
        return [t, &session] { return t->takeWarnings(session); };
    }
    return nullptr;
}

}

std::string version() { return std::to_string(VERSION_MAJOR) + "." + std::to_string(VERSION_MINOR); }

Json call(Session& session, const std::string& name, const Json& params, const CallOptions& options) {
    const auto idx = index();
    const auto warnings = warningsOf(*idx, session, name);
    if (warnings) warnings();
    Answer a = [&]() -> Answer {
        if (options.expectRevision && *options.expectRevision != core(session).revision())
            return Error("API_REVISION_CONFLICT")
                .with("current", double(core(session).revision()))
                .with("expected", double(*options.expectRevision));
        return invoke(*idx, session, name, params);
    }();
    Json out = Json::object();
    if (a) out["result"] = std::move(*a);
    else out["error"] = errorToJson(a.error());
    if (warnings)
        if (const auto ws = warnings(); a && !ws.empty()) {
            out["warnings"] = Json::array();
            for (const auto& w : ws) out["warnings"].push_back(errorToJson(w));
        }
    out["revision"] = core(session).revision();
    return out;
}

std::optional<Json> callMeta(const std::string& name, const Json& params) {
    auto a = meta(name, params);
    if (!a) return std::nullopt;
    Json out = Json::object();
    if (*a) out["result"] = std::move(**a);
    else out["error"] = errorToJson(a->error());
    return out;
}

std::vector<std::string> names() {
    std::vector<std::string> out;
    const auto idx = index();
    for (const auto& [n, e] : idx->byName) out.push_back(n);
    return out;
}

std::optional<Json> describe(const std::string& name) {
    const auto idx = index();
    const auto& schemas = idx->schemas;
    auto it = schemas.find(name);
    if (it == schemas.end()) return std::nullopt;
    Json d = it->second;
    d["$defs"] = definitionsOf(d);
    d["setups"] = setupsOf(d["example"]["setup"]);
    return d;
}

std::optional<Json> entry(const std::string& name) {
    const auto idx = index();
    const auto& schemas = idx->schemas;
    auto it = schemas.find(name);
    if (it == schemas.end()) return std::nullopt;
    std::optional<Json> out;
    out.emplace(it->second);
    return out;
}

Json schema() {
    Json commands = Json::object();
    Json setups = Json::object();
    const auto idx = index();
    for (const auto& [n, s] : idx->schemas) {
        commands[n] = s;
        setups.update(setupsOf(s["example"]["setup"]));
    }
    return {{"version", version()}, {"units", {{"length", "mm"}, {"angle", "rad"}}}, {"commands", commands},
            {"$defs", definitionsOf(commands)}, {"setups", setups}};
}

Json excluded() {
    std::vector<Exclusion> list = index()->registry.exclusions();
    std::sort(list.begin(), list.end(), [](const Exclusion& a, const Exclusion& b) { return a.name < b.name; });
    Json out = Json::array();
    for (const auto& x : list) out.push_back({{"name", x.name}, {"reason", x.reason}});
    return out;
}

bool compatible(const std::string& required) {
    const auto dot = required.find('.');
    if (dot == std::string::npos || dot == 0 || dot + 1 == required.size()) return false;
    const std::string major = required.substr(0, dot), minor = required.substr(dot + 1);
    auto number = [](const std::string& s) -> std::optional<int> {
        if (s.empty() || s.size() > 6 || !std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; })) return std::nullopt;
        return std::stoi(s);
    };
    const auto M = number(major), m = number(minor);
    return M && m && *M == VERSION_MAJOR && *m <= VERSION_MINOR;
}

std::vector<std::pair<std::string, std::string>> filePaths(const std::string& name, const Json& params) {
    std::vector<std::pair<std::string, std::string>> out;
    const auto idx = index();
    const auto it = idx->schemas.find(name);
    if (it == idx->schemas.end() || !params.is_object()) return out;
    for (auto p = it->second["params"].begin(); p != it->second["params"].end(); ++p)
        if (params.contains(p.key())) collectFilePaths(p.value()["schema"], params[p.key()], "/" + p.key(), out, 0);
    return out;
}

std::vector<std::pair<std::string, size_t>> areas() {
    std::vector<std::pair<std::string, size_t>> out;
    const auto idx = index();
    for (const auto& [n, e] : idx->byName) {
        const std::string area = n.substr(0, n.find('.'));
        if (out.empty() || out.back().first != area) out.emplace_back(area, 0);
        ++out.back().second;
    }
    return out;
}

std::string firstLine(const std::string& text) {
    const size_t cut = std::min(text.find(". "), text.find('\n'));
    if (cut == std::string::npos) return text;
    return text.substr(0, cut + (text.compare(cut, 2, ". ") == 0 ? 1 : 0));
}

namespace {

void collectKinds(const Json& s, std::vector<DefinitionKind>& out, std::set<std::string>& seen, int depth) {
    if (depth > 12) return;
    const Json& r = resolved(s);
    if (!r.is_object()) return;
    for (const char* key : {"oneOf", "anyOf"})
        if (r.contains(key))
            for (const auto& v : r[key]) collectKinds(v, out, seen, depth + 1);
    if (r.contains("items")) collectKinds(r["items"], out, seen, depth + 1);
    if (!r.contains("properties") || !r["properties"].contains("type")) return;
    const Json& t = r["properties"]["type"];
    if (!t.contains("const") || !t["const"].is_string() || !seen.insert(t["const"].get<std::string>()).second) return;
    out.push_back({t["const"].get<std::string>(), r.value("description", std::string()), r});
}

bool kindChoice(const Json& s) {
    const Json& r = resolved(s);
    if (!r.is_object()) return false;
    for (const char* key : {"oneOf", "anyOf"})
        if (r.contains(key) && kindsOf(r).size() >= 2) return true;
    return false;
}

Json replaceChoice(const Json& s, const Json& replacement, bool& done) {
    if (done) return s;
    if (kindChoice(s)) {
        done = true;
        return replacement;
    }
    const Json& r = resolved(s);
    if (r.is_object() && r.contains("items")) {
        Json out = r;
        out["items"] = replaceChoice(r["items"], replacement, done);
        if (done) return out;
    }
    return s;
}

}

std::vector<DefinitionKind> kindsOf(const Json& schema) {
    std::vector<DefinitionKind> out;
    std::set<std::string> seen;
    collectKinds(schema, out, seen, 0);
    return out;
}

std::string definitionParam(const std::string& name) {
    const auto idx = index();
    const auto& schemas = idx->schemas;
    const auto it = schemas.find(name);
    if (it == schemas.end()) return "";
    for (auto p = it->second["params"].begin(); p != it->second["params"].end(); ++p)
        if (kindsOf(p.value()["schema"]).size() >= 2) return p.key();
    return "";
}

Result<Json> describeForAgent(const std::string& name, const std::string& kind) {
    const auto idx = index();
    const auto& schemas = idx->schemas;
    const auto it = schemas.find(name);
    if (it == schemas.end()) return unknownCommand(name);
    Json d = it->second;
    const std::string param = definitionParam(name);
    if (param.empty()) {
        if (!kind.empty()) return invalidParams("/kind", "the command has no kinds of a definition");
        return *describe(name);
    }
    const auto kinds = kindsOf(d["params"][param]["schema"]);
    if (kind.empty()) {
        Json list = Json::array();
        for (const auto& k : kinds) list.push_back({{"kind", k.kind}, {"description", firstLine(k.description)}});
        bool done = false;
        d["params"][param]["schema"] = replaceChoice(d["params"][param]["schema"],
                                                     {{"kinds", kinds.size()},
                                                      {"description", "one of the kinds below: construe_describe {name, kind} gives its schema and example"}},
                                                     done);
        d["kinds"] = list;
    } else {
        const auto k = std::find_if(kinds.begin(), kinds.end(), [&](const DefinitionKind& x) { return x.kind == kind; });
        if (k == kinds.end()) {
            std::vector<std::string> allowed;
            for (const auto& x : kinds) allowed.push_back(x.kind);
            return invalidParams("/kind", "not a kind of " + name, allowed);
        }
        bool done = false;
        const Json schema = replaceChoice(d["params"][param]["schema"], k->schema, done);
        d["params"][param]["schema"] = schema;
        d["kind"] = kind;
        Json& ex = d["example"]["params"];
        const Json value = ex.value(param, Json());
        bool same = value.is_object() && value.value("type", "") == kind;
        if (value.is_array())
            for (const auto& x : value) same = same || (x.is_object() && x.value("type", "") == kind);
        if (!same) {
            const Json one = exampleOf(k->schema);
            ex[param] = value.is_array() || resolved(schema).value("type", "") == "array" ? Json::array({one}) : one;
            d["example"]["fromSchema"] = true;
        }
    }
    d["$defs"] = definitionsOf(d);
    d["setups"] = setupsOf(d["example"]["setup"]);
    return d;
}

Json exampleOf(const Json& s0) {
    const Json& s = resolved(s0);
    if (s.contains("examples") && !s["examples"].empty()) return s["examples"][0];
    if (s.contains("enum") && !s["enum"].empty()) return s["enum"][0];
    if (s.contains("anyOf") && !s["anyOf"].empty()) return exampleOf(s["anyOf"][0]);
    if (s.contains("oneOf") && !s["oneOf"].empty()) return exampleOf(s["oneOf"][0]);
    if (s.contains("const")) return s["const"];
    const std::string type = s.value("type", "");
    if (type == "string") return std::string(s.value("minLength", 0), 'a');
    if (type == "number" || type == "integer") return 0;
    if (type == "boolean") return false;
    if (type == "null") return nullptr;
    if (type == "array") {
        Json out = Json::array();
        if (s.contains("prefixItems")) {
            for (const auto& x : s["prefixItems"]) out.push_back(exampleOf(x));
        } else {
            const size_t n = s.value("minItems", 0);
            for (size_t i = 0; i < n; ++i) out.push_back(exampleOf(s.value("items", Json::object())));
        }
        return out;
    }
    if (type == "object") {
        Json out = Json::object();
        auto add = [&](const Json& keys) {
            for (const auto& k : keys)
                if (!out.contains(k.get<std::string>()))
                    out[k.get<std::string>()] = exampleOf(s.contains("properties") ? s["properties"].value(k.get<std::string>(), Json::object()) : Json::object());
        };
        add(s.value("required", Json::array()));
        for (const auto& sub : s.value("allOf", Json::array()))
            for (const char* k : {"oneOf", "anyOf"})
                if (sub.contains(k) && !sub[k].empty() && sub[k][0].contains("required")) add(sub[k][0]["required"]);
        return out;
    }
    return Json::object();
}

}

namespace construe::api_catalog {

namespace {

const std::set<std::string>& exclusionReasons() {
    static const std::set<std::string> reasons = {"accessor", "callback", "in-process", "prepared",
                                                  "overload", "helper",   "test"};
    return reasons;
}

Result<std::shared_ptr<const api::catalog::Theme>> themeOf(ThemeSpec spec) {
    using api::catalog::inArea;
    const std::string& area = spec.theme;
    if (area.empty() || area.find('.') != std::string::npos || area == "catalog")
        return invalidParams("/theme", "a theme is a name without a dot, not catalog");
    auto t = std::make_shared<api::catalog::Theme>();
    t->name = area;
    t->takeWarnings = std::move(spec.takeWarnings);
    std::set<std::string> seen;
    for (size_t i = 0; i < spec.commands.size(); ++i) {
        auto& c = spec.commands[i];
        const std::string at = "/commands/" + std::to_string(i);
        if (!inArea(c.name, area)) return invalidParams(at + "/name", "not in the area " + area);
        if (!seen.insert(c.name).second) return invalidParams(at + "/name", "repeated name " + c.name);
        if (!c.call) return invalidParams(at + "/call", "no call");
        api::catalog::Entry e;
        e.name = c.name;
        e.query = c.query;
        e.result = std::move(c.result);
        e.description = std::move(c.description);
        for (auto& p : c.params)
            e.params.push_back({std::move(p.name), std::move(p.schema), p.required, std::move(p.description)});
        if (c.ownWarnings) t->ownWarnings.insert(c.name);
        t->calls.emplace(c.name, std::move(c.call));
        t->entries.push_back(std::move(e));
    }
    for (size_t i = 0; i < spec.excluded.size(); ++i) {
        const auto& x = spec.excluded[i];
        const std::string at = "/excluded/" + std::to_string(i);
        if (!inArea(x.name, area)) return invalidParams(at + "/name", "not in the area " + area);
        if (!seen.insert(x.name).second && x.reason != "overload")
            return invalidParams(at + "/name", "repeated name " + x.name);
        if (!exclusionReasons().count(x.reason))
            return invalidParams(at + "/reason", "not a reason of an exclusion",
                                 std::vector<std::string>(exclusionReasons().begin(), exclusionReasons().end()));
        t->exclusions.push_back({x.name, x.reason});
    }
    return std::shared_ptr<const api::catalog::Theme>(std::move(t));
}

}

namespace {

std::string partKey(const std::string& theme, const std::string& part) {
    return part.empty() ? theme : theme + "/" + part;
}

Status registerUnder(ThemeSpec spec, const std::string& part) {
    if (!part.empty() && part.find('/') != std::string::npos) return invalidParams("/part", "a part is a name without a slash");
    auto t = themeOf(std::move(spec));
    if (!t) return t.error();
    auto& s = api::catalog::state();
    std::lock_guard lock(s.mutex);
    const std::string key = partKey((*t)->name, part);
    for (const auto& [k, other] : s.themes) {
        if (k == key || other->name != (*t)->name) continue;
        if (part.empty() || k == (*t)->name) return invalidParams("/theme", "the area " + (*t)->name + " is registered as a whole and in parts");
        for (size_t i = 0; i < (*t)->entries.size(); ++i)
            if (other->calls.count((*t)->entries[i].name))
                return invalidParams("/commands/" + std::to_string(i) + "/name", "registered by the part " + k);
    }
    s.themes[key] = std::move(*t);
    s.index.reset();
    return okStatus();
}

}

Status registerTheme(ThemeSpec spec) {
    return registerUnder(std::move(spec), {});
}

Status registerThemePart(ThemeSpec spec, const std::string& part) {
    if (part.empty()) return invalidParams("/part", "an empty part");
    return registerUnder(std::move(spec), part);
}

void unregisterTheme(const std::string& theme) {
    auto& s = api::catalog::state();
    std::lock_guard lock(s.mutex);
    if (s.themes.erase(theme)) s.index.reset();
}

void unregisterThemePart(const std::string& theme, const std::string& part) {
    auto& s = api::catalog::state();
    std::lock_guard lock(s.mutex);
    if (s.themes.erase(partKey(theme, part))) s.index.reset();
}

std::vector<std::string> registeredThemes() {
    auto& s = api::catalog::state();
    std::lock_guard lock(s.mutex);
    std::vector<std::string> out;
    for (const auto& [n, t] : s.themes) out.push_back(n);
    return out;
}

Error invalidParams(const std::string& path, const std::string& detail, const std::vector<std::string>& allowed) {
    return api::catalog::invalidParams(path, detail, allowed);
}

}
