// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "solutions/solutions.h"

#include "base_util/files.h"
#include "base_util/package_fs.h"
#include "base_util/strings.h"
#include "doc/table_text.h"
#include "library/texts.h"

#include <algorithm>
#include <filesystem>
#include <fstream>

namespace construe::solutions {

namespace fs = std::filesystem;

namespace {

Error toolError(const std::string& output, int line, const char* reason) {
    return Error("SOL_TOOL_TEXT").with("output", output).with("line", double(line)).with("reason", std::string(reason));
}

struct ToolLine {
    int line = 0;
    std::vector<std::string> fields;
};

Result<std::vector<ToolLine>> toolLines(const std::string& text, const std::string& output, const std::vector<size_t>& counts) {
    std::vector<ToolLine> out;
    int line = 0;
    size_t a = 0;
    while (a <= text.size()) {
        size_t b = text.find('\n', a);
        if (b == std::string::npos) b = text.size();
        ++line;
        const std::string l = trim(text.substr(a, b - a));
        a = b + 1;
        if (l.empty()) continue;
        ToolLine tl{line, {}};
        size_t from = 0;
        for (;;) {
            const auto semi = l.find(';', from);
            std::string f = trim(l.substr(from, semi == std::string::npos ? std::string::npos : semi - from));
            if (f.empty()) return toolError(output, line, "fields");
            tl.fields.push_back(std::move(f));
            if (semi == std::string::npos) break;
            from = semi + 1;
        }
        if (std::find(counts.begin(), counts.end(), tl.fields.size()) == counts.end()) return toolError(output, line, "fields");
        out.push_back(std::move(tl));
    }
    return out;
}

Json profileJson(const std::vector<ToolLine>& lines, bool& arcs) {
    Json poly = Json::array();
    for (const auto& l : lines) {
        if (l.fields.size() == 2) {
            poly.push_back(Json::array({l.fields[0], l.fields[1]}));
        } else {
            arcs = true;
            poly.push_back(Json{{"to", Json::array({l.fields[0], l.fields[1]})}, {"through", Json::array({l.fields[2], l.fields[3]})}});
        }
    }
    return poly;
}

std::string profileText(const Json& poly) {
    std::string out;
    for (const auto& v : poly) {
        if (v.is_object())
            out += v["to"][0].get<std::string>() + "; " + v["to"][1].get<std::string>() + "; " + v["through"][0].get<std::string>() +
                   "; " + v["through"][1].get<std::string>() + "\n";
        else
            out += v[0].get<std::string>() + "; " + v[1].get<std::string>() + "\n";
    }
    return out;
}

Json queryJson(const std::vector<ChoiceDef::Query>& query) {
    Json out = Json::array();
    for (const auto& q : query) {
        Json e = {{"kind", q.kinds}};
        if (!q.columns.empty()) e["columns"] = q.columns;
        if (q.when.is_array() && !q.when.empty()) e["when"] = q.when;
        out.push_back(std::move(e));
    }
    return out;
}

Json whenJson(const std::vector<RecordedWhen>& when, const std::vector<ChoiceDef>& choices) {
    Json out = Json::array();
    for (const auto& w : when) {
        bool isBool = false;
        for (const auto& c : choices) isBool = isBool || (c.id == w.choice && c.type == "bool");
        Json v = isBool ? Json(w.value == "true") : Json(w.value);
        out.push_back(Json::array({w.choice, w.op, v}));
    }
    return out;
}

std::vector<RecordedWhen> whenOf(const Json& o) {
    std::vector<RecordedWhen> out;
    if (o.contains("when"))
        for (const auto& w : o["when"])
            out.push_back({w[0].get<std::string>(), w[1].get<std::string>(),
                           w[2].is_boolean() ? std::string(w[2].get<bool>() ? "true" : "false") : w[2].get<std::string>()});
    return out;
}

Error unsupported(const std::string& field) { return Error("SOL_RECORD_UNSUPPORTED").with("field", field); }

}

Result<std::map<std::string, DataTable>> recordedTables(const Recording& r) {
    std::map<std::string, DataTable> out;
    for (const auto& t : r.tables) {
        if (t.file.empty()) continue;
        const auto it = r.csv.find(t.id);
        auto parsed = doc::parseTableText(it == r.csv.end() ? std::string() : it->second);
        if (!parsed) {
            const Error& e = parsed.error();
            std::string reason = e.stringParam("reason") ? *e.stringParam("reason") : std::string();
            if (reason == "duplicateName") reason = "duplicateRow";
            return Error("SOL_TABLE_TEXT")
                .with("file", t.id + ".csv")
                .with("reason", reason)
                .with("line", e.numberParam("line").value_or(1))
                .with("column", e.numberParam("column").value_or(1));
        }
        out[t.id] = DataTable{parsed->header, parsed->rows};
    }
    return out;
}

Result<Json> recordDefinition(const Recording& r) {
    using J = construe::Json;
    J j = J::object();
    j["format"] = "construe-solution";
    int version = 1;
    j["formatVersion"] = version;
    j["id"] = r.id;
    j["title"] = r.title;
    if (!r.description.empty()) j["description"] = r.description;
    J section = J::array();
    for (const auto& s : r.section) section.push_back(s);
    if (section.empty()) section.push_back(library::LIB_SECTION_USER_SOLUTIONS);
    j["section"] = section;
    J inputs = J::array();
    std::string lastFace, frameFace, frameAxis, framePoint;
    for (const auto& in : r.inputs) {
        J ij = {{"id", in.id}, {"type", in.type}, {"title", in.title}};
        if (in.optional) ij["optional"] = true;
        if (in.type == "face") {
            lastFace = in.id;
            if (frameFace.empty() && !in.optional) frameFace = in.id;
        } else if (in.type == "cylinder") {
            if (frameAxis.empty()) frameAxis = in.id;
        } else if (in.type == "point") {
            if (lastFace.empty()) return Error("SOL_RECORD_FRAME").with("name", in.id);
            ij["face"] = lastFace;
            if (framePoint.empty()) framePoint = in.id;
        }
        inputs.push_back(std::move(ij));
    }
    if (frameFace.empty() || (frameAxis.empty() && framePoint.empty())) return Error("SOL_RECORD_FRAME").with("name", std::string());
    j["inputs"] = inputs;
    J frame = {{"face", frameFace}};
    if (!frameAxis.empty()) frame["axis"] = frameAxis;
    if (!framePoint.empty()) frame["point"] = framePoint;
    if (!r.packEnd.empty()) frame["packEnd"] = r.packEnd;
    j["frame"] = frame;
    if (r.probe) j["pack"] = {{"probe", *r.probe}};
    if (!r.choices.empty()) {
        J choices = J::array();
        for (const auto& c : r.choices) {
            J cj = {{"id", c.id}, {"title", c.title}, {"type", c.type}};
            if (c.type == "table" || c.type == "list") {
                if (!c.options.empty() || c.query.empty()) cj["options"] = c.options;
                if (!c.labels.empty()) cj["labels"] = c.labels;
                if (c.type == "table" && !c.query.empty()) cj["query"] = queryJson(c.query);
            }
            if (c.type == "value") {
                cj["from"] = {{"table", c.fromTable}, {"column", c.fromColumn}};
                if (!c.label.empty()) cj["label"] = c.label;
            }
            if (!c.defaultValue.is_null()) cj["default"] = c.defaultValue;
            if (c.type == "bool" && !c.variants.empty()) cj["variants"] = c.variants;
            if (c.type == "value" && !c.autoChoice.empty()) cj["auto"] = {{"choice", c.autoChoice}, {"row", c.autoRow}};
            choices.push_back(std::move(cj));
        }
        j["choices"] = choices;
    }
    if (!r.tables.empty()) {
        J tables = J::array();
        for (const auto& t : r.tables) {
            J tj = {{"id", t.id}};
            if (!t.builtin.empty()) tj["builtin"] = t.builtin;
            if (t.builtin == "tapDrills") version = std::max(version, 2);
            else if (!t.file.empty()) tj["file"] = t.id + ".csv";
            else tj["library"] = t.library;
            if (!t.title.empty()) tj["title"] = t.title;
            tables.push_back(std::move(tj));
        }
        j["tables"] = tables;
    }
    if (!r.rules.empty()) {
        J rules = J::array();
        for (const auto& x : r.rules) {
            if (x.kind == "let") {
                J rj = {{"let", x.name}, {"expr", x.expr}};
                if (!x.when.empty()) rj["when"] = whenJson(x.when, r.choices);
                rules.push_back(std::move(rj));
                continue;
            }
            J where = J::array();
            if (!x.column.empty()) where.push_back(J::array({x.column, x.op, x.expr}));
            for (const auto& w : x.where) where.push_back(J::array({w.column, w.op, w.expr}));
            J rj = {{"select", x.name}, {"table", x.table}};
            if (!where.empty()) rj["where"] = where;
            if (!x.order.empty()) rj["order"] = J::array({x.orderColumn.empty() ? x.column : x.orderColumn, x.order});
            if (x.nearest) rj["nearest"] = true;
            if (!x.when.empty()) rj["when"] = whenJson(x.when, r.choices);
            rules.push_back(std::move(rj));
        }
        j["rules"] = rules;
    }
    J outputs = J::array();
    for (size_t i = 0; i < r.outputs.size(); ++i) {
        const auto& o = r.outputs[i];
        const std::string id = "o" + std::to_string(i + 1);
        if (o.kind == "part") {
            J pj = {{"id", id}, {"type", "part"}, {"title", o.title}, {"table", o.table}, {"row", o.row}, {"z", o.z}};
            if (!o.x.empty()) pj["x"] = o.x;
            if (!o.y.empty()) pj["y"] = o.y;
            pj["direction"] = o.direction;
            if (!o.when.empty()) pj["when"] = whenJson(o.when, r.choices);
            outputs.push_back(std::move(pj));
            continue;
        }
        const bool profile = o.tool != "box" && o.tool != "disc";
        auto lines = toolLines(o.geometry, id, profile ? std::vector<size_t>{2, 4} : o.tool == "disc" ? std::vector<size_t>{2, 3} : std::vector<size_t>{2});
        if (!lines) return lines.error();
        J tool = J::object();
        bool v2 = false;
        if (o.tool == "box") {
            if (lines->size() != 3) return toolError(id, 0, "count");
            J box = J::object();
            const char* axes[] = {"x", "y", "z"};
            for (size_t k = 0; k < 3; ++k) box[axes[k]] = J::array({(*lines)[k].fields[0], (*lines)[k].fields[1]});
            tool["box"] = box;
        } else if (o.tool == "disc") {
            if (lines->size() != 2) return toolError(id, 0, "count");
            const auto& c = (*lines)[0];
            const auto& rw = (*lines)[1];
            if (c.fields.size() != 3) return toolError(id, c.line, "fields");
            if (rw.fields.size() != 2) return toolError(id, rw.line, "fields");
            tool["disc"] = {{"center", J::array({c.fields[0], c.fields[1], c.fields[2]})}, {"radius", rw.fields[0]},
                            {"width", rw.fields[1]}, {"axis", o.axis}};
            v2 = true;
        } else {
            if (lines->size() < 3) return toolError(id, 0, "count");
            J poly = profileJson(*lines, v2);
            if (o.tool == "prism") {
                J prism = {{"profile", poly}, {"z", J::array({o.zFrom, o.zTo})}};
                if (!o.axis.empty()) prism["axis"] = o.axis;
                if (!o.twist.empty()) prism["twist"] = o.twist;
                tool["prism"] = prism;
                v2 = true;
            } else {
                tool["revolve"] = poly;
            }
        }
        if (!o.patternCount.empty()) {
            J pattern = {{"count", o.patternCount}};
            if (!o.patternAngle.empty()) pattern["angle"] = o.patternAngle;
            tool["pattern"] = pattern;
            v2 = true;
        }
        if (v2) version = std::max(version, 2);
        J cj = {{"id", id}, {"type", "cut"}, {"title", o.title}, {"parts", o.parts}, {"tool", tool}};
        if (!o.threadD.empty() || !o.threadPitch.empty() || !o.threadLength.empty())
            cj["thread"] = {{"d", o.threadD}, {"pitch", o.threadPitch}, {"length", o.threadLength}};
        if (!o.fit.empty()) cj["fit"] = o.fit;
        if (!o.when.empty()) cj["when"] = whenJson(o.when, r.choices);
        outputs.push_back(std::move(cj));
    }
    j["outputs"] = outputs;
    j["formatVersion"] = version;
    if (auto s = checkDefinition(j); !s) return s.error();
    return j;
}

Result<std::string> saveSolution(const std::string& parent, const std::string& folder, const Json& definition,
                                 const std::map<std::string, std::string>& files, bool replace) {
    if (parent.empty()) return Error("API_INVALID_ARGUMENT").with("name", std::string("parent"));
    if (badPackageName(folder)) return Error("API_INVALID_ARGUMENT").with("name", std::string("folder"));
    for (const auto& [name, text] : files)
        if (badPackageName(name) || name == SOL_DESCRIPTION_FILE) return Error("API_INVALID_ARGUMENT").with("name", std::string("files"));
    const fs::path dir = fs::u8path(parent) / fs::u8path(folder);
    const std::string dirText = u8str(dir);
    std::error_code ec;
    if (replace) {
        if (!fs::is_regular_file(dir / SOL_DESCRIPTION_FILE, ec)) return Error("SOL_DESCRIPTION_NOT_FOUND").with("dir", dirText);
    }
    const fs::path work = replace ? fs::u8path(parent) / fs::u8path("." + folder + ".new") : dir;
    if (replace) fs::remove_all(work, ec);
    if (auto made = createPackageFolder(work); !made) return made.error();
    bool written = false;
    {
        std::ofstream f(work / SOL_DESCRIPTION_FILE, std::ios::binary | std::ios::trunc);
        f << definition.dump(2) << '\n';
        written = bool(f);
    }
    for (const auto& [name, text] : files) {
        std::ofstream f(work / fs::u8path(name), std::ios::binary | std::ios::trunc);
        f << text;
        written = written && bool(f);
    }
    if (!written) {
        fs::remove_all(work, ec);
        return Error("IO_WRITE").with("path", dirText);
    }
    auto s = loadSolution(u8str(work));
    if (!s) {
        fs::remove_all(work, ec);
        Error e = s.error();
        if (replace) e = e.with("dir", dirText);
        return e;
    }
    if (!replace) return s->dir;
    const fs::path old = fs::u8path(parent) / fs::u8path("." + folder + ".old");
    fs::remove_all(old, ec);
    fs::rename(dir, old, ec);
    if (ec) {
        fs::remove_all(work, ec);
        return Error("IO_WRITE").with("path", dirText);
    }
    fs::rename(work, dir, ec);
    if (ec) {
        fs::rename(old, dir, ec);
        return Error("IO_WRITE").with("path", dirText);
    }
    fs::remove_all(old, ec);
    auto again = loadSolution(dirText);
    if (!again) return again.error();
    return again->dir;
}

Result<Recording> recordingOf(const Solution& s) {
    const Json& j = s.definition;
    const Definition D = parseDefinition(j);
    Recording r;
    r.id = D.id;
    r.title = D.title;
    r.description = D.description;
    r.section = D.section;
    std::string face, axis, point;
    for (const auto& in : D.inputs) {
        if (in.type == "face" && face.empty() && !in.optional) face = in.id;
        if (in.type == "cylinder" && axis.empty()) axis = in.id;
        if (in.type == "point" && point.empty()) point = in.id;
    }
    if (face != D.frameFace || axis != D.frameAxis || point != D.framePoint) return unsupported("/frame");
    if (!(D.framePackEndRequired.is_boolean() && D.framePackEndRequired.get<bool>())) return unsupported("/frame/packEndRequired");
    r.packEnd = D.framePackEnd;
    if (!D.frameSplit.empty()) return unsupported("/frame/split");
    if (!D.frameEdge.empty()) return unsupported("/frame/edge");
    if (!D.frameAlong.empty()) return unsupported("/frame/along");
    if (!D.frameToward.empty()) return unsupported("/frame/toward");
    std::string lastFace;
    for (size_t i = 0; i < D.inputs.size(); ++i) {
        InputDef in = D.inputs[i];
        if (in.type == "point" && in.face != lastFace) return unsupported("/inputs/" + std::to_string(i) + "/face");
        if (in.type == "face") lastFace = in.id;
        in.face.clear();
        r.inputs.push_back(in);
    }
    r.probe = D.probe;
    for (size_t i = 0; i < D.choices.size(); ++i) {
        r.choices.push_back(D.choices[i]);
    }
    for (size_t i = 0; i < D.tables.size(); ++i) {
        TableDef t = D.tables[i];
        if (!t.file.empty()) {
            if (t.file != t.id + ".csv") return unsupported("/tables/" + std::to_string(i) + "/file");
            const auto it = s.files.find(t.id);
            if (it == s.files.end()) return unsupported("/tables/" + std::to_string(i) + "/file");
            doc::TableText tt{it->second.columns, it->second.rows};
            r.csv[t.id] = doc::writeTableText(tt, ',');
        }
        r.tables.push_back(t);
    }
    for (size_t i = 0; i < D.rules.size(); ++i) {
        const Json& x = D.rules[i];
        const std::string p = "/rules/" + std::to_string(i);
        if (x.contains("check")) return unsupported(p + "/check");
        RecordedRule rr;
        rr.when = whenOf(x);
        if (x.contains("let")) {
            rr.kind = "let";
            rr.name = x["let"];
            rr.expr = x["expr"];
        } else {
            rr.kind = "select";
            rr.name = x["select"];
            rr.table = x["table"];
            rr.nearest = x.value("nearest", false);
            if (x.contains("where"))
                for (size_t k = 0; k < x["where"].size(); ++k) {
                    const auto& w = x["where"][k];
                    if (k == 0) rr.column = w[0], rr.op = w[1], rr.expr = w[2];
                    else rr.where.push_back({w[0], w[1], w[2]});
                }
            if (x.contains("order")) {
                rr.order = x["order"][1];
                if (x["order"][0] != rr.column) rr.orderColumn = x["order"][0];
            }
        }
        r.rules.push_back(std::move(rr));
    }
    for (size_t i = 0; i < D.outputs.size(); ++i) {
        const Json& o = D.outputs[i];
        const std::string p = "/outputs/" + std::to_string(i);
        if (o["id"] != "o" + std::to_string(i + 1)) return unsupported(p + "/id");
        RecordedOutput ro;
        ro.kind = o["type"];
        if (ro.kind == "boss") return unsupported(p + "/type");
        ro.title = o["title"];
        ro.when = whenOf(o);
        if (ro.kind == "part") {
            if (o.contains("vars")) return unsupported(p);
            if (o["direction"] != "in" && o["direction"] != "out") return unsupported(p + "/direction");
            ro.table = o["table"], ro.row = o["row"], ro.z = o["z"], ro.direction = o["direction"];
            ro.x = o.value("x", std::string()), ro.y = o.value("y", std::string());
        } else {
            ro.parts = o["parts"];
            if (ro.parts.rfind("output:", 0) == 0) return unsupported(p + "/parts");
            const Json& t = o["tool"];
            if (t.contains("revolve")) {
                ro.tool = "revolve";
                ro.geometry = profileText(t["revolve"]);
            } else if (t.contains("box")) {
                ro.tool = "box";
                for (const char* ax : {"x", "y", "z"}) ro.geometry += t["box"][ax][0].get<std::string>() + "; " + t["box"][ax][1].get<std::string>() + "\n";
            } else if (t.contains("disc")) {
                const Json& d = t["disc"];
                ro.tool = "disc";
                ro.geometry = d["center"][0].get<std::string>() + "; " + d["center"][1].get<std::string>() + "; " +
                              d["center"][2].get<std::string>() + "\n" + d["radius"].get<std::string>() + "; " +
                              d["width"].get<std::string>() + "\n";
                ro.axis = d["axis"];
            } else {
                const Json& pr = t["prism"];
                ro.tool = "prism";
                ro.geometry = profileText(pr["profile"]);
                ro.zFrom = pr["z"][0], ro.zTo = pr["z"][1];
                ro.axis = pr.value("axis", std::string());
                ro.twist = pr.value("twist", std::string());
            }
            if (t.contains("pattern")) {
                ro.patternCount = t["pattern"]["count"];
                ro.patternAngle = t["pattern"].value("angle", std::string());
            }
            if (o.contains("thread")) ro.threadD = o["thread"]["d"], ro.threadPitch = o["thread"]["pitch"], ro.threadLength = o["thread"]["length"];
            ro.fit = o.value("fit", std::string());
        }
        r.outputs.push_back(std::move(ro));
    }
    return r;
}

}
