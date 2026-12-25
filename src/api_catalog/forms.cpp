// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_catalog/forms.h"

#include "doc/schema.h"
#include "pmi/weld.h"
#include "regen/tables.h"
#include "sketch/ref_kinds.h"
#include "solutions/solutions.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <cmath>
#include <functional>
#include <map>
#include <mutex>
#include <regex>

namespace construe::api::catalog {

namespace {

const unsigned char kNotesData[] = {
#include "api_catalog/catalog_notes_data.inc"
};

const std::string DEFS = "#/$defs/";

Json parseEmbedded(const unsigned char* data, size_t size) {
    Json j = Json::parse(std::string(reinterpret_cast<const char*>(data), size), nullptr, false);
    return j.is_discarded() ? Json::object() : j;
}

bool isDefRef(const Json& s) {
    return s.is_object() && s.contains("$ref") && s["$ref"].is_string() && s["$ref"].get<std::string>().rfind(DEFS, 0) == 0;
}
std::string refName(const Json& s) { return s["$ref"].get<std::string>().substr(DEFS.size()); }
Json refTo(const std::string& name) { return {{"$ref", DEFS + name}}; }

void rewriteRefs(Json& s, const std::function<std::string(const std::string&)>& to) {
    if (s.is_object()) {
        for (auto it = s.begin(); it != s.end(); ++it) {
            if (it.key() == "$ref" && it.value().is_string()) it.value() = to(it.value().get<std::string>());
            else rewriteRefs(it.value(), to);
        }
    } else if (s.is_array()) {
        for (auto& x : s) rewriteRefs(x, to);
    }
}

void collectRefs(const Json& s, std::vector<std::string>& out) {
    if (s.is_object()) {
        if (isDefRef(s)) out.push_back(refName(s));
        for (auto it = s.begin(); it != s.end(); ++it)
            if (it.key() != "$ref") collectRefs(it.value(), out);
    } else if (s.is_array()) {
        for (const auto& x : s) collectRefs(x, out);
    }
}

void importSchema(Json& defs, Json root, const std::string& rootName, const std::string& prefix) {
    auto to = [&](const std::string& r) {
        if (r == "#") return DEFS + rootName;
        if (r.rfind(DEFS, 0) == 0) return DEFS + prefix + r.substr(DEFS.size());
        return r;
    };
    Json own = root.contains("$defs") ? root["$defs"] : Json::object();
    for (const char* k : {"$defs", "$schema", "$id"}) root.erase(k);
    rewriteRefs(root, to);
    defs[rootName] = root;
    for (auto it = own.begin(); it != own.end(); ++it) {
        Json d = it.value();
        rewriteRefs(d, to);
        defs[prefix + it.key()] = d;
    }
}

class Forms {
public:
    Forms(Json& defs, const Json& forms) : defs_(defs), forms_(forms) {}

    void buildAll() {
        for (auto it = forms_.begin(); it != forms_.end(); ++it) ensure(it.key());
    }

private:
    Json& defs_;
    const Json& forms_;
    std::set<std::string> building_;

    const Json& def(const std::string& name) {
        ensure(name);
        static const Json none = Json::object();
        return defs_.contains(name) ? defs_[name] : none;
    }

    void ensure(const std::string& name) {
        if (defs_.contains(name) || !forms_.contains(name) || building_.count(name)) return;
        building_.insert(name);
        defs_[name] = build(name, forms_[name]);
        building_.erase(name);
    }

    Json inlined(const Json& s0) {
        Json s = s0;
        if (isDefRef(s)) {
            Json d = def(refName(s));
            for (auto it = s.begin(); it != s.end(); ++it)
                if (it.key() != "$ref") d[it.key()] = it.value();
            s = d;
        }
        if (s.contains("oneOf"))
            for (auto& v : s["oneOf"]) v = inlined(v);
        return s;
    }

    static void eachObject(Json& s, const std::function<void(Json&)>& f) {
        if (s.contains("oneOf")) {
            for (auto& v : s["oneOf"]) eachObject(v, f);
            return;
        }
        if (s.contains("properties")) f(s);
    }

    static void pruneRules(Json& o, const std::function<bool(const std::string&)>& which) {
        auto names = [&](const Json& v) {
            for (const auto& r : v.value("required", Json::array()))
                if (which(r.get<std::string>())) return true;
            return false;
        };
        if (o.contains("allOf")) {
            Json kept = Json::array();
            for (const auto& sub : o["allOf"]) {
                bool hit = false;
                for (const char* k : {"oneOf", "anyOf"})
                    if (sub.contains(k))
                        for (const auto& v : sub[k]) hit = hit || names(v);
                if (!hit) kept.push_back(sub);
            }
            if (kept.empty()) o.erase("allOf");
            else o["allOf"] = kept;
        }
        if (o.contains("dependentRequired")) {
            Json kept = Json::object();
            for (auto it = o["dependentRequired"].begin(); it != o["dependentRequired"].end(); ++it) {
                bool hit = which(it.key());
                for (const auto& r : it.value()) hit = hit || which(r.get<std::string>());
                if (!hit) kept[it.key()] = it.value();
            }
            if (kept.empty()) o.erase("dependentRequired");
            else o["dependentRequired"] = kept;
        }
    }

    static void removeRequired(Json& o, const std::function<bool(const std::string&)>& which) {
        pruneRules(o, which);
        if (!o.contains("required")) return;
        Json kept = Json::array();
        for (const auto& r : o["required"])
            if (!which(r.get<std::string>())) kept.push_back(r);
        if (kept.empty()) o.erase("required");
        else o["required"] = kept;
    }

    bool reaches(const std::string& name, const std::map<std::string, std::string>& targets, std::map<std::string, bool>& memo) {
        if (auto it = memo.find(name); it != memo.end()) return it->second;
        memo[name] = false;
        std::vector<std::string> refs;
        collectRefs(def(name), refs);
        bool r = false;
        for (const auto& x : refs) r = r || targets.count(x) || reaches(x, targets, memo);
        memo[name] = r;
        return r;
    }

    Json renamed(Json s, const std::map<std::string, std::string>& targets, const std::string& suffix,
                 std::map<std::string, bool>& memo) {
        std::vector<std::pair<std::string, std::string>> copies;
        rewriteRefs(s, [&](const std::string& r) {
            if (r.rfind(DEFS, 0) != 0) return r;
            const std::string name = r.substr(DEFS.size());
            if (auto it = targets.find(name); it != targets.end()) return DEFS + it->second;
            if (!reaches(name, targets, memo)) return r;
            const std::string copy = name + "~" + suffix;
            if (!defs_.contains(copy)) copies.emplace_back(name, copy), defs_[copy] = Json::object();
            return DEFS + copy;
        });
        for (const auto& [name, copy] : copies) defs_[copy] = renamed(def(name), targets, suffix, memo);
        return s;
    }

    Json build(const std::string& name, const Json& spec) {
        if (spec.contains("schema")) return spec["schema"];
        const std::string from = spec.value("from", std::string());
        const auto slash = from.find('/');
        std::string head = from.substr(0, slash);
        std::string kind;
        if (const auto b = head.find('['); b != std::string::npos && head.back() == ']') {
            kind = head.substr(b + 1, head.size() - b - 2);
            head = head.substr(0, b);
        }
        Json f = inlined(def(head));
        if (!kind.empty() && f.contains("oneOf")) {
            Json chosen = Json::object();
            for (const auto& v : f["oneOf"])
                if (v.contains("properties") && v["properties"].contains("type") && v["properties"]["type"].value("const", Json()) == kind) chosen = v;
            f = chosen;
        }
        if (slash != std::string::npos) f = f.value(Json::json_pointer(from.substr(slash)), Json::object());
        f = inlined(f);
        if (spec.contains("kinds") && f.contains("oneOf")) {
            Json kept = Json::array();
            for (const auto& v : f["oneOf"])
                for (const auto& k : spec["kinds"])
                    if (v.contains("properties") && v["properties"].contains("type") && v["properties"]["type"].value("const", Json()) == k) kept.push_back(v);
            f["oneOf"] = kept;
        }
        if (spec.contains("pluck") && f.contains("oneOf")) {
            Json alts = Json::array();
            const std::string key = spec["pluck"];
            eachObject(f, [&](Json& o) {
                if (!o["properties"].contains(key)) return;
                Json alt = o["properties"][key];
                const Json kind = o["properties"].contains("type") ? o["properties"]["type"].value("const", Json()) : Json();
                if (kind.is_string()) alt["description"] = "of the kind " + kind.get<std::string>();
                alts.push_back(alt);
            });
            f = {{"oneOf", alts}};
        }
        if (spec.contains("drop")) {
            const std::set<std::string> drop = spec["drop"].get<std::set<std::string>>();
            eachObject(f, [&](Json& o) {
                for (const auto& k : drop) o["properties"].erase(k);
                removeRequired(o, [&](const std::string& k) { return drop.count(k) > 0; });
            });
        }
        if (spec.contains("keep")) {
            const std::set<std::string> keep = spec["keep"].get<std::set<std::string>>();
            eachObject(f, [&](Json& o) {
                Json props = Json::object();
                for (auto it = o["properties"].begin(); it != o["properties"].end(); ++it)
                    if (keep.count(it.key())) props[it.key()] = it.value();
                o["properties"] = props;
                removeRequired(o, [&](const std::string& k) { return !keep.count(k); });
            });
        }
        if (spec.contains("set"))
            eachObject(f, [&](Json& o) {
                for (auto it = spec["set"].begin(); it != spec["set"].end(); ++it) o["properties"][it.key()] = it.value();
            });
        if (spec.contains("optional")) {
            const Json& opt = spec["optional"];
            eachObject(f, [&](Json& o) {
                const Json kind = o["properties"].contains("type") ? o["properties"]["type"].value("const", Json()) : Json();
                auto listed = [&](const Json& list, const std::string& k) {
                    return list.is_array() && std::find(list.begin(), list.end(), Json(k)) != list.end();
                };
                removeRequired(o, [&](const std::string& k) {
                    if (opt == true || listed(opt, k)) return true;
                    if (!opt.is_object()) return false;
                    return listed(opt.value("*", Json()), k) || (kind.is_string() && listed(opt.value(kind.get<std::string>(), Json()), k));
                });
            });
        }
        if (spec.value("nullable", false))
            eachObject(f, [&](Json& o) {
                for (auto it = o["properties"].begin(); it != o["properties"].end(); ++it) {
                    Json w = {{"anyOf", Json::array({it.value(), {{"type", "null"}}})}};
                    if (it.value().contains("description")) w["description"] = it.value()["description"];
                    it.value() = w;
                }
            });
        if (spec.value("union", false) && f.contains("oneOf")) {
            Json props = Json::object();
            eachObject(f, [&](Json& o) {
                for (auto it = o["properties"].begin(); it != o["properties"].end(); ++it)
                    if (!props.contains(it.key())) props[it.key()] = it.value();
            });
            Json u = {{"type", "object"}, {"additionalProperties", false}, {"properties", props}};
            if (f.contains("description")) u["description"] = f["description"];
            f = u;
        }
        if (spec.value("refKinds", false))
            eachObject(f, [&](Json& o) {
                const Json kind = o["properties"].contains("type") ? o["properties"]["type"].value("const", Json()) : Json();
                if (!kind.is_string() || !o["properties"].contains("refs")) return;
                std::string text;
                for (const auto& sig : sketch::refSignatureNames(kind.get<std::string>())) {
                    std::string one;
                    for (const auto& n : sig) one += (one.empty() ? "" : ", ") + n;
                    text += (text.empty() ? "" : " or ") + ("[" + one + "]");
                }
                if (!text.empty()) o["properties"]["refs"]["description"] = "kinds by place: " + text;
            });
        std::map<std::string, std::string> targets;
        if (spec.contains("rename"))
            for (auto it = spec["rename"].begin(); it != spec["rename"].end(); ++it) targets[it.key()] = it.value().get<std::string>();
        if (spec.contains("aux") && f.contains("oneOf")) {
            bool feature = false;
            for (const auto& v : f["oneOf"]) feature = feature || (v.contains("properties") && v["properties"].contains("feature"));
            if (feature) f["oneOf"].push_back(refTo("auxRef"));
        }
        if (spec.contains("aux"))
            for (const auto& a : spec["aux"]) {
                const std::string d = a.get<std::string>();
                Json withAux = def(d);
                withAux["oneOf"].push_back(refTo("auxRef"));
                defs_[d + "+aux"] = withAux;
                targets[d] = d + "+aux";
            }
        if (!targets.empty()) {
            std::map<std::string, bool> memo;
            f = renamed(f, targets, name, memo);
        }
        if (spec.contains("description")) f["description"] = spec["description"];
        return f;
    }
};

void tableEnumerations(Json& defs) {
    Json standards = Json::array(), types = Json::array();
    std::set<std::string> seen;
    for (const auto& s : pmi::weldTypes()["standards"]) {
        standards.push_back(s["id"]);
        for (const auto& t : s["types"])
            if (seen.insert(t["type"].get<std::string>()).second) types.push_back(t["type"]);
    }
    defs["weldStandard"] = {{"enum", standards}, {"description", "a standard of the weld type table (sheet.weldTypeTable)"}};
    defs["weldType"] = {{"enum", types},
                        {"description", "a type of the standard `standard` (sheet.weldTypeTable {standard, joint}); its row says whether "
                                        "leg is required (required), optional or not allowed (none)"}};
    if (defs.contains("weld") && defs["weld"].contains("properties")) {
        defs["weld"]["properties"]["standard"] = refTo("weldStandard");
        defs["weld"]["properties"]["type"] = refTo("weldType");
    }
    Json sizes = Json::array();
    for (const auto& r : regen::holeTables()["sizes"]) sizes.push_back(r["size"]);
    defs["holeSize"] = {{"enum", sizes}, {"description", "a size of the built-in hole table"}};
    if (defs.contains("holeFeature") && defs["holeFeature"].contains("properties") && defs["holeFeature"]["properties"].contains("size"))
        defs["holeFeature"]["properties"]["size"] = refTo("holeSize");
}

void markFileReferences(Json& s) {
    if (s.is_array()) {
        for (auto& x : s) markFileReferences(x);
        return;
    }
    if (!s.is_object()) return;
    if (s.contains("properties") && s["properties"].is_object() && s["properties"].contains("file") && s["properties"].contains("element") &&
        s["properties"]["file"].is_object() && s["properties"]["file"].value("type", "") == "string")
        s["properties"]["file"]["format"] = "filePath";
    for (auto it = s.begin(); it != s.end(); ++it)
        if (it.value().is_structured()) markFileReferences(it.value());
}

Json buildDefinitions() {
    Json defs = Json::object();
    importSchema(defs, doc::documentSchemaJson(), "document", "");
    importSchema(defs, solutions::solutionSchemaJson(), "solution", "solution.");
    tableEnumerations(defs);
    const Json& n = notes();
    if (n.contains("forms")) Forms(defs, n["forms"]).buildAll();
    markFileReferences(defs);
    return defs;
}

std::string dumpShort(const Json& v) {
    std::string s = v.dump();
    return s.size() > 60 ? s.substr(0, 57) + "..." : s;
}

const std::regex& compiled(const std::string& pattern) {
    static std::mutex mu;
    static std::map<std::string, std::regex> cache;
    std::lock_guard<std::mutex> lock(mu);
    auto it = cache.find(pattern);
    if (it == cache.end()) it = cache.emplace(pattern, std::regex(pattern, std::regex::ECMAScript)).first;
    return it->second;
}

const char* jsonKind(const Json& j) {
    if (j.is_null()) return "null";
    if (j.is_boolean()) return "boolean";
    if (j.is_string()) return "string";
    if (j.is_array()) return "array";
    if (j.is_object()) return "object";
    if (j.is_number()) return "number";
    return "value";
}

bool typeOk(const std::string& t, const Json& v) {
    if (t == "object") return v.is_object();
    if (t == "array") return v.is_array();
    if (t == "string") return v.is_string();
    if (t == "boolean") return v.is_boolean();
    if (t == "null") return v.is_null();
    if (t == "number") return v.is_number();
    if (t == "integer") return v.is_number() && std::isfinite(v.get<double>()) && std::floor(v.get<double>()) == v.get<double>();
    return true;
}

bool same(const Json& a, const Json& b) {
    if (a.is_number() && b.is_number()) return a.get<double>() == b.get<double>();
    return a == b;
}

size_t codePoints(const std::string& s) {
    size_t n = 0;
    for (unsigned char c : s)
        if ((c & 0xC0) != 0x80) ++n;
    return n;
}

std::string pointerKey(const std::string& key) {
    std::string out;
    for (char c : key) {
        if (c == '~') out += "~0";
        else if (c == '/') out += "~1";
        else out += c;
    }
    return out;
}

void leafVariants(const Json& s, std::vector<const Json*>& out) {
    const Json& r = resolved(s);
    const char* key = r.contains("oneOf") ? "oneOf" : r.contains("anyOf") && !r.contains("properties") ? "anyOf" : nullptr;
    if (!key) {
        out.push_back(&r);
        return;
    }
    for (const auto& v : r[key]) leafVariants(v, out);
}

std::string variantName(const Json& v) {
    if (v.contains("properties")) {
        for (const char* k : {"type", "mode", "kind"})
            if (v["properties"].contains(k)) {
                const Json& t = v["properties"][k];
                if (t.contains("const")) return std::string(k) + ": " + t["const"].dump();
                if (t.contains("enum")) return std::string(k) + ": " + t["enum"].dump();
            }
        if (v.contains("required") && !v["required"].empty()) {
            std::string out = "{";
            for (const auto& r : v["required"]) out += (out.size() > 1 ? ", " : "") + r.get<std::string>();
            return out + "}";
        }
        return "object";
    }
    if (v.contains("const")) return v["const"].dump();
    if (v.contains("enum")) return v["enum"].dump();
    if (v.contains("type") && v["type"].is_string()) return v["type"].get<std::string>();
    if (v.contains("pattern")) return "string " + v["pattern"].get<std::string>();
    return "value";
}

std::optional<Mismatch> check(const Json& s0, const Json& v, const std::string& path, int depth);

bool keyChoice(const Json& s, const char* key) {
    if (!s.contains(key) || !s[key].is_array() || s[key].empty()) return false;
    for (const auto& x : s[key]) {
        if (!x.is_object() || !x.contains("required") || !x["required"].is_array() || x["required"].empty()) return false;
        for (auto it = x.begin(); it != x.end(); ++it)
            if (it.key() != "required" && it.key() != "description") return false;
    }
    return true;
}

std::optional<Mismatch> checkKeyChoice(const Json& variants, const Json& v, const std::string& path, bool exactlyOne) {
    std::vector<std::string> allowed;
    size_t present = 0;
    for (const auto& x : variants) {
        bool all = true;
        std::string keys;
        for (const auto& r : x["required"]) {
            keys += (keys.empty() ? "" : ", ") + r.get<std::string>();
            all = all && v.contains(r.get<std::string>());
        }
        present += all ? 1 : 0;
        allowed.push_back(keys);
    }
    std::string list;
    for (const auto& a : allowed) list += (list.empty() ? "" : ", ") + a;
    if (present == 0) return Mismatch{path, "missing required key: one of " + list, allowed};
    if (exactlyOne && present > 1) return Mismatch{path, "exactly one of " + list, allowed};
    return std::nullopt;
}

std::optional<Mismatch> checkVariants(const Json& s, const Json& v, const std::string& path, int depth) {
    std::vector<const Json*> variants;
    leafVariants(s, variants);
    std::vector<const Json*> cands = variants;
    if (v.is_object()) {
        for (const char* key : {"type", "mode", "kind"}) {
            std::vector<std::string> values;
            std::vector<const Json*> hits;
            bool used = false;
            for (const Json* c : cands) {
                if (!c->contains("properties") || !(*c)["properties"].contains(key)) continue;
                const Json& t = (*c)["properties"][key];
                if (!t.contains("const") && !t.contains("enum")) continue;
                used = true;
                const Json list = t.contains("const") ? Json::array({t["const"]}) : t["enum"];
                bool hit = false;
                for (const auto& x : list) {
                    values.push_back(x.is_string() ? x.get<std::string>() : x.dump());
                    hit = hit || (v.contains(key) && same(x, v[key]));
                }
                if (hit) hits.push_back(c);
            }
            if (!used) continue;
            std::sort(values.begin(), values.end());
            values.erase(std::unique(values.begin(), values.end()), values.end());
            if (!v.contains(key)) {
                std::vector<const Json*> free;
                for (const Json* c : cands) {
                    const Json req = c->value("required", Json::array());
                    if (std::find(req.begin(), req.end(), Json(key)) == req.end()) free.push_back(c);
                }
                if (free.empty()) return Mismatch{path, std::string("missing key ") + key, values};
                cands = free;
                continue;
            }
            if (hits.empty()) return Mismatch{path + "/" + key, "unknown " + std::string(key) + " " + dumpShort(v[key]), values};
            cands = hits;
        }
        if (cands.size() == 1 || cands.size() < variants.size()) return check(*cands.front(), v, path, depth + 1);
    }
    std::optional<Mismatch> only;
    int sameKind = 0;
    for (const Json* c : cands) {
        auto m = check(*c, v, path, depth + 1);
        if (!m) return std::nullopt;
        const bool kindFits = !c->contains("type") || !(*c)["type"].is_string() || typeOk((*c)["type"].get<std::string>(), v) ||
                              ((*c)["type"] == "integer" && v.is_number());
        const bool constFits = !c->contains("const") || (*c)["const"].type() == v.type();
        if (kindFits && constFits && !(c->contains("type") && (*c)["type"] == "null")) {
            ++sameKind;
            only = m;
        }
    }
    if (sameKind == 1 && only) return only;
    std::vector<std::string> names;
    for (const Json* c : cands) names.push_back(variantName(*c));
    return Mismatch{path, "matches none of the forms", names};
}

std::optional<Mismatch> check(const Json& s0, const Json& v, const std::string& path, int depth) {
    if (depth > 200) return std::nullopt;
    const Json& s = resolved(s0);
    if (!s.is_object()) return std::nullopt;
    if (v.is_object())
        for (const char* key : {"oneOf", "anyOf"})
            if (keyChoice(s, key)) return checkKeyChoice(s[key], v, path, std::string(key) == "oneOf");
    if (s.contains("oneOf") || (s.contains("anyOf") && !s.contains("properties"))) return checkVariants(s, v, path, depth);
    if (s.contains("const") && !same(s["const"], v)) return Mismatch{path, "expected " + s["const"].dump() + ", got " + dumpShort(v), {s["const"].dump()}};
    if (s.contains("enum")) {
        bool found = false;
        std::vector<std::string> values;
        for (const auto& e : s["enum"]) {
            found = found || same(e, v);
            values.push_back(e.is_string() ? e.get<std::string>() : e.dump());
        }
        if (!found) return Mismatch{path, "value " + dumpShort(v) + " not allowed", values};
    }
    if (s.contains("type") && s["type"].is_string() && !typeOk(s["type"].get<std::string>(), v))
        return Mismatch{path, "expected " + s["type"].get<std::string>() + ", got " + jsonKind(v), {s["type"].get<std::string>()}};
    if (v.is_string()) {
        const std::string str = v.get<std::string>();
        if (s.contains("minLength") && codePoints(str) < s["minLength"].get<size_t>())
            return Mismatch{path, "string shorter than " + s["minLength"].dump(), {}};
        if (s.contains("maxLength") && codePoints(str) > s["maxLength"].get<size_t>())
            return Mismatch{path, "string longer than " + s["maxLength"].dump(), {}};
        if (s.contains("pattern") && !std::regex_search(str, compiled(s["pattern"].get<std::string>())))
            return Mismatch{path, "value " + dumpShort(v) + " does not match the form", {s["pattern"].get<std::string>()}};
    }
    if (v.is_number()) {
        const double d = v.get<double>();
        if (s.contains("minimum") && d < s["minimum"].get<double>()) return Mismatch{path, "below the minimum " + s["minimum"].dump(), {}};
        if (s.contains("maximum") && d > s["maximum"].get<double>()) return Mismatch{path, "above the maximum " + s["maximum"].dump(), {}};
        if (s.contains("exclusiveMinimum") && d <= s["exclusiveMinimum"].get<double>())
            return Mismatch{path, "must be above " + s["exclusiveMinimum"].dump(), {}};
        if (s.contains("exclusiveMaximum") && d >= s["exclusiveMaximum"].get<double>())
            return Mismatch{path, "must be below " + s["exclusiveMaximum"].dump(), {}};
    }
    if (v.is_array()) {
        if (s.contains("minItems") && v.size() < s["minItems"].get<size_t>()) return Mismatch{path, "fewer than " + s["minItems"].dump() + " items", {}};
        if (s.contains("maxItems") && v.size() > s["maxItems"].get<size_t>()) return Mismatch{path, "more than " + s["maxItems"].dump() + " items", {}};
        if (s.value("uniqueItems", false))
            for (size_t i = 0; i < v.size(); ++i)
                for (size_t j = 0; j < i; ++j)
                    if (v[i] == v[j]) return Mismatch{path + "/" + std::to_string(i), "repeated item", {}};
        const size_t prefix = s.contains("prefixItems") ? s["prefixItems"].size() : 0;
        for (size_t i = 0; i < v.size(); ++i) {
            const Json* item = i < prefix ? &s["prefixItems"][i] : s.contains("items") ? &s["items"] : nullptr;
            if (item)
                if (auto m = check(*item, v[i], path + "/" + std::to_string(i), depth + 1)) return m;
        }
    }
    if (v.is_object()) {
        static const Json empty = Json::object();
        const Json& props = s.contains("properties") ? s["properties"] : empty;
        std::vector<std::string> keys;
        for (auto it = props.begin(); it != props.end(); ++it) keys.push_back(it.key());
        if (s.contains("required"))
            for (const auto& r : s["required"])
                if (!v.contains(r.get<std::string>())) return Mismatch{path + "/" + pointerKey(r.get<std::string>()), "missing required key " + r.get<std::string>(), keys};
        if (s.contains("minProperties") && v.size() < s["minProperties"].get<size_t>()) return Mismatch{path, "too few keys", keys};
        if (s.contains("maxProperties") && v.size() > s["maxProperties"].get<size_t>()) return Mismatch{path, "too many keys", keys};
        for (auto it = v.begin(); it != v.end(); ++it) {
            const std::string at = path + "/" + pointerKey(it.key());
            if (props.contains(it.key())) {
                if (auto m = check(props[it.key()], it.value(), at, depth + 1)) return m;
                continue;
            }
            if (s.contains("propertyNames"))
                if (auto m = check(s["propertyNames"], it.key(), at, depth + 1)) return Mismatch{at, "key not allowed: " + m->detail, m->allowed};
            if (s.contains("additionalProperties")) {
                const Json& ap = s["additionalProperties"];
                if (ap == false) return Mismatch{at, "unknown key " + it.key(), keys};
                if (ap.is_object())
                    if (auto m = check(ap, it.value(), at, depth + 1)) return m;
            }
        }
        if (s.contains("dependentRequired"))
            for (auto it = s["dependentRequired"].begin(); it != s["dependentRequired"].end(); ++it)
                if (v.contains(it.key()))
                    for (const auto& r : it.value())
                        if (!v.contains(r.get<std::string>()))
                            return Mismatch{path + "/" + pointerKey(it.key()), it.key() + " only with " + r.get<std::string>(), {r.get<std::string>()}};
    }
    if (s.contains("allOf"))
        for (const auto& sub : s["allOf"])
            if (auto m = check(sub, v, path, depth + 1)) return m;
    return std::nullopt;
}

void closure(const std::string& name, std::set<std::string>& out) {
    if (!out.insert(name).second) return;
    const Json& d = definitions();
    if (!d.contains(name)) return;
    std::vector<std::string> refs;
    collectRefs(d[name], refs);
    for (const auto& r : refs) closure(r, out);
}

}

const Json& notes() {
    static const Json n = parseEmbedded(kNotesData, sizeof(kNotesData));
    return n;
}

const Json& definitions() {
    static const Json d = [] {
        Json all = buildDefinitions();
        dropReferences(all);
        for (auto it = all.begin(); it != all.end(); ++it) annotateUnits(it.value(), "$defs/" + it.key());
        return all;
    }();
    return d;
}

const Json& resolved(const Json& schema) {
    const Json* s = &schema;
    for (int i = 0; i < 64 && isDefRef(*s); ++i) {
        const Json& d = definitions();
        const std::string name = refName(*s);
        if (!d.contains(name)) break;
        s = &d[name];
    }
    return *s;
}

std::set<std::string> referencedDefinitions(const Json& schema) {
    std::vector<std::string> refs;
    collectRefs(schema, refs);
    std::set<std::string> out;
    for (const auto& r : refs) closure(r, out);
    return out;
}

namespace {

bool refNameChar(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' || c == '.' || c == '/'; }
bool upperOrDigit(char c) { return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'); }

size_t taskIdEnd(const std::string& t, size_t i) {
    if (i >= t.size() || !(t[i] >= 'A' && t[i] <= 'Z')) return i;
    if (i > 0 && (refNameChar(t[i - 1]) || t[i - 1] == '`')) return i;
    size_t j = i;
    int parts = 1;
    bool digit = false;
    auto word = [&] {
        for (; j < t.size() && upperOrDigit(t[j]); ++j)
            if (std::isdigit(static_cast<unsigned char>(t[j]))) digit = true;
    };
    word();
    while (j + 1 < t.size() && t[j] == '-' && upperOrDigit(t[j + 1])) {
        ++j;
        word();
        ++parts;
    }
    const size_t dash = t.find('-', i);
    const bool twoParts = parts == 2 && dash - i >= 2 && j - dash >= 3 &&
                          std::all_of(t.begin() + long(i), t.begin() + long(dash), [](char c) { return c >= 'A' && c <= 'Z'; }) &&
                          std::all_of(t.begin() + long(dash) + 1, t.begin() + long(j), [](char c) { return c >= '0' && c <= '9'; });
    if (!((parts >= 3 && digit) || twoParts)) return i;
    while (j < t.size() && (std::islower(static_cast<unsigned char>(t[j])) || std::isdigit(static_cast<unsigned char>(t[j])))) ++j;
    if (j < t.size() && (refNameChar(t[j]) || t[j] == '`')) return i;
    return j;
}

bool startsWith(const std::string& t, size_t i, const char* s) { return t.compare(i, std::strlen(s), s) == 0; }

size_t sectionEnd(const std::string& t, size_t i) {
    while (i < t.size() && t[i] != ' ' && t[i] != ',' && t[i] != ';' && t[i] != ')' && t[i] != ']') ++i;
    return i;
}

size_t referenceTail(const std::string& t, size_t j) {
    for (;;) {
        size_t k = j;
        while (k < t.size() && t[k] == ' ') ++k;
        if (startsWith(t, k, "§")) {
            k += std::strlen("§");
            while (k < t.size() && t[k] == ' ') ++k;
            j = sectionEnd(t, k);
            continue;
        }
        if (startsWith(t, k, ", §")) {
            j = k + 1;
            continue;
        }
        if (startsWith(t, k, "п. ")) {
            k += std::strlen("п. ");
            j = sectionEnd(t, k);
            continue;
        }
        if (startsWith(t, k, "«") && k > j) {
            const size_t close = t.find("»", k);
            if (close != std::string::npos && t.find(' ', k) != std::string::npos && close - k < 120) {
                j = close + std::strlen("»");
                continue;
            }
        }
        return j;
    }
}

}

std::string withoutReferences(const std::string& text) {
    std::vector<std::pair<size_t, size_t>> spans;
    for (size_t i = 0; i < text.size();) {
        size_t start = i, end = i;
        if (text[i] == '[') {
            const size_t close = text.find("](", i);
            const size_t paren = close == std::string::npos ? close : text.find(')', close);
            if (close != std::string::npos && paren != std::string::npos && close >= i + 4 && text.compare(close - 3, 3, ".md") == 0 &&
                std::all_of(text.begin() + long(i) + 1, text.begin() + long(close), refNameChar))
                end = paren + 1;
        } else if (refNameChar(text[i]) && (i == 0 || !refNameChar(text[i - 1]))) {
            size_t j = i;
            while (j < text.size() && refNameChar(text[j])) ++j;
            size_t name = j;
            while (name > i && text[name - 1] == '.') --name;
            if (name >= i + 4 && text.compare(name - 3, 3, ".md") == 0) end = name;
        }
        if (end > start) {
            end = referenceTail(text, end);
            if (start >= std::strlen("см. ") && text.compare(start - std::strlen("см. "), std::strlen("см. "), "см. ") == 0) start -= std::strlen("см. ");
            spans.emplace_back(start, end);
            i = end;
            continue;
        }
        if (const size_t e = taskIdEnd(text, i); e > i) {
            spans.emplace_back(i, e);
            i = e;
            continue;
        }
        ++i;
    }
    if (spans.empty()) return text;
    std::string out;
    size_t at = 0;
    for (auto [s, e] : spans) {
        std::string before = text.substr(at, s - at);
        bool dropped = false;
        for (const char* sep : {", ", "; ", " "})
            if (before.size() >= std::strlen(sep) && before.compare(before.size() - std::strlen(sep), std::strlen(sep), sep) == 0 &&
                (std::strcmp(sep, " ") != 0 || before.empty() || before.back() != '(')) {
                const std::string trimmed = before.substr(0, before.size() - std::strlen(sep));
                if (trimmed.empty() || trimmed.back() != '(') {
                    before = trimmed;
                    dropped = true;
                }
                break;
            }
        out += before;
        at = e;
        if (!dropped)
            for (const char* sep : {", ", "; "})
                if (text.compare(at, std::strlen(sep), sep) == 0) {
                    at += std::strlen(sep);
                    break;
                }
    }
    out += text.substr(at);
    for (bool changed = true; changed;) {
        changed = false;
        for (const auto& [from, to] : std::vector<std::pair<std::string, std::string>>{
                 {" ()", ""}, {"( ", "("}, {" )", ")"}, {"(, ", "("}, {"(; ", "("}, {", )", ")"}, {"; )", ")"}, {"  ", " "}, {" ,", ","}, {" ;", ";"}, {",,", ","}}) {
            for (size_t p = out.find(from); p != std::string::npos; p = out.find(from, p)) {
                out.replace(p, from.size(), to);
                changed = true;
            }
        }
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

void dropReferences(Json& schema) {
    if (schema.is_object()) {
        for (auto it = schema.begin(); it != schema.end(); ++it) {
            if (it.key() == "description" && it.value().is_string()) it.value() = withoutReferences(it.value().get<std::string>());
            else dropReferences(it.value());
        }
    } else if (schema.is_array()) {
        for (auto& v : schema) dropReferences(v);
    }
}

namespace {

bool numericSchema(const Json& s) {
    if (!s.is_object()) return false;
    auto numeric = [](const Json& t) { return t == "number" || t == "integer"; };
    if (s.contains("type")) {
        const Json& t = s["type"];
        if (numeric(t)) return true;
        if (t.is_array())
            for (const auto& x : t)
                if (numeric(x)) return true;
    }
    for (const char* k : {"anyOf", "oneOf"})
        if (s.contains(k) && s[k].is_array())
            for (const auto& x : s[k])
                if (x.is_object() && x.contains("type") && numeric(x["type"])) return true;
    return false;
}

void annotateUnitsAt(Json& o, const std::string& owner, const Json& units) {
    if (o.is_array()) {
        for (auto& v : o) annotateUnitsAt(v, owner, units);
        return;
    }
    if (!o.is_object()) return;
    std::string own = owner;
    if (o.contains("properties") && o["properties"].is_object()) {
        const Json& props = o["properties"];
        if (o.contains("title") && o["title"].is_string()) own = o["title"].get<std::string>();
        else if (props.contains("type") && props["type"].is_object() && props["type"].contains("const") && props["type"]["const"].is_string())
            own = "#" + props["type"]["const"].get<std::string>();
        for (auto it = o["properties"].begin(); it != o["properties"].end(); ++it) {
            if (!numericSchema(it.value())) continue;
            const Json* unit = nullptr;
            for (const std::string& key : {own, owner})
                if (!unit && units.contains(key) && units[key].contains(it.key())) unit = &units[key][it.key()];
            if (!unit || !unit->is_string()) continue;
            const std::string d = it.value().value("description", std::string());
            it.value()["description"] = d.empty() ? unit->get<std::string>() : d + "; " + unit->get<std::string>();
        }
    }
    for (auto it = o.begin(); it != o.end(); ++it)
        if (!(it.key() == "description" && it.value().is_string())) annotateUnitsAt(it.value(), own, units);
}

}

void annotateUnits(Json& schema, const std::string& owner) {
    static const Json none = Json::object();
    const Json& units = notes().contains("units") ? notes()["units"] : none;
    annotateUnitsAt(schema, owner, units);
}

Json definitionsOf(const Json& schema) {
    Json out = Json::object();
    const Json& d = definitions();
    for (const auto& name : referencedDefinitions(schema))
        if (d.contains(name)) out[name] = d[name];
    return out;
}

std::optional<Mismatch> mismatch(const Json& schema, const Json& value, const std::string& path) { return check(schema, value, path, 0); }

Json expandSetup(const Json& setup) {
    Json out = Json::array();
    std::function<void(const Json&, int)> add = [&](const Json& list, int depth) {
        if (!list.is_array() || depth > 16) return;
        for (const auto& step : list) {
            if (step.is_string() && step.get<std::string>().rfind('@', 0) == 0) {
                const std::string name = step.get<std::string>().substr(1);
                if (notes().contains("setups") && notes()["setups"].contains(name)) add(notes()["setups"][name], depth + 1);
            } else {
                out.push_back(step);
            }
        }
    };
    add(setup, 0);
    return out;
}

}
