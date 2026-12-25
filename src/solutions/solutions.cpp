// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "solutions/solutions.h"
#include "solutions/format_version.h"

#include "base_util/files.h"
#include "base_util/charconv.h"
#include "base_ids/hash.h"
#include "base_util/number_format.h"
#include "base_util/package_fs.h"
#include "base_util/strings.h"
#include "doc/schema.h"
#include "doc/table_text.h"
#include "expr/expression.h"
#include "doc/model.h"
#include "library/texts.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <numbers>
#include <fstream>
#include <set>
#include <sstream>

namespace construe::solutions {

namespace fs = std::filesystem;

namespace {

const unsigned char kSolutionSchemaData[] = {
#include "solutions/solution_schema_data.inc"
};

const doc::Schema& solutionSchema() {
    static const doc::Schema s = doc::embeddedSchema(kSolutionSchemaData, sizeof(kSolutionSchemaData));
    return s;
}

}

const Json& solutionSchemaJson() {
    static const Json j = [] {
        Json r = Json::parse(std::string(reinterpret_cast<const char*>(kSolutionSchemaData), sizeof(kSolutionSchemaData)),
                             nullptr, false);
        return r.is_discarded() ? Json::object() : r;
    }();
    return j;
}

namespace {

bool isFieldText(const std::string& f) {
    size_t i = 0;
    while (i < f.size() && std::isalpha(static_cast<unsigned char>(f[i]))) ++i;
    const size_t letters = i;
    while (i < f.size() && std::isdigit(static_cast<unsigned char>(f[i]))) ++i;
    return letters >= 1 && letters <= 2 && i == f.size() && i - letters >= 1 && i - letters <= 2;
}

Error solError(const char* code, const std::string& field, const std::string& name = {}) {
    Error e(code);
    e.with("field", field);
    if (!name.empty()) e.with("name", name);
    return e;
}

std::optional<std::pair<std::string, std::string>> fitReference(const std::string& fit) {
    if (fit.size() < 5 || fit.front() != '{' || fit.back() != '}') return std::nullopt;
    const std::string body = fit.substr(1, fit.size() - 2);
    const size_t dot = body.find('.');
    if (dot == std::string::npos || dot == 0 || dot + 1 == body.size() || body.find_first_of("{}") != std::string::npos) return std::nullopt;
    const std::string row = body.substr(0, dot);
    if (std::isdigit(static_cast<unsigned char>(row[0]))) return std::nullopt;
    for (char ch : row)
        if (!(std::isalnum(static_cast<unsigned char>(ch)) || ch == '_')) return std::nullopt;
    return std::pair<std::string, std::string>{row, body.substr(dot + 1)};
}

Error schemaDetail(const std::string& field, const std::string& detail, const std::string& name = {}) {
    Error e = solError("SOL_DESCRIPTION_SCHEMA", field, name);
    e.with("detail", detail);
    return e;
}

bool isIdent(const std::string& s) {
    if (s.empty() || !(std::isalpha(static_cast<unsigned char>(s[0])) || s[0] == '_')) return false;
    for (char c : s)
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_')) return false;
    return true;
}

std::string kindChoice(const std::string& name) {
    constexpr const char* suffix = ".kind";
    if (name.size() <= 5 || name.compare(name.size() - 5, 5, suffix) != 0) return {};
    return name.substr(0, name.size() - 5);
}

const std::set<std::string> kPackParts = {"pack", "packFirst", "packLast", "packButLast"};
const std::set<std::string> kWhereOps = {"=", "!=", "<", "<=", ">", ">=", "contains"};

Status checkStructure(const Json& j) {
    auto has = [](const Json& o, const char* k) { return o.contains(k); };
    for (const char* arr : {"inputs", "choices", "tables", "outputs"})
        if (j.contains(arr))
            for (size_t i = 0; i < j[arr].size(); ++i) {
                const std::string id = j[arr][i]["id"];
                if (id == "pack" || expr::isReservedName(id))
                    return schemaDetail("/" + std::string(arr) + "/" + std::to_string(i) + "/id", "reserved name", id);
            }
    for (size_t i = 0; i < j["inputs"].size(); ++i) {
        const Json& in = j["inputs"][i];
        const std::string p = "/inputs/" + std::to_string(i);
        if ((in["type"] == "point") != has(in, "face")) return schemaDetail(p, "face only and always for a point", "face");
        if (in["type"] == "edge" && j["formatVersion"] < 3) return schemaDetail(p + "/type", "version");
    }
    if (const Json& f = j["frame"]; f.contains("along")) {
        if (j["formatVersion"] < 4) return schemaDetail("/frame/along", "version");
        for (const char* k : {"axis", "point", "edge", "split", "packEnd"})
            if (f.contains(k)) return schemaDetail("/frame", "along without axis, point, edge, split, packEnd", k);
    }
    if (const Json& f = j["frame"]; f.contains("toward")) {
        if (j["formatVersion"] < 4) return schemaDetail("/frame/toward", "version");
        for (const char* k : {"along", "edge", "split"})
            if (f.contains(k)) return schemaDetail("/frame", "toward without along, edge, split", k);
    }
    if (const Json& f = j["frame"]; f.contains("split") || f.contains("edge")) {
        if (j["formatVersion"] < 3) return schemaDetail(f.contains("split") ? "/frame/split" : "/frame/edge", "version");
        if (f.contains("split") && !f.contains("axis")) return schemaDetail("/frame", "split with axis", "split");
        if (f.contains("edge"))
            for (const char* k : {"axis", "point", "packEnd", "split"})
                if (f.contains(k)) return schemaDetail("/frame", "edge frame", k);
    }
    if (const Json& f = j["frame"]; f.contains("along")) {
        if (j["formatVersion"] < 4) return schemaDetail("/frame/along", "version");
        for (const char* k : {"axis", "point", "edge", "split", "packEnd"})
            if (f.contains(k)) return schemaDetail("/frame", "along without axis, point, edge, split, packEnd", k);
    }
    if (j.contains("choices"))
        for (size_t i = 0; i < j["choices"].size(); ++i) {
            const Json& c = j["choices"][i];
            const std::string p = "/choices/" + std::to_string(i);
            const std::string t = c["type"];
            const bool opts = t == "table" || t == "list";
            if (has(c, "query") && t != "table") return schemaDetail(p, "query only for table", "query");
            if (opts != (has(c, "options") || has(c, "query"))) return schemaDetail(p, "options only and always for table and list", "options");
            if (has(c, "labels") && (!opts || c["labels"].size() != c["options"].size())) return schemaDetail(p, "a label per option", "labels");
            if ((t == "value") != has(c, "from")) return schemaDetail(p, "from only and always for value", "from");
            if (has(c, "label") && t != "value") return schemaDetail(p, "label only for value", "label");
            if (has(c, "default") && !c["default"].is_string() && !c["default"].is_boolean())
                return schemaDetail(p + "/default", "string or boolean");
            if (has(c, "variants")) {
                const auto& all = j["choices"];
                const bool ok = t == "bool" && std::any_of(all.begin(), all.end(), [&](const Json& o) {
                                    return o["id"] == c["variants"] && o["type"] == "table";
                                });
                if (!ok) return schemaDetail(p + "/variants", "a table choice, for a bool only", "variants");
            }
            if (has(c, "auto")) {
                const auto& all = j["choices"];
                const bool boolOk = std::any_of(all.begin(), all.end(), [&](const Json& o) {
                    return o["id"] == c["auto"]["choice"] && o["type"] == "bool" && !o.contains("variants");
                });
                bool rowOk = false;
                if (j.contains("rules"))
                    for (const auto& r : j["rules"]) rowOk = rowOk || (r.contains("select") && r["select"] == c["auto"]["row"]);
                if (t != "value" || !boolOk || !rowOk) return schemaDetail(p + "/auto", "a bool choice and a select rule, for a value only", "auto");
            }
        }
    if (j.contains("tables"))
        for (size_t i = 0; i < j["tables"].size(); ++i) {
            const Json& t = j["tables"][i];
            if (int(has(t, "library")) + int(has(t, "file")) + int(has(t, "builtin")) != 1)
                return schemaDetail("/tables/" + std::to_string(i), "exactly one of library, file, builtin");
            if (has(t, "builtin") && t["builtin"] == "tapDrills" && j["formatVersion"] < 2)
                return schemaDetail("/tables/" + std::to_string(i) + "/builtin", "version");
        }
    auto checkWhen = [&](const Json& o, const std::string& p) -> Status {
        if (!o.contains("when")) return okStatus();
        for (size_t k = 0; k < o["when"].size(); ++k) {
            const Json& w = o["when"][k];
            const std::string wp = p + "/when/" + std::to_string(k);
            if (!w[0].is_string() || !(isIdent(w[0].get<std::string>()) || isIdent(kindChoice(w[0].get<std::string>()))))
                return schemaDetail(wp + "/0", "choice id");
            if (!(w[1] == "=" || w[1] == "!=")) return schemaDetail(wp + "/1", "= or !=");
            if (!w[2].is_string() && !w[2].is_boolean()) return schemaDetail(wp + "/2", "string or boolean");
        }
        return okStatus();
    };
    if (j.contains("choices"))
        for (size_t i = 0; i < j["choices"].size(); ++i)
            if (j["choices"][i].contains("query"))
                for (size_t q = 0; q < j["choices"][i]["query"].size(); ++q)
                    if (auto s = checkWhen(j["choices"][i]["query"][q], "/choices/" + std::to_string(i) + "/query/" + std::to_string(q)); !s) return s;
    if (j.contains("frame") && j["frame"].contains("packEndRequired") && j["frame"]["packEndRequired"].is_array())
        for (size_t i = 0; i < j["frame"]["packEndRequired"].size(); ++i)
            if (auto s = checkWhen(Json{{"when", j["frame"]["packEndRequired"][i]}}, "/frame/packEndRequired/" + std::to_string(i)); !s)
                return s;
    if (j.contains("rules"))
        for (size_t i = 0; i < j["rules"].size(); ++i) {
            const Json& r = j["rules"][i];
            const std::string p = "/rules/" + std::to_string(i);
            const bool let = has(r, "let"), sel = has(r, "select"), chk = has(r, "check");
            if (int(let) + int(sel) + int(chk) != 1) return schemaDetail(p, "exactly one of let, select, check");
            if (chk) {
                const bool range = r["check"] == "range";
                if (range && j["formatVersion"] < 3) return schemaDetail(p + "/check", "version");
                if (range) {
                    for (const char* k : {"value", "min", "max"})
                        if (!has(r, k)) return schemaDetail(p, "check: value, min, max", k);
                    for (const char* k : {"fastener", "nut"})
                        if (has(r, k)) return schemaDetail(p, "not for range", k);
                } else {
                    if (!has(r, "fastener") || !has(r, "nut")) return schemaDetail(p, "check: fastener, nut");
                    for (const char* k : {"value", "min", "max"})
                        if (has(r, k)) return schemaDetail(p, "not for boltNut", k);
                }
                for (const char* k : {"expr", "table", "where", "order", "nearest"})
                    if (has(r, k)) return schemaDetail(p, "not for check", k);
                if (auto s = checkWhen(r, p); !s) return s;
                continue;
            }
            if (has(r, "fastener") || has(r, "nut") || has(r, "value") || has(r, "min") || has(r, "max")) return schemaDetail(p, "check only");
            const std::string name = r[let ? "let" : "select"];
            if (name == "pack" || expr::isReservedName(name)) return schemaDetail(p + (let ? "/let" : "/select"), "reserved name", name);
            if (let && (!has(r, "expr") || has(r, "table") || has(r, "where") || has(r, "order")))
                return schemaDetail(p, "let: expr only");
            if (sel && (!has(r, "table") || has(r, "expr"))) return schemaDetail(p, "select: table, where, order");
            if (has(r, "where"))
                for (size_t k = 0; k < r["where"].size(); ++k)
                    if (!kWhereOps.count(r["where"][k][1].get<std::string>()))
                        return schemaDetail(p + "/where/" + std::to_string(k) + "/1", "operation");
            if (has(r, "order") && !(r["order"][1] == "asc" || r["order"][1] == "desc")) return schemaDetail(p + "/order/1", "asc or desc");
            if (has(r, "nearest") && (!sel || !has(r, "where") || r["where"].empty())) return schemaDetail(p + "/nearest", "select with where only");
            if (auto s = checkWhen(r, p); !s) return s;
        }
    for (size_t i = 0; i < j["outputs"].size(); ++i) {
        const Json& o = j["outputs"][i];
        const std::string p = "/outputs/" + std::to_string(i);
        if (has(o, "angle") && j["formatVersion"] < 4) return schemaDetail(p + "/angle", "version");
        if (has(o, "face") && o["type"] != "fit") return schemaDetail(p, "fit only", "face");
        if (o["type"] == "fit") {
            if (j["formatVersion"] < 4) return schemaDetail(p + "/type", "version");
            if (!has(o, "face") || !has(o, "fit")) return schemaDetail(p, "fit: face and fit");
            for (const char* k : {"parts", "tool", "thread", "table", "row", "z", "x", "y", "direction", "vars", "angle"})
                if (has(o, k)) return schemaDetail(p, "not for fit", k);
            if (!isFieldText(o["fit"].get<std::string>())) return schemaDetail(p + "/fit", "field of ISO 286");
        } else if (o["type"] == "cut" || o["type"] == "boss") {
            if (!has(o, "parts") || !has(o, "tool")) return schemaDetail(p, "cut: parts and tool");
            if (o["type"] == "boss") {
                if (j["formatVersion"] < 4) return schemaDetail(p + "/type", "version");
                for (const char* k : {"thread", "fit"})
                    if (has(o, k)) return schemaDetail(p, "not for boss", k);
            }
            for (const char* k : {"table", "row", "z", "x", "y", "direction", "vars"})
                if (has(o, k)) return schemaDetail(p, "not for cut", k);
            const Json& t = o["tool"];
            if (int(has(t, "revolve")) + int(has(t, "box")) + int(has(t, "disc")) + int(has(t, "prism")) != 1)
                return schemaDetail(p + "/tool", "exactly one of revolve, box, disc, prism");
            bool v2 = has(t, "disc") || has(t, "prism") || has(t, "pattern");
            for (const char* k : {"revolve", "prism"}) {
                if (!has(t, k)) continue;
                const Json& pr = std::string(k) == "prism" ? t[k]["profile"] : t[k];
                if (pr[0].is_object()) return schemaDetail(p + "/tool/" + k + (std::string(k) == "prism" ? "/profile" : "") + "/0", "first is a vertex");
                for (const auto& v : pr) v2 = v2 || v.is_object();
            }
            if (v2 && j["formatVersion"] < 2) return schemaDetail(p + "/tool", "version");
            if (has(t, "pattern") && t["pattern"].contains("about") && j["formatVersion"] < 4)
                return schemaDetail(p + "/tool/pattern/about", "version");
            if (has(t, "prism") && t["prism"].contains("twist") && t["prism"].contains("axis"))
                return schemaDetail(p + "/tool/prism/twist", "not with axis");
            if (has(t, "revolveAxis")) {
                if (!has(t, "revolve")) return schemaDetail(p + "/tool/revolveAxis", "with revolve");
                if (j["formatVersion"] < 4) return schemaDetail(p + "/tool/revolveAxis", "version");
            }
            if (has(t, "disc") && t["disc"]["axis"] == "z" && j["formatVersion"] < 4) return schemaDetail(p + "/tool/disc/axis", "version");
            if (has(o, "fit") && fitReference(o["fit"].get<std::string>()) && j["formatVersion"] < 4) return schemaDetail(p + "/fit", "version");
            if (has(o, "pattern")) return schemaDetail(p, "not for cut", "pattern");
            for (const char* k : {"trim", "tilt"})
                if (has(o, k)) return schemaDetail(p, "not for cut", k);
        } else {
            for (const char* k : {"trim", "tilt"})
                if (has(o, k) && j["formatVersion"] < 5) return schemaDetail(p + "/" + k, "version");
            for (const char* k : {"table", "row", "z", "direction"})
                if (!has(o, k)) return schemaDetail(p, "part: table, row, z, direction", k);
            for (const char* k : {"parts", "tool", "thread", "fit"})
                if (has(o, k)) return schemaDetail(p, "not for part", k);
            if (o["direction"] == "yr" && j["formatVersion"] < 3) return schemaDetail(p + "/direction", "version");
            if ((o["direction"] == "frame" || o["direction"] == "frameFlip") && j["formatVersion"] < 4)
                return schemaDetail(p + "/direction", "version");
            if (has(o, "pattern") && j["formatVersion"] < 4) return schemaDetail(p + "/pattern", "version");
            if (o["direction"] == "frame" && j["formatVersion"] < 4) return schemaDetail(p + "/direction", "version");
            if (has(o, "vars")) {
                if (!o["vars"].is_object() || o["vars"].empty()) return schemaDetail(p + "/vars", "object");
                for (auto it = o["vars"].begin(); it != o["vars"].end(); ++it)
                    if (!it.value().is_string() || it.key().empty()) return schemaDetail(p + "/vars/" + it.key(), "string");
            }
        }
        if (auto s = checkWhen(o, p); !s) return s;
    }
    return okStatus();
}

Status checkReferences(const Json& j) {
    const Definition D = parseDefinition(j);
    for (const char* arr : {"inputs", "choices", "tables", "outputs"}) {
        if (!j.contains(arr)) continue;
        std::set<std::string> seen;
        for (size_t i = 0; i < j[arr].size(); ++i)
            if (!seen.insert(j[arr][i]["id"].get<std::string>()).second)
                return solError("SOL_DUPLICATE_ID", "/" + std::string(arr) + "/" + std::to_string(i) + "/id", j[arr][i]["id"]);
    }
    for (size_t i = 0; i < D.tables.size(); ++i)
        if (!D.tables[i].file.empty() && badPackagePath(D.tables[i].file)) return solError("SOL_BAD_PATH", "/tables/" + std::to_string(i) + "/file");
    auto inputOf = [&](const std::string& id, const char* type) {
        const InputDef* in = D.input(id);
        return in && in->type == type ? in : nullptr;
    };
    if (const InputDef* f = inputOf(D.frameFace, "face"); !f || f->optional) return solError("SOL_UNKNOWN_INPUT", "/frame/face", D.frameFace);
    if (!D.frameAxis.empty() && !inputOf(D.frameAxis, "cylinder")) return solError("SOL_UNKNOWN_INPUT", "/frame/axis", D.frameAxis);
    if (!D.framePoint.empty() && !inputOf(D.framePoint, "point")) return solError("SOL_UNKNOWN_INPUT", "/frame/point", D.framePoint);
    if (!D.frameEdge.empty() && !inputOf(D.frameEdge, "edge")) return solError("SOL_UNKNOWN_INPUT", "/frame/edge", D.frameEdge);
    if (!D.frameAlong.empty() && !inputOf(D.frameAlong, "cylinder")) return solError("SOL_UNKNOWN_INPUT", "/frame/along", D.frameAlong);
    if (!D.frameToward.empty()) {
        const InputDef* t = D.input(D.frameToward);
        if (!t || (t->type != "face" && t->type != "point") || D.frameToward == D.frameFace)
            return solError("SOL_UNKNOWN_INPUT", "/frame/toward", D.frameToward);
    }
    if (D.frameAxis.empty() && D.framePoint.empty() && D.frameEdge.empty() && D.frameAlong.empty())
        return solError("SOL_UNKNOWN_INPUT", "/frame", "axis");
    if (!D.frameSplit.empty() && (!inputOf(D.frameSplit, "face") || D.frameSplit == D.frameFace))
        return solError("SOL_UNKNOWN_INPUT", "/frame/split", D.frameSplit);
    if (!D.framePackEnd.empty() && (!inputOf(D.framePackEnd, "face") || D.framePackEnd == D.frameFace))
        return solError("SOL_UNKNOWN_INPUT", "/frame/packEnd", D.framePackEnd);
    for (size_t i = 0; i < D.inputs.size(); ++i)
        if (D.inputs[i].type == "point" && !inputOf(D.inputs[i].face, "face"))
            return solError("SOL_UNKNOWN_INPUT", "/inputs/" + std::to_string(i) + "/face", D.inputs[i].face);
        else if (D.inputs[i].type == "edge" && D.inputs[i].id != D.frameEdge)
            return solError("SOL_UNKNOWN_INPUT", "/inputs/" + std::to_string(i), D.inputs[i].id);
    for (size_t i = 0; i < D.outputs.size(); ++i) {
        const Json& o = D.outputs[i];
        if (o["type"] == "fit") {
            const InputDef* in = D.input(o["face"].get<std::string>());
            if (!in || (in->type != "cylinder" && in->type != "face"))
                return solError("SOL_UNKNOWN_INPUT", "/outputs/" + std::to_string(i) + "/face", o["face"]);
            continue;
        }
        if (o["type"] == "part" && o.contains("trim")) {
            const InputDef* in = D.input(o["trim"].get<std::string>());
            if (!in || in->type != "face") return solError("SOL_UNKNOWN_INPUT", "/outputs/" + std::to_string(i) + "/trim", o["trim"]);
        }
        if (o["type"] != "cut" && o["type"] != "boss") continue;
        const std::string parts = o["parts"];
        if (o["type"] == "boss" && (kPackParts.count(parts) || parts.rfind("output:", 0) == 0))
            return solError("SOL_UNKNOWN_INPUT", "/outputs/" + std::to_string(i) + "/parts", parts);
        if (kPackParts.count(parts)) continue;
        if (parts.rfind("output:", 0) == 0) {
            const std::string id = parts.substr(7);
            const bool part = std::any_of(D.outputs.begin(), D.outputs.end(), [&](const Json& x) { return x["type"] == "part" && x["id"] == id; });
            if (!part) return solError("SOL_UNKNOWN_INPUT", "/outputs/" + std::to_string(i) + "/parts", parts);
            continue;
        }
        const InputDef* in = D.input(parts);
        if (!in || in->type == "point") return solError("SOL_UNKNOWN_INPUT", "/outputs/" + std::to_string(i) + "/parts", parts);
    }
    for (size_t i = 0; i < D.outputs.size(); ++i) {
        const Json& o = D.outputs[i];
        if (o["type"] != "cut" || !o["tool"].contains("pattern") || !o["tool"]["pattern"].contains("about")) continue;
        const std::string about = o["tool"]["pattern"]["about"];
        if (!inputOf(about, "cylinder")) return solError("SOL_UNKNOWN_INPUT", "/outputs/" + std::to_string(i) + "/tool/pattern/about", about);
    }
    auto tableOk = [&](const std::string& ref) {
        if (!ref.empty() && ref[0] == '$') {
            const ChoiceDef* c = D.choice(ref.substr(1));
            return c && c->type == "table";
        }
        return D.table(ref) != nullptr;
    };
    for (size_t i = 0; i < D.choices.size(); ++i) {
        const ChoiceDef& c = D.choices[i];
        const std::string p = "/choices/" + std::to_string(i);
        if (c.type == "table")
            for (size_t k = 0; k < c.options.size(); ++k)
                if (!D.table(c.options[k])) return solError("SOL_UNKNOWN_TABLE", p + "/options/" + std::to_string(k), c.options[k]);
        if (c.type == "value" && !tableOk(c.fromTable)) return solError("SOL_UNKNOWN_TABLE", p + "/from/table", c.fromTable);
    }
    for (size_t i = 0; i < D.rules.size(); ++i)
        if (D.rules[i].contains("select") && !tableOk(D.rules[i]["table"]))
            return solError("SOL_UNKNOWN_TABLE", "/rules/" + std::to_string(i) + "/table", D.rules[i]["table"]);
    for (size_t i = 0; i < D.outputs.size(); ++i)
        if (D.outputs[i].contains("table") && !tableOk(D.outputs[i]["table"]))
            return solError("SOL_UNKNOWN_TABLE", "/outputs/" + std::to_string(i) + "/table", D.outputs[i]["table"]);
    auto checkWhen = [&](const Json& o, const std::string& p) -> Status {
        if (!o.contains("when")) return okStatus();
        for (size_t k = 0; k < o["when"].size(); ++k) {
            const Json& w = o["when"][k];
            const std::string wp = p + "/when/" + std::to_string(k);
            if (const std::string base = kindChoice(w[0].is_string() ? w[0].get<std::string>() : std::string()); !base.empty()) {
                const ChoiceDef* t = D.choice(base);
                if (!t || t->type != "table") return solError("SOL_UNKNOWN_CHOICE", wp + "/0", w[0]);
                if (!w[2].is_string()) return solError("SOL_UNKNOWN_CHOICE", wp + "/2", w[0]);
                continue;
            }
            const ChoiceDef* c = D.choice(w[0]);
            if (!c || c->type == "length" || c->type == "number") return solError("SOL_UNKNOWN_CHOICE", wp + "/0", w[0]);
            const Json& v = w[2];
            bool ok = true;
            if (c->type == "bool") ok = v.is_boolean();
            else if (c->type == "value") ok = v.is_string();
            else ok = v.is_string() && std::find(c->options.begin(), c->options.end(), v.get<std::string>()) != c->options.end();
            if (!ok) return solError("SOL_UNKNOWN_CHOICE", wp + "/2", w[0]);
        }
        return okStatus();
    };
    for (size_t i = 0; i < D.rules.size(); ++i)
        if (auto s = checkWhen(D.rules[i], "/rules/" + std::to_string(i)); !s) return s;
    if (D.framePackEndRequired.is_array())
        for (size_t i = 0; i < D.framePackEndRequired.size(); ++i)
            if (auto s = checkWhen(Json{{"when", D.framePackEndRequired[i]}}, "/frame/packEndRequired/" + std::to_string(i)); !s) return s;
    for (size_t i = 0; i < D.outputs.size(); ++i)
        if (auto s = checkWhen(D.outputs[i], "/outputs/" + std::to_string(i)); !s) return s;
    for (size_t i = 0; i < D.choices.size(); ++i)
        for (size_t q = 0; q < D.choices[i].query.size(); ++q) {
            Json o = Json::object();
            if (!D.choices[i].query[q].when.empty()) o["when"] = D.choices[i].query[q].when;
            if (auto s = checkWhen(o, "/choices/" + std::to_string(i) + "/query/" + std::to_string(q)); !s) return s;
        }
    std::set<std::string> selects;
    for (const auto& r : D.rules)
        if (r.contains("select")) selects.insert(r["select"].get<std::string>());
    for (size_t i = 0; i < D.outputs.size(); ++i)
        if (D.outputs[i]["type"] == "part" && !selects.count(D.outputs[i]["row"].get<std::string>()))
            return solError("SOL_UNKNOWN_RULE", "/outputs/" + std::to_string(i) + "/row", D.outputs[i]["row"]);
    for (size_t i = 0; i < D.outputs.size(); ++i)
        if (D.outputs[i].contains("fit"))
            if (auto ref = fitReference(D.outputs[i]["fit"].get<std::string>()); ref && !selects.count(ref->first))
                return solError("SOL_UNKNOWN_RULE", "/outputs/" + std::to_string(i) + "/fit", ref->first);
    for (size_t i = 0; i < D.rules.size(); ++i)
        if (D.rules[i].contains("check") && D.rules[i]["check"] == "boltNut")
            for (const char* k : {"fastener", "nut"})
                if (!selects.count(D.rules[i][k].get<std::string>()))
                    return solError("SOL_UNKNOWN_RULE", "/rules/" + std::to_string(i) + "/" + k, D.rules[i][k]);
    auto syntax = [](const Json& text, const std::string& field) -> Status {
        auto a = expr::parse(text.get<std::string>());
        if (a) return okStatus();
        Error e = solError("SOL_EXPR_SYNTAX", field);
        if (auto pos = a.error().numberParam("position")) e.with("position", *pos);
        return e;
    };
    if (D.probe)
        if (auto s = syntax(*D.probe, "/pack/probe"); !s) return s;
    for (size_t i = 0; i < D.choices.size(); ++i)
        if ((D.choices[i].type == "length" || D.choices[i].type == "number") && D.choices[i].defaultValue.is_string())
            if (auto s = syntax(D.choices[i].defaultValue, "/choices/" + std::to_string(i) + "/default"); !s) return s;
    for (size_t i = 0; i < D.rules.size(); ++i) {
        const Json& r = D.rules[i];
        const std::string p = "/rules/" + std::to_string(i);
        if (r.contains("expr"))
            if (auto s = syntax(r["expr"], p + "/expr"); !s) return s;
        if (r.contains("where"))
            for (size_t k = 0; k < r["where"].size(); ++k)
                if (r["where"][k][1] != "contains")
                    if (auto s = syntax(r["where"][k][2], p + "/where/" + std::to_string(k) + "/2"); !s) return s;
        for (const char* k : {"value", "min", "max"})
            if (r.contains(k))
                if (auto s = syntax(r[k], p + "/" + k); !s) return s;
    }
    for (size_t i = 0; i < D.outputs.size(); ++i) {
        const Json& o = D.outputs[i];
        const std::string p = "/outputs/" + std::to_string(i);
        if (o.contains("angle"))
            if (auto s = syntax(o["angle"], p + "/angle"); !s) return s;
        if (o.contains("tool")) {
            const Json& t = o["tool"];
            auto profile = [&](const Json& pr, const std::string& pp) -> Status {
                for (size_t k = 0; k < pr.size(); ++k) {
                    const std::string vp = pp + "/" + std::to_string(k);
                    if (pr[k].is_object()) {
                        for (const char* f : {"to", "through"})
                            for (size_t m = 0; m < 2; ++m)
                                if (auto s = syntax(pr[k][f][m], vp + "/" + f + "/" + std::to_string(m)); !s) return s;
                    } else {
                        for (size_t m = 0; m < 2; ++m)
                            if (auto s = syntax(pr[k][m], vp + "/" + std::to_string(m)); !s) return s;
                    }
                }
                return okStatus();
            };
            if (t.contains("revolve"))
                if (auto s = profile(t["revolve"], p + "/tool/revolve"); !s) return s;
            if (t.contains("revolveAxis"))
                for (size_t m = 0; m < 3; ++m)
                    if (auto s = syntax(t["revolveAxis"]["center"][m], p + "/tool/revolveAxis/center/" + std::to_string(m)); !s) return s;
            if (t.contains("prism")) {
                if (auto s = profile(t["prism"]["profile"], p + "/tool/prism/profile"); !s) return s;
                for (size_t m = 0; m < 2; ++m)
                    if (auto s = syntax(t["prism"]["z"][m], p + "/tool/prism/z/" + std::to_string(m)); !s) return s;
                if (t["prism"].contains("twist"))
                    if (auto s = syntax(t["prism"]["twist"], p + "/tool/prism/twist"); !s) return s;
            }
            if (t.contains("disc")) {
                for (size_t m = 0; m < 3; ++m)
                    if (auto s = syntax(t["disc"]["center"][m], p + "/tool/disc/center/" + std::to_string(m)); !s) return s;
                for (const char* f : {"radius", "width"})
                    if (auto s = syntax(t["disc"][f], p + "/tool/disc/" + f); !s) return s;
            }
            if (t.contains("pattern"))
                for (const char* f : {"count", "angle"})
                    if (t["pattern"].contains(f))
                        if (auto s = syntax(t["pattern"][f], p + "/tool/pattern/" + f); !s) return s;
            if (t.contains("box"))
                for (const char* ax : {"x", "y", "z"})
                    for (size_t m = 0; m < 2; ++m)
                        if (auto s = syntax(t["box"][ax][m], p + "/tool/box/" + ax + "/" + std::to_string(m)); !s) return s;
        }
        if (o.contains("thread"))
            for (const char* k : {"d", "pitch", "length"})
                if (auto s = syntax(o["thread"][k], p + "/thread/" + k); !s) return s;
        for (const char* k : {"z", "x", "y"})
            if (o.contains(k))
                if (auto s = syntax(o[k], p + "/" + k); !s) return s;
        if (o.contains("pattern"))
            for (const char* f : {"count", "angle"})
                if (o["pattern"].contains(f))
                    if (auto s = syntax(o["pattern"][f], p + "/pattern/" + f); !s) return s;
        if (o.contains("vars"))
            for (auto it = o["vars"].begin(); it != o["vars"].end(); ++it)
                if (auto s = syntax(it.value(), p + "/vars/" + it.key()); !s) return s;
    }
    return okStatus();
}

Status checkDefaults(const Json& j) {
    const Definition D = parseDefinition(j);
    for (size_t i = 0; i < D.choices.size(); ++i) {
        const ChoiceDef& c = D.choices[i];
        if (c.defaultValue.is_null()) continue;
        bool ok = true;
        if (c.type == "bool") ok = c.defaultValue.is_boolean();
        else if (c.type == "table" || c.type == "list")
            ok = c.defaultValue.is_string() &&
                 (std::find(c.options.begin(), c.options.end(), c.defaultValue.get<std::string>()) != c.options.end() ||
                  (!c.query.empty() && isLibraryTableId(c.defaultValue.get<std::string>())));
        else ok = c.defaultValue.is_string();
        if (!ok) return solError("SOL_BAD_DEFAULT", "/choices/" + std::to_string(i) + "/default", c.id);
    }
    return okStatus();
}

Status checkSchema(const Json& j) {
    if (auto s = solutionSchema().validate(j); !s) {
        Error e = solError("SOL_DESCRIPTION_SCHEMA", s.error().path.value_or(""));
        if (auto* d = s.error().stringParam("detail")) e.with("detail", *d);
        if (auto* n = s.error().stringParam("name")) e.with("name", *n).with("field", s.error().path.value_or("") + "/" + *n);
        return e;
    }
    return checkStructure(j);
}

Error withPlace(Error e, const std::string& dir, const std::string& file) {
    e.with("dir", dir).with("file", file);
    return e;
}

std::string hex16(uint64_t v) {
    char hex[17];
    std::snprintf(hex, sizeof(hex), "%016llx", static_cast<unsigned long long>(v));
    return hex;
}

}

bool isLibraryTableId(const std::string& id) { return id.size() > 4 && id.compare(0, 4, "lib:") == 0; }

bool nearestFree(const Plan& p) {
    for (const auto& w : p.warnings)
        if (w.code == "SOL_NEAREST_ROW" || w.code == "SOL_WRENCH_SIZE") return false;
    return true;
}

const InputDef* Definition::input(const std::string& id) const {
    for (const auto& x : inputs)
        if (x.id == id) return &x;
    return nullptr;
}
const ChoiceDef* Definition::choice(const std::string& id) const {
    for (const auto& x : choices)
        if (x.id == id) return &x;
    return nullptr;
}
const TableDef* Definition::table(const std::string& id) const {
    for (const auto& x : tables)
        if (x.id == id) return &x;
    if (isLibraryTableId(id) && std::any_of(choices.begin(), choices.end(), [](const ChoiceDef& c) { return !c.query.empty(); })) {
        auto it = libraryTables.find(id);
        if (it == libraryTables.end()) {
            TableDef t;
            t.id = id;
            t.library = id.substr(4);
            it = libraryTables.emplace(id, t).first;
        }
        return &it->second;
    }
    return nullptr;
}

Definition parseDefinition(const Json& j) {
    Definition D;
    D.id = j.value("id", std::string());
    D.title = j.value("title", std::string());
    D.description = j.value("description", std::string());
    if (j.contains("formatVersion") && j["formatVersion"].is_number()) D.formatVersion = int(j["formatVersion"].get<double>());
    if (j.contains("section")) D.section = library::migrateSection(j["section"].get<std::vector<std::string>>());
    if (j.contains("inputs"))
        for (const auto& x : j["inputs"]) {
            InputDef in;
            in.id = x["id"], in.type = x["type"], in.title = x["title"];
            in.optional = x.value("optional", false);
            in.face = x.value("face", std::string());
            D.inputs.push_back(in);
        }
    if (j.contains("frame")) {
        D.frameFace = j["frame"].value("face", std::string());
        D.frameAxis = j["frame"].value("axis", std::string());
        D.framePoint = j["frame"].value("point", std::string());
        D.framePackEnd = j["frame"].value("packEnd", std::string());
        D.frameSplit = j["frame"].value("split", std::string());
        D.frameEdge = j["frame"].value("edge", std::string());
        D.frameAlong = j["frame"].value("along", std::string());
        D.frameToward = j["frame"].value("toward", std::string());
        if (j["frame"].contains("packEndRequired")) D.framePackEndRequired = j["frame"]["packEndRequired"];
    }
    if (j.contains("pack")) D.probe = j["pack"]["probe"].get<std::string>();
    if (j.contains("choices"))
        for (const auto& x : j["choices"]) {
            ChoiceDef c;
            c.id = x["id"], c.title = x["title"], c.type = x["type"];
            if (x.contains("options")) c.options = x["options"].get<std::vector<std::string>>();
            if (x.contains("labels")) c.labels = x["labels"].get<std::vector<std::string>>();
            if (x.contains("from")) c.fromTable = x["from"]["table"], c.fromColumn = x["from"]["column"];
            c.label = x.value("label", std::string());
            c.variants = x.value("variants", std::string());
            if (x.contains("auto")) c.autoChoice = x["auto"]["choice"], c.autoRow = x["auto"]["row"];
            if (x.contains("default")) c.defaultValue = x["default"];
            if (x.contains("query"))
                for (const auto& qj : x["query"]) {
                    ChoiceDef::Query qd;
                    qd.kinds = qj["kind"].get<std::vector<std::string>>();
                    if (qj.contains("columns")) qd.columns = qj["columns"].get<std::vector<std::string>>();
                    if (qj.contains("when")) qd.when = qj["when"];
                    c.query.push_back(std::move(qd));
                }
            c.optionQueries.assign(c.options.size(), {});
            D.choices.push_back(c);
        }
    if (j.contains("tables"))
        for (const auto& x : j["tables"]) {
            TableDef t;
            t.id = x["id"];
            t.title = x.value("title", std::string());
            t.library = x.value("library", std::string());
            t.file = x.value("file", std::string());
            t.builtin = x.value("builtin", std::string());
            D.tables.push_back(t);
        }
    if (j.contains("rules")) D.rules = j["rules"];
    if (j.contains("outputs")) D.outputs = j["outputs"];
    return D;
}

bool newerVersion(const Json& j, int supported) {
    return j.is_object() && j.contains("format") && j["format"] == "construe-solution" && j.contains("formatVersion") &&
           j["formatVersion"].is_number() && j["formatVersion"].get<double>() > supported &&
           std::floor(j["formatVersion"].get<double>()) == j["formatVersion"].get<double>();
}

Status checkDefinition(const Json& definition) {
    if (auto s = checkSchema(definition); !s) return s;
    if (auto s = checkReferences(definition); !s) return s;
    return checkDefaults(definition);
}

Result<Solution> loadSolution(const std::string& dirIn) {
    const fs::path dirPath = fs::u8path(dirIn).lexically_normal();
    std::string dir = u8str(dirPath);
    while (dir.size() > 1 && dir.back() == '/') dir.pop_back();
    const std::string descFile = SOL_DESCRIPTION_FILE;
    const auto text = readFileBytes(dirPath / descFile);
    if (!text) return withPlace(Error("SOL_DESCRIPTION_NOT_FOUND"), dir, descFile);
    auto pj = parseJsonStrict(*text);
    if (!pj) {
        const auto [l, c] = lineColumn(*text, size_t(pj.error().numberParam("position").value_or(0)));
        return withPlace(Error("SOL_DESCRIPTION_SYNTAX"), dir, descFile).with("line", double(l)).with("column", double(c));
    }
    const Json& j = *pj;
    if (newerVersion(j)) return withPlace(solError("SOL_NEWER_VERSION", "/formatVersion"), dir, descFile);
    if (auto s = checkSchema(j); !s) return withPlace(s.error(), dir, descFile);
    if (auto s = checkReferences(j); !s) return withPlace(s.error(), dir, descFile);
    Solution out;
    out.dir = dir;
    out.definition = j;
    std::string bytes = "construe-solution\n" + *text;
    for (const auto& t : parseDefinition(j).tables) {
        if (t.file.empty()) continue;
        std::string ext = t.file.size() >= 4 ? t.file.substr(t.file.size() - 4) : std::string();
        for (auto& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        const auto tt = ext == ".csv" ? readFileBytes(dirPath / fs::u8path(t.file)) : std::nullopt;
        if (!tt) return withPlace(Error("SOL_TABLE_NOT_FOUND"), dir, t.file);
        auto parsed = doc::parseTableText(*tt);
        if (!parsed) {
            const Error& e = parsed.error();
            std::string reason = e.stringParam("reason") ? *e.stringParam("reason") : std::string();
            if (reason == "duplicateName") reason = "duplicateRow";
            return withPlace(Error("SOL_TABLE_TEXT"), dir, t.file)
                .with("reason", reason)
                .with("line", e.numberParam("line").value_or(1))
                .with("column", e.numberParam("column").value_or(1));
        }
        out.files[t.id] = DataTable{parsed->header, parsed->rows};
        bytes += '\0';
        bytes += *tt;
    }
    if (auto s = checkDefaults(j); !s) return withPlace(s.error(), dir, descFile);
    out.fingerprint = hex16(hash64(bytes));
    return out;
}

const CatalogItem* Catalog::find(const std::string& id) const {
    for (const auto& it : items)
        if (it.shadowedBy.empty() && it.solution.definition.value("id", std::string()) == id) return &it;
    return nullptr;
}

namespace {

void walk(const fs::path& dir, const std::string& folder, Catalog& out) {
    std::error_code ec;
    if (fs::is_regular_file(dir / SOL_DESCRIPTION_FILE, ec)) {
        auto s = loadSolution(u8str(dir));
        if (!s) {
            out.problems.push_back(s.error());
            return;
        }
        out.items.push_back({std::move(*s), folder, {}});
        return;
    }
    if (fs::is_regular_file(dir / "library-part.json", ec)) return;
    for (const auto& [name, p] : sortedSubdirs(dir)) walk(p, folder, out);
}

}

Catalog scan(const std::vector<std::string>& folders) {
    Catalog out;
    std::set<std::string> seen;
    for (const auto& f : folders) {
        std::string norm = u8str(fs::u8path(f).lexically_normal());
        while (norm.size() > 1 && norm.back() == '/') norm.pop_back();
        if (!seen.insert(norm).second) continue;
        std::error_code ec;
        if (!fs::is_directory(fs::u8path(norm), ec)) {
            out.problems.push_back(Error("LIB_FOLDER_NOT_FOUND").with("dir", norm));
            continue;
        }
        walk(fs::u8path(norm), norm, out);
    }
    std::map<std::string, std::string> effective;
    for (auto& it : out.items) {
        const std::string id = it.solution.definition["id"];
        auto e = effective.find(id);
        if (e == effective.end()) effective[id] = it.solution.dir;
        else it.shadowedBy = e->second;
    }
    return out;
}

doc::SolutionCopy embed(const Solution& s) {
    doc::SolutionCopy c;
    c.package = s.definition["id"];
    c.fingerprint = s.fingerprint;
    c.id = c.package + "@" + c.fingerprint;
    c.title = s.definition["title"];
    c.definition = s.definition;
    for (const auto& t : parseDefinition(s.definition).tables) {
        auto it = s.files.find(t.id);
        if (it == s.files.end()) continue;
        c.tables.push_back({t.id, it->second.columns, it->second.rows});
    }
    return c;
}

std::map<std::string, DataTable> copyTables(const doc::SolutionCopy& c) {
    std::map<std::string, DataTable> out;
    for (const auto& t : c.tables) out[t.id] = DataTable{t.columns, t.rows};
    return out;
}

int TableData::column(const std::string& name) const {
    for (size_t k = 0; k < columns.size(); ++k)
        if (columns[k] == name) return int(k);
    return -1;
}

TableData fileTable(const DataTable& t) {
    TableData out;
    out.columns = t.columns;
    const expr::Env none = [](const std::string&) -> expr::EnvValue { return std::nullopt; };
    for (const auto& r : t.rows) {
        TableRow row;
        row.name = r.name;
        for (const auto& cell : r.values) {
            row.texts.push_back(cell);
            row.values.push_back(expr::evaluateField(cell, std::nullopt, none, expr::DocumentUnits{}));
        }
        out.rows.push_back(std::move(row));
    }
    return out;
}

TableData tapDrillsTable(const Json& h, const std::function<std::optional<double>(double)>& coarsePitch) {
    TableData out;
    out.columns = {"d", "P", "drill"};
    std::set<std::string> seen;
    auto add = [&](const std::string& name, double d, double P, double drill) {
        if (!seen.insert(name).second) return;
        TableRow row;
        row.name = name;
        for (double v : {d, P, drill}) {
            row.texts.push_back(roundTrip(v) + expr::unitSuffix(expr::LENGTH));
            row.values.push_back(expr::Quantity{v, expr::LENGTH});
        }
        out.rows.push_back(std::move(row));
    };
    if (h.contains("sizes"))
        for (const auto& sz : h["sizes"]) {
            const std::string size = sz["size"];
            const double d = parseDoublePrefix(std::string_view(size).substr(1)).value_or(0);
            for (size_t k = 0; k < sz["pitches"].size(); ++k) {
                const double P = sz["pitches"][k]["pitch"].get<double>();
                add(k == 0 ? size : size + "x" + roundTrip(P), d, P, sz["pitches"][k]["drill"].get<double>());
            }
        }
    if (h.contains("tapDrills"))
        for (const auto& t : h["tapDrills"]) {
            const std::string th = t["thread"];
            if (th.size() < 2 || th[0] != 'M' || !std::isdigit(static_cast<unsigned char>(th[1]))) continue;
            const auto x = th.find('x');
            const double d = parseDoublePrefix(std::string_view(th).substr(1, x == std::string::npos ? std::string::npos : x - 1)).value_or(0);
            std::optional<double> P = x == std::string::npos ? coarsePitch(d) : parseDoublePrefix(std::string_view(th).substr(x + 1));
            if (!P || !(d > 0)) continue;
            add(th, d, *P, t["drill"].get<double>());
        }
    return out;
}

TableData holesTable(const Json& h) {
    TableData out;
    out.columns = {"d", "P", "drill", "fine", "normal", "loose", "cbD", "cbT", "csD"};
    if (!h.contains("sizes")) return out;
    for (const auto& s : h["sizes"]) {
        TableRow row;
        row.name = s["size"];
        const double d = parseDoublePrefix(std::string_view(row.name).substr(1)).value_or(0);
        const double vals[] = {d,
                               s["pitches"][0]["pitch"].get<double>(),
                               s["pitches"][0]["drill"].get<double>(),
                               s["clearance"]["fine"].get<double>(),
                               s["clearance"]["normal"].get<double>(),
                               s["clearance"]["loose"].get<double>(),
                               s["counterbore"]["d"].get<double>(),
                               s["counterbore"]["t"].get<double>(),
                               s["countersink"]["d"].get<double>()};
        for (double v : vals) {
            row.texts.push_back(roundTrip(v) + expr::unitSuffix(expr::LENGTH));
            row.values.push_back(expr::Quantity{v, expr::LENGTH});
        }
        out.rows.push_back(std::move(row));
    }
    return out;
}

std::map<std::string, Json> choiceValues(const Definition& def, const Json& stored) {
    std::map<std::string, Json> out;
    for (const auto& c : def.choices) {
        if (stored.is_object() && stored.contains(c.id)) {
            out[c.id] = stored[c.id];
            continue;
        }
        if (!c.defaultValue.is_null()) out[c.id] = c.defaultValue;
        else if (c.type == "bool") out[c.id] = false;
        else if (c.type == "length") out[c.id] = "0" + expr::unitSuffix(expr::LENGTH);
        else if (c.type == "number") out[c.id] = "0";
        else if (!c.options.empty()) out[c.id] = c.options.front();
        else out[c.id] = nullptr;
    }
    return out;
}

namespace {

std::string resolveTable(const std::string& ref, const std::map<std::string, Json>& values) {
    if (!ref.empty() && ref[0] == '$') {
        auto it = values.find(ref.substr(1));
        return it != values.end() && it->second.is_string() ? it->second.get<std::string>() : std::string();
    }
    return ref;
}

std::string plain(double mm) { return fixedTrimmed(mm, 6); }

std::function<std::optional<std::string>(const std::string&)> kindsOf(const TableProvider& tables) {
    return [&tables](const std::string& id) -> std::optional<std::string> {
        if (!tables) return std::nullopt;
        const auto t = tables(id);
        return t ? std::optional<std::string>(t->kind) : std::nullopt;
    };
}

}

std::vector<std::pair<std::string, std::string>> choiceOptions(const Definition& def, const ChoiceDef& c,
                                                               const std::map<std::string, Json>& values,
                                                               const TableProvider& tables) {
    std::vector<std::pair<std::string, std::string>> out;
    if (c.type == "table" || c.type == "list") {
        for (size_t k = 0; k < c.options.size(); ++k) {
            if (!optionOffered(c, k, values, kindsOf(tables))) continue;
            std::string label = k < c.labels.size() ? c.labels[k] : c.options[k];
            if (k >= c.labels.size() && c.type == "table")
                if (const TableDef* t = def.table(c.options[k]); t && !t->title.empty()) label = t->title;
            out.push_back({c.options[k], label});
        }
    } else if (c.type == "bool") {
        out = {{"true", "true"}, {"false", "false"}};
    } else if (c.type == "value") {
        const auto t = tables(resolveTable(c.fromTable, values));
        if (!t) return out;
        const int col = t->column(c.fromColumn);
        if (col < 0) return out;
        for (const auto& r : t->rows) {
            const std::string& text = r.texts[size_t(col)];
            if (std::any_of(out.begin(), out.end(), [&](const auto& p) { return p.first == text; })) continue;
            std::string label = text;
            if (!c.label.empty() && r.values[size_t(col)]) {
                label = c.label;
                const size_t pos = label.find("{value}");
                if (pos != std::string::npos) label.replace(pos, 7, plain(r.values[size_t(col)]->value));
            }
            out.push_back({text, label});
        }
    }
    return out;
}

void expandQueries(Definition& def, const std::vector<LibraryEntry>& entries) {
    for (auto& c : def.choices) {
        if (c.query.empty()) continue;
        c.optionQueries.resize(c.options.size());
        for (size_t q = 0; q < c.query.size(); ++q) {
            const auto& qd = c.query[q];
            for (const auto& e : entries) {
                if (std::find(qd.kinds.begin(), qd.kinds.end(), e.kind) == qd.kinds.end()) continue;
                if (!std::all_of(qd.columns.begin(), qd.columns.end(),
                                 [&](const std::string& col) { return std::find(e.columns.begin(), e.columns.end(), col) != e.columns.end(); }))
                    continue;
                size_t k = 0;
                for (; k < c.options.size(); ++k) {
                    const TableDef* t = def.table(c.options[k]);
                    if (t && t->library == e.id) break;
                }
                if (k == c.options.size()) {
                    const std::string id = "lib:" + e.id;
                    TableDef t;
                    t.id = id;
                    t.library = e.id;
                    t.title = e.standard.empty() ? e.title : e.title + ", " + e.standard;
                    def.libraryTables[id] = t;
                    c.options.push_back(id);
                    c.optionQueries.emplace_back();
                }
                if (std::find(c.optionQueries[k].begin(), c.optionQueries[k].end(), int(q)) == c.optionQueries[k].end())
                    c.optionQueries[k].push_back(int(q));
            }
        }
    }
    def.expanded = true;
}

bool optionOffered(const ChoiceDef& c, size_t k, const std::map<std::string, Json>& values,
                   const std::function<std::optional<std::string>(const std::string& tableId)>& kindOf) {
    if (k >= c.optionQueries.size() || c.optionQueries[k].empty()) return true;
    for (int q : c.optionQueries[k]) {
        bool ok = true;
        for (const auto& w : c.query[size_t(q)].when) {
            const std::string name = w[0].get<std::string>();
            bool eq = false;
            if (const std::string base = kindChoice(name); !base.empty()) {
                const std::string tid = resolveTable("$" + base, values);
                const auto kind = kindOf && !tid.empty() ? kindOf(tid) : std::nullopt;
                eq = kind && w[2].is_string() && *kind == w[2].get<std::string>();
            } else {
                auto it = values.find(name);
                eq = it != values.end() && it->second == w[2];
            }
            if (eq != (w[1] == "=")) ok = false;
        }
        if (ok) return true;
    }
    return false;
}

bool optionOffered(const ChoiceDef& c, size_t k, const std::map<std::string, Json>& values) {
    return optionOffered(c, k, values, nullptr);
}

bool isTypeChoice(const Definition& def, const ChoiceDef& c) {
    if (c.type != "table") return false;
    return std::any_of(def.choices.begin(), def.choices.end(), [&](const ChoiceDef& o) { return o.type == "value" && o.fromTable == "$" + c.id; });
}

Json resetDependentChoices(const Definition& def, const Json& stored, const std::string& changed, const TableProvider& tables) {
    Json out = stored.is_object() ? stored : Json::object();
    std::set<std::string> changedSet = {changed};
    const auto kind = kindsOf(tables);
    for (bool again = true; again;) {
        again = false;
        const auto vals = choiceValues(def, out);
        for (const auto& c : def.choices) {
            if (c.query.empty()) continue;
            const auto& v = vals.at(c.id);
            const auto at = v.is_string() ? std::find(c.options.begin(), c.options.end(), v.get<std::string>()) : c.options.end();
            if (at != c.options.end() && optionOffered(c, size_t(at - c.options.begin()), vals, kind)) continue;
            std::string target;
            for (size_t k = 0; k < c.options.size() && target.empty(); ++k)
                if (c.defaultValue.is_string() && c.options[k] == c.defaultValue.get<std::string>() && optionOffered(c, k, vals, kind)) target = c.options[k];
            for (size_t k = 0; k < c.options.size() && target.empty(); ++k)
                if (optionOffered(c, k, vals, kind)) target = c.options[k];
            if (target.empty() || (v.is_string() && v.get<std::string>() == target)) continue;
            out[c.id] = target;
            changedSet.insert(c.id);
            again = true;
        }
    }
    const auto values = choiceValues(def, out);
    const expr::Env none = [](const std::string&) -> expr::EnvValue { return std::nullopt; };
    for (const auto& c : def.choices) {
        if (c.type != "value" || c.fromTable.empty() || c.fromTable[0] != '$' || !changedSet.count(c.fromTable.substr(1))) continue;
        const auto t = tables(resolveTable(c.fromTable, values));
        if (!t) continue;
        const int col = t->column(c.fromColumn);
        if (col < 0 || t->rows.empty()) continue;
        std::string target = stored.is_object() && stored.contains(c.id) && stored[c.id].is_string() ? stored[c.id].get<std::string>() : std::string();
        if (target.empty() && c.defaultValue.is_string()) target = c.defaultValue.get<std::string>();
        const TableRow* best = nullptr;
        for (const auto& r : t->rows)
            if (r.texts[size_t(col)] == target) {
                best = &r;
                break;
            }
        if (!best && !target.empty()) {
            const auto q = expr::evaluateField(target, std::nullopt, none, expr::DocumentUnits{});
            double bestDist = 0;
            for (const auto& r : t->rows) {
                if (!q || !r.values[size_t(col)]) continue;
                const double dist = std::abs(r.values[size_t(col)]->value - q->value);
                if (!best || dist < bestDist) best = &r, bestDist = dist;
            }
        }
        if (!best) best = &t->rows.front();
        out[c.id] = best->texts[size_t(col)];
    }
    return out;
}

namespace {

std::optional<std::string> valueText(const expr::Quantity& q) {
    char text[64];
    if (q.dim == expr::LENGTH) std::snprintf(text, sizeof(text), "%.12g mm", q.value);
    else if (q.dim == expr::ANGLE) std::snprintf(text, sizeof(text), "%.12g deg", q.value * 180 / std::numbers::pi);
    else if (q.dim == expr::DIMLESS) std::snprintf(text, sizeof(text), "%.12g", q.value);
    else return std::nullopt;
    return std::string(text);
}

bool allDigits(const std::string& t) {
    return !t.empty() && std::all_of(t.begin(), t.end(), [](char c) { return c >= '0' && c <= '9'; });
}
std::optional<int> fastenerClass(const std::string& pc) {
    if (const size_t dot = pc.find('.'); dot != std::string::npos) {
        const std::string head = pc.substr(0, dot);
        if (allDigits(head) && head.size() <= 2 && dot + 1 < pc.size() && pc[dot + 1] >= '0' && pc[dot + 1] <= '9') return std::stoi(head);
        return std::nullopt;
    }
    if (allDigits(pc) && (pc.size() == 2 || pc.size() == 3) && pc[0] != '0') return std::stoi(pc.substr(0, pc.size() - 1));
    return std::nullopt;
}
std::optional<int> nutClass(const std::string& pc) {
    if (allDigits(pc) && pc.size() <= 2 && pc[0] != '0') return std::stoi(pc);
    return std::nullopt;
}

struct Evaluator {
    const Definition& def;
    const TableProvider& tables;
    Plan plan;
    std::map<std::string, Result<expr::Quantity>> env;
    std::map<std::string, Json> choice;
    std::map<std::string, std::optional<TableData>> tableCache;
    std::map<std::string, std::pair<std::string, const TableRow*>> picked;
    std::set<std::string> missingInputs;

    expr::Env environment() const {
        return [this](const std::string& name) -> expr::EnvValue {
            auto it = env.find(name);
            if (it == env.end()) return std::nullopt;
            return it->second;
        };
    }

    void setValue(const std::string& name, const expr::Quantity& q) {
        env.insert_or_assign(name, Result<expr::Quantity>(q));
        for (auto& v : plan.values)
            if (v.name == name) {
                v.q = q;
                return;
            }
        plan.values.push_back({name, q});
    }

    const TableData* table(const std::string& id) {
        auto it = tableCache.find(id);
        if (it == tableCache.end()) it = tableCache.emplace(id, tables(id)).first;
        return it->second ? &*it->second : nullptr;
    }

    bool fail(Error e) {
        if (!plan.error) plan.error = std::move(e);
        return false;
    }

    bool holds(const Json& o) {
        if (!o.contains("when")) return true;
        for (const auto& w : o["when"]) {
            const std::string name = w[0].get<std::string>();
            bool eq = false;
            if (const std::string base = kindChoice(name); !base.empty()) {
                const TableData* t = table(resolveTable("$" + base, choice));
                eq = t && w[2].is_string() && t->kind == w[2].get<std::string>();
            } else {
                auto it = choice.find(name);
                eq = it != choice.end() && it->second == w[2];
            }
            if (eq != (w[1] == "=")) return false;
        }
        return true;
    }

    bool packEndRequired() {
        const Json& r = def.framePackEndRequired;
        if (r.is_boolean()) return r.get<bool>();
        for (const auto& w : r)
            if (holds(Json{{"when", w}})) return true;
        return false;
    }

    std::optional<double> length(const std::string& text, const std::string& rule) {
        auto q = expr::evaluateField(text, expr::LENGTH, environment(), expr::DocumentUnits{});
        if (!q) {
            fail(Error("SOL_RULE").with("rule", rule).with("cause", q.error().code));
            return std::nullopt;
        }
        return q->value;
    }

    bool choices() {
        for (const auto& c : def.choices) {
            Json& v = choice[c.id];
            if (c.type == "bool") {
                if (!v.is_boolean()) return fail(Error("SOL_CHOICE_VALUE").with("name", c.id));
                setValue(c.id, {v.get<bool>() ? 1.0 : 0.0, expr::DIMLESS});
            } else if (c.type == "table" || c.type == "list") {
                if (!v.is_string()) return fail(Error("SOL_CHOICE_VALUE").with("name", c.id));
                const auto at = std::find(c.options.begin(), c.options.end(), v.get<std::string>());
                if (at == c.options.end() && !(!c.query.empty() && !def.expanded && isLibraryTableId(v.get<std::string>())))
                    return fail(Error("SOL_CHOICE_VALUE").with("name", c.id));
                if (at != c.options.end() && !optionOffered(c, size_t(at - c.options.begin()), choice, kindsOf(tables)))
                    return fail(Error("SOL_CHOICE_VALUE").with("name", c.id));
            } else if (c.type == "length" || c.type == "number") {
                const expr::Env none = [](const std::string&) -> expr::EnvValue { return std::nullopt; };
                const expr::Expected want = c.type == "number" ? expr::Expected(expr::DIMLESS) : expr::Expected(expr::LENGTH);
                auto q = v.is_string() ? expr::evaluateField(v.get<std::string>(), want, none, expr::DocumentUnits{})
                                       : Result<expr::Quantity>(Error("EXPR_SYNTAX"));
                if (!q) return fail(Error("SOL_CHOICE_VALUE").with("name", c.id));
                setValue(c.id, *q);
            } else {
                if (!c.autoChoice.empty() && choice[c.autoChoice] == true) continue;
                const std::string tid = resolveTable(c.fromTable, choice);
                const TableData* t = table(tid);
                if (!t) return fail(Error("SOL_LIBRARY_NOT_FOUND").with("name", tid));
                const int col = t->column(c.fromColumn);
                if (col < 0 && !c.fromTable.empty() && c.fromTable[0] == '$') continue;
                if (col < 0) return fail(Error("SOL_UNKNOWN_COLUMN").with("rule", c.id).with("name", c.fromColumn));
                if (v.is_null() && !t->rows.empty()) v = t->rows.front().texts[size_t(col)];
                const TableRow* hit = nullptr;
                for (const auto& r : t->rows)
                    if (v.is_string() && r.texts[size_t(col)] == v.get<std::string>()) {
                        hit = &r;
                        break;
                    }
                if (!hit || !hit->values[size_t(col)]) return fail(Error("SOL_CHOICE_VALUE").with("name", c.id));
                setValue(c.id, *hit->values[size_t(col)]);
            }
        }
        return true;
    }

    bool compare(const expr::Quantity& a, const std::string& op, const expr::Quantity& b) const {
        const double tol = SOL_EQ_TOL * std::max({1.0, std::abs(a.value), std::abs(b.value)});
        if (op == "=") return std::abs(a.value - b.value) <= tol;
        if (op == "!=") return std::abs(a.value - b.value) > tol;
        if (op == "<") return a.value < b.value - tol;
        if (op == "<=") return a.value <= b.value + tol;
        if (op == ">") return a.value > b.value + tol;
        return a.value >= b.value - tol;
    }

    bool select(const Json& r) {
        const std::string name = r["select"];
        const std::string tid = resolveTable(r["table"], choice);
        const TableData* t = table(tid);
        if (!t) return fail(Error("SOL_LIBRARY_NOT_FOUND").with("name", tid));
        struct Cond {
            int col;
            std::string op;
            expr::Quantity b;
        };
        std::vector<Cond> conds;
        struct TextCond {
            int col;
            std::string text;
        };
        std::vector<TextCond> texts;
        if (r.contains("where"))
            for (const auto& w : r["where"]) {
                const int col = t->column(w[0]);
                if (col < 0) return fail(Error("SOL_UNKNOWN_COLUMN").with("rule", name).with("name", w[0].get<std::string>()));
                if (w[1] == "contains") {
                    texts.push_back({col, w[2].get<std::string>()});
                    continue;
                }
                auto q = expr::evaluateField(w[2].get<std::string>(), std::nullopt, environment(), expr::DocumentUnits{});
                if (!q) return fail(Error("SOL_RULE").with("rule", name).with("cause", q.error().code));
                conds.push_back({col, w[1], *q});
            }
        auto textsMatch = [&](const TableRow& row) {
            for (const auto& c : texts)
                if (size_t(c.col) >= row.texts.size() || row.texts[size_t(c.col)].find(c.text) == std::string::npos) return false;
            return true;
        };
        std::vector<const TableRow*> rows;
        for (const auto& row : t->rows) {
            bool ok = textsMatch(row);
            for (const auto& c : conds) {
                if (!ok) break;
                const auto& a = row.values[size_t(c.col)];
                if (!a) {
                    ok = false;
                    break;
                }
                if (!(a->dim == c.b.dim)) return fail(Error("SOL_RULE_DIM").with("rule", name));
                ok = ok && compare(*a, c.op, c.b);
            }
            if (ok) rows.push_back(&row);
        }
        if (r.contains("order")) {
            const int col = t->column(r["order"][0]);
            if (col < 0) return fail(Error("SOL_UNKNOWN_COLUMN").with("rule", name).with("name", r["order"][0].get<std::string>()));
            const bool asc = r["order"][1] == "asc";
            std::stable_sort(rows.begin(), rows.end(), [&](const TableRow* x, const TableRow* y) {
                const auto& a = x->values[size_t(col)];
                const auto& b = y->values[size_t(col)];
                if (!a || !b) return bool(a) && !b;
                return asc ? a->value < b->value : a->value > b->value;
            });
        }
        if (rows.empty() && r.value("nearest", false) && !conds.empty()) {
            const Cond& last = conds.back();
            const TableRow* best = nullptr;
            double bestGap = 0;
            for (const auto& row : t->rows) {
                bool ok = textsMatch(row);
                for (size_t k = 0; k + 1 < conds.size() && ok; ++k) {
                    const auto& a = row.values[size_t(conds[k].col)];
                    ok = a && compare(*a, conds[k].op, conds[k].b);
                }
                const auto& a = row.values[size_t(last.col)];
                if (!ok || !a || !(a->dim == last.b.dim)) continue;
                const double gap = std::abs(a->value - last.b.value);
                if (!best || gap < bestGap - SOL_EQ_TOL * std::max(1.0, gap)) best = &row, bestGap = gap;
            }
            if (best) {
                rows.push_back(best);
                const TableDef* td = def.table(tid);
                plan.warnings.push_back(
                    Error("SOL_NEAREST_ROW").with("rule", name).with("name", td && !td->title.empty() ? td->title : tid).with("row", best->name));
            }
        }
        if (rows.empty()) return fail(Error("SOL_NO_ROW").with("rule", name).with("table", tid));
        const TableRow* row = rows.front();
        for (auto it = env.begin(); it != env.end();)
            it = it->first.rfind(name + ".", 0) == 0 ? env.erase(it) : std::next(it);
        for (size_t k = 0; k < t->columns.size(); ++k) env.insert_or_assign(name + "." + t->columns[k], row->values[k]);
        picked[name] = {tid, row};
        std::erase_if(plan.rows, [&](const RowPick& p) { return p.rule == name; });
        plan.rows.push_back({name, tid, row->name});
        return true;
    }

    bool boltNut(const Json& r) {
        auto f = picked.find(r["fastener"].get<std::string>());
        auto n = picked.find(r["nut"].get<std::string>());
        if (f == picked.end() || n == picked.end()) return true;
        const TableRow& fr = *f->second.second;
        const TableRow& nr = *n->second.second;
        auto pc = [](const TableRow& row) {
            auto it = row.strings.find("pc");
            return it == row.strings.end() ? std::string() : it->second;
        };
        const std::string fc = pc(fr), nc = pc(nr);
        if (auto fn = fastenerClass(fc), nn = nutClass(nc); fn && nn && *fn > *nn)
            return fail(Error("SOL_NUT_CLASS").with("rule", "boltNut").with("fastener", fc).with("nut", nc));
        const TableData* ft = table(f->second.first);
        const TableData* nt = table(n->second.first);
        const int fs = ft ? ft->column("s") : -1, ns = nt ? nt->column("s") : -1, fd = ft ? ft->column("d") : -1;
        if (fs >= 0 && ns >= 0 && fr.values[size_t(fs)] && nr.values[size_t(ns)]) {
            const double a = fr.values[size_t(fs)]->value, b = nr.values[size_t(ns)]->value;
            const bool socket = fd >= 0 && fr.values[size_t(fd)] && a <= fr.values[size_t(fd)]->value;
            if (!socket && std::abs(a - b) > SOL_EQ_TOL * std::max({1.0, std::abs(a), std::abs(b)}))
                plan.warnings.push_back(Error("SOL_WRENCH_SIZE").with("rule", "boltNut").with("fastener", a).with("nut", b));
        }
        return true;
    }

    bool range(const Json& r) {
        std::array<expr::Quantity, 3> q;
        const char* keys[] = {"value", "min", "max"};
        for (size_t k = 0; k < 3; ++k) {
            auto v = expr::evaluateField(r[keys[k]].get<std::string>(), std::nullopt, environment(), expr::DocumentUnits{});
            if (!v) return fail(Error("SOL_RULE").with("rule", "range").with("cause", v.error().code));
            q[k] = *v;
        }
        if (!(q[0].dim == q[1].dim) || !(q[0].dim == q[2].dim)) return fail(Error("SOL_RULE_DIM").with("rule", "range"));
        if (compare(q[0], ">=", q[1]) && compare(q[0], "<=", q[2])) return true;
        Error e("SOL_RANGE");
        e.with("rule", "range");
        for (size_t k = 0; k < 3; ++k) e.with(keys[k], valueText(q[k]).value_or(std::string()));
        return fail(std::move(e));
    }

    bool rules() {
        for (const auto& r : def.rules) {
            if (!holds(r)) continue;
            if (r.contains("check")) {
                if (r["check"] == "range" ? !range(r) : !boltNut(r)) return false;
            } else if (r.contains("let")) {
                const std::string name = r["let"];
                auto q = expr::evaluateField(r["expr"].get<std::string>(), std::nullopt, environment(), expr::DocumentUnits{});
                if (!q) return fail(Error("SOL_RULE").with("rule", name).with("cause", q.error().code));
                setValue(name, *q);
            } else if (!select(r)) {
                return false;
            }
        }
        return true;
    }

    bool outputs() {
        int index = 0;
        for (const auto& o : def.outputs) {
            ++index;
            if (!holds(o)) continue;
            if (o.contains("parts") && missingInputs.count(o["parts"].get<std::string>())) continue;
            if (o.contains("face") && missingInputs.count(o["face"].get<std::string>())) continue;
            const std::string id = o["id"];
            auto num = [&](const Json& text) { return length(text.get<std::string>(), id); };
            double turn = 0;
            if (o.contains("angle")) {
                auto a = expr::evaluateField(o["angle"].get<std::string>(), expr::ANGLE, environment(), expr::DocumentUnits{});
                if (!a) return fail(Error("SOL_RULE").with("rule", id).with("cause", a.error().code));
                turn = a->value * 180 / std::numbers::pi;
            }
            if (o["type"] == "fit") {
                plan.fits.push_back({id, o["title"], o["face"], o["fit"]});
                continue;
            }
            if (o["type"] == "cut" || o["type"] == "boss") {
                CutPlan c;
                c.id = id;
                c.add = o["type"] == "boss";
                c.index = index;
                c.title = o["title"];
                c.parts = o["parts"];
                const Json& t = o["tool"];
                auto profile = [&](const Json& pr, bool radial) -> bool {
                    for (const auto& v : pr) {
                        const Json& to = v.is_object() ? v["to"] : v;
                        auto a = num(to[0]), b = num(to[1]);
                        if (!a || !b) return false;
                        if (radial && *a < 0) return fail(Error("SOL_BAD_TOOL").with("output", id));
                        if (v.is_object()) {
                            auto ma = num(v["through"][0]), mb = num(v["through"][1]);
                            if (!ma || !mb) return false;
                            if (radial && *ma < 0) return fail(Error("SOL_BAD_TOOL").with("output", id));
                            const auto& q = c.polygon.back();
                            const double cross = (*ma - q.first) * (*b - q.second) - (*mb - q.second) * (*a - q.first);
                            const double scale = std::max({1.0, std::hypot(*ma - q.first, *mb - q.second), std::hypot(*a - q.first, *b - q.second)});
                            if (std::abs(cross) <= SOL_EQ_TOL * scale * scale) return fail(Error("SOL_BAD_TOOL").with("output", id));
                            c.arcs[c.polygon.size()] = {*ma, *mb};
                        }
                        c.polygon.push_back({*a, *b});
                    }
                    if (!radial && def.formatVersion >= 4 && c.polygon.size() > 2 && pr.back().is_object()) {
                        const auto& f = c.polygon.front();
                        const auto& l = c.polygon.back();
                        const double tol = SOL_EQ_TOL * std::max({1.0, std::abs(f.first), std::abs(f.second)});
                        if (std::abs(l.first - f.first) <= tol && std::abs(l.second - f.second) <= tol) {
                            c.arcs[0] = c.arcs[c.polygon.size() - 1];
                            c.arcs.erase(c.polygon.size() - 1);
                            c.polygon.pop_back();
                        }
                    }
                    return true;
                };
                if (t.contains("revolve")) {
                    if (!profile(t["revolve"], true)) return false;
                    if (t.contains("revolveAxis")) {
                        for (size_t m = 0; m < 3; ++m) {
                            auto x = num(t["revolveAxis"]["center"][m]);
                            if (!x) return false;
                            c.origin[m] = *x;
                        }
                        c.axis = t["revolveAxis"]["axis"].get<std::string>()[0];
                    }
                } else if (t.contains("prism")) {
                    c.revolve = false;
                    c.prism = true;
                    if (!profile(t["prism"]["profile"], false)) return false;
                    auto a = num(t["prism"]["z"][0]), b = num(t["prism"]["z"][1]);
                    if (!a || !b) return false;
                    if (!(*a < *b)) return fail(Error("SOL_BAD_TOOL").with("output", id));
                    c.box[4] = *a, c.box[5] = *b;
                    if (t["prism"].contains("axis")) c.axis = t["prism"]["axis"].get<std::string>()[0];
                    if (t["prism"].contains("twist")) {
                        auto tw = expr::evaluateField(t["prism"]["twist"].get<std::string>(), expr::ANGLE, environment(), expr::DocumentUnits{});
                        if (!tw) return fail(Error("SOL_RULE").with("rule", id).with("cause", tw.error().code));
                        c.twist = tw->value * 180 / std::numbers::pi;
                        if (!(std::abs(c.twist) <= SOL_TWIST_MAX)) return fail(Error("SOL_BAD_TOOL").with("output", id));
                    }
                } else if (t.contains("disc")) {
                    auto r = num(t["disc"]["radius"]), w = num(t["disc"]["width"]);
                    if (!r || !w) return false;
                    if (!(*r > 0 && *w > 0)) return fail(Error("SOL_BAD_TOOL").with("output", id));
                    for (size_t m = 0; m < 3; ++m) {
                        auto x = num(t["disc"]["center"][m]);
                        if (!x) return false;
                        c.origin[m] = *x;
                    }
                    c.axis = t["disc"]["axis"].get<std::string>()[0];
                    if (c.axis == 'z') c.axis = 'c';
                    c.polygon = {{0, -*w / 2}, {*r, -*w / 2}, {*r, *w / 2}, {0, *w / 2}};
                } else {
                    c.revolve = false;
                    int k = 0;
                    for (const char* ax : {"x", "y", "z"}) {
                        auto a = num(t["box"][ax][0]), b = num(t["box"][ax][1]);
                        if (!a || !b) return false;
                        if (!(*a < *b)) return fail(Error("SOL_BAD_TOOL").with("output", id));
                        c.box[size_t(k++)] = *a, c.box[size_t(k++)] = *b;
                    }
                }
                if (o.contains("thread")) {
                    auto d = num(o["thread"]["d"]), p = num(o["thread"]["pitch"]), l = num(o["thread"]["length"]);
                    if (!d || !p || !l) return false;
                    c.thread = std::array<double, 3>{*d, *p, *l};
                }
                c.fit = o.value("fit", std::string());
                c.angle = turn;
                if (auto ref = fitReference(c.fit)) {
                    auto pk = picked.find(ref->first);
                    if (pk == picked.end()) return fail(Error("SOL_BAD_OUTPUT").with("output", id));
                    const TableData* ft = table(pk->second.first);
                    const int col = ft ? ft->column(ref->second) : -1;
                    if (col < 0) return fail(Error("SOL_UNKNOWN_COLUMN").with("rule", id).with("name", ref->second));
                    c.fit = pk->second.second->texts[size_t(col)];
                }
                if (!t.contains("pattern")) {
                    plan.cuts.push_back(std::move(c));
                    continue;
                }
                auto n = expr::evaluateField(t["pattern"]["count"].get<std::string>(), expr::DIMLESS, environment(), expr::DocumentUnits{});
                if (!n) return fail(Error("SOL_RULE").with("rule", id).with("cause", n.error().code));
                const double cnt = n->value;
                if (!(cnt >= 1) || std::abs(cnt - std::round(cnt)) > 1e-9 || cnt > SOL_PATTERN_MAX)
                    return fail(Error("SOL_BAD_TOOL").with("output", id));
                double angle = 360;
                if (t["pattern"].contains("angle")) {
                    auto a = expr::evaluateField(t["pattern"]["angle"].get<std::string>(), expr::ANGLE, environment(), expr::DocumentUnits{});
                    if (!a) return fail(Error("SOL_RULE").with("rule", id).with("cause", a.error().code));
                    angle = a->value * 180 / std::numbers::pi;
                }
                const int count = int(std::lround(cnt));
                for (int k = 1; k <= count; ++k) {
                    CutPlan ck = c;
                    ck.id = id + "." + std::to_string(k);
                    ck.copy = k;
                    ck.angle = turn + (k - 1) * angle / count;
                    ck.about = t["pattern"].value("about", std::string());
                    plan.cuts.push_back(std::move(ck));
                }
            } else {
                PartPlan p;
                p.id = id;
                p.title = o["title"];
                p.table = resolveTable(o["table"], choice);
                const TableDef* td = def.table(p.table);
                if (!td || td->library.empty()) return fail(Error("SOL_BAD_OUTPUT").with("output", id));
                auto pk = picked.find(o["row"].get<std::string>());
                if (pk == picked.end() || pk->second.first != p.table) return fail(Error("SOL_BAD_OUTPUT").with("output", id));
                p.row = pk->second.second->name;
                p.designation = pk->second.second->designation;
                auto z = num(o["z"]);
                if (!z) return false;
                p.z = *z;
                if (o.contains("x")) {
                    auto x = num(o["x"]);
                    if (!x) return false;
                    p.x = *x;
                }
                if (o.contains("y")) {
                    auto y = num(o["y"]);
                    if (!y) return false;
                    p.y = *y;
                }
                p.in = o["direction"] == "in";
                if (o.contains("vars"))
                    for (auto it = o["vars"].begin(); it != o["vars"].end(); ++it) {
                        auto q = expr::evaluateField(it.value().get<std::string>(), std::nullopt, environment(), expr::DocumentUnits{});
                        if (!q) return fail(Error("SOL_RULE").with("rule", id).with("cause", q.error().code));
                        auto text = valueText(*q);
                        if (!text) return fail(Error("SOL_RULE").with("rule", id).with("cause", std::string("EXPR_DIMENSION")));
                        p.vars[it.key()] = *text;
                    }
                if (o["direction"] == "x" || o["direction"] == "y") p.axis = o["direction"].get<std::string>()[0];
                if (o["direction"] == "yr") p.axis = 'r';
                p.angle = turn;
                if (o["direction"] == "frame") p.axis = 'f';
                if (o["direction"] == "frameFlip") p.axis = 'g';
                if (o.contains("tilt")) {
                    auto a = expr::evaluateField(o["tilt"].get<std::string>(), expr::ANGLE, environment(), expr::DocumentUnits{});
                    if (!a) return fail(Error("SOL_RULE").with("rule", id).with("cause", a.error().code));
                    p.tilt = a->value * 180 / std::numbers::pi;
                }
                if (o.contains("trim")) p.trim = o["trim"].get<std::string>();
                if (!o.contains("pattern")) {
                    if (o["direction"] == "frame") p.axis = 'f';
                plan.parts.push_back(std::move(p));
                    continue;
                }
                auto n = expr::evaluateField(o["pattern"]["count"].get<std::string>(), expr::DIMLESS, environment(), expr::DocumentUnits{});
                if (!n) return fail(Error("SOL_RULE").with("rule", id).with("cause", n.error().code));
                const double cnt = n->value;
                if (!(cnt >= 1 && cnt <= SOL_PATTERN_MAX && std::abs(cnt - std::round(cnt)) < 1e-9))
                    return fail(Error("SOL_BAD_TOOL").with("output", id));
                double angle = 360;
                if (o["pattern"].contains("angle")) {
                    auto a = expr::evaluateField(o["pattern"]["angle"].get<std::string>(), expr::ANGLE, environment(), expr::DocumentUnits{});
                    if (!a) return fail(Error("SOL_RULE").with("rule", id).with("cause", a.error().code));
                    angle = a->value * 180 / std::numbers::pi;
                }
                const int count = int(std::lround(cnt));
                for (int k = 1; k <= count; ++k) {
                    PartPlan pc = p;
                    const double phi = (k - 1) * angle / count * std::numbers::pi / 180;
                    pc.id = id + "." + std::to_string(k);
                    pc.x = p.x * std::cos(phi) - p.y * std::sin(phi);
                    pc.y = p.x * std::sin(phi) + p.y * std::cos(phi);
                    plan.parts.push_back(std::move(pc));
                }
            }
        }
        return true;
    }
};

}

bool packEndRequired(const Definition& def, const Json& storedChoices, const TableProvider& tables) {
    if (def.framePackEnd.empty()) return false;
    Evaluator ev{def, tables, {}, {}, choiceValues(def, storedChoices), {}, {}};
    if (!ev.choices()) return true;
    return ev.packEndRequired();
}

Plan evaluate(const Definition& def, const Json& storedChoices, const std::vector<Value>& inputMeasures,
              const TableProvider& tables, const PackMeasure& pack) {
    Evaluator ev{def, tables, {}, {}, choiceValues(def, storedChoices), {}, {}};
    ev.plan.packEndRequired = !def.framePackEnd.empty();
    if (!ev.choices()) return ev.plan;
    if (!def.framePackEnd.empty()) ev.plan.packEndRequired = ev.packEndRequired();
    for (const auto& v : inputMeasures) ev.setValue(v.name, v.q);
    for (const auto& in : def.inputs)
        if (in.optional && in.type != "point" &&
            std::none_of(inputMeasures.begin(), inputMeasures.end(), [&](const Value& v) { return v.name.rfind(in.id + ".", 0) == 0; }))
            ev.missingInputs.insert(in.id);
    if (def.probe) {
        auto rho = ev.length(*def.probe, "pack");
        if (!rho) return ev.plan;
        if (!(*rho > 0)) {
            ev.fail(Error("SOL_RULE").with("rule", std::string("pack")).with("cause", std::string("SOL_PROBE")));
            return ev.plan;
        }
        auto m = pack(*rho);
        if (!m) {
            ev.fail(m.error());
            return ev.plan;
        }
        for (const auto& v : *m) ev.setValue(v.name, v.q);
    }
    if (!ev.rules()) return ev.plan;
    for (const auto& c : def.choices) {
        if (c.autoChoice.empty() || ev.choice[c.autoChoice] != true) continue;
        auto pk = ev.picked.find(c.autoRow);
        if (pk == ev.picked.end()) continue;
        const TableData* t = ev.table(pk->second.first);
        const int col = t ? t->column(c.fromColumn) : -1;
        if (col < 0) continue;
        ev.plan.autoValues[c.id] = pk->second.second->texts[size_t(col)];
        if (pk->second.second->values[size_t(col)]) ev.setValue(c.id, *pk->second.second->values[size_t(col)]);
    }
    ev.outputs();
    return ev.plan;
}

int solFormatVersion() { return SOL_FORMAT_VERSION; }

}
