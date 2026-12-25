// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "library/library.h"
#include "library/format_version.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"

#include "base_util/charconv.h"
#include "base_util/files.h"
#include "base_ids/hash.h"
#include "base_util/long_path.h"
#include "base_util/package_fs.h"
#include "sketch/data.h"
#include "base_util/strings.h"
#include "doc/schema.h"
#include "doc/table_text.h"
#include "doc/traverse.h"
#include "expr/variables.h"

#include <algorithm>
#include <regex>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

namespace construe::library {

namespace fs = std::filesystem;

namespace {

const unsigned char kLibrarySchemaData[] = {
#include "library/library_schema_data.inc"
};

const doc::Schema& librarySchema() {
    static const doc::Schema s = doc::embeddedSchema(kLibrarySchemaData, sizeof(kLibrarySchemaData));
    return s;
}

Error libError(const char* code, const std::string& dir, const std::string& file) {
    return Error(code).with("dir", dir).with("file", file);
}

std::string trimmed(const std::string& s) { return trim(s, " \t"); }

StandardRef standardFrom(const Json& j) {
    StandardRef s;
    s.code = j["code"];
    if (j.contains("year")) s.year = static_cast<int>(j["year"].get<double>());
    if (j.contains("designation")) s.designation = j["designation"];
    if (j.contains("degree")) s.degree = j["degree"];
    if (j.contains("sizes")) s.sizes = j["sizes"];
    return s;
}

Description descriptionFrom(const Json& j) {
    Description d;
    d.id = j["id"];
    d.title = j["title"];
    if (j.contains("description")) d.description = j["description"];
    d.section = migrateSection(j["section"].get<std::vector<std::string>>());
    for (const auto& s : j["standards"]) d.standards.push_back(standardFrom(s));
    if (j.contains("equivalents"))
        for (const auto& s : j["equivalents"]) d.equivalents.push_back(standardFrom(s));
    if (j.contains("icon")) d.icon = j["icon"];
    if (j.contains("template")) d.templateFile = j["template"];
    if (j.contains("element")) d.element = j["element"];
    if (j.contains("sizes")) d.sizesFile = j["sizes"];
    d.keyVariables = j["keyVariables"].get<std::vector<std::string>>();
    if (j.contains("defaultSize")) d.defaultSize = j["defaultSize"];
    d.designation = j["designation"];
    d.isoAnalog = j.value("isoAnalog", false);
    d.kind = j.value("kind", std::string());
    if (j.contains("source"))
        for (const auto& s : j["source"]) {
            Source x;
            x.standard = s["standard"];
            if (s.contains("table")) x.table = s["table"];
            if (s.contains("note")) x.note = s["note"];
            d.source.push_back(x);
        }
    if (j.contains("attachments"))
        for (const auto& a : j["attachments"]) {
            Attachment x;
            x.name = a["name"];
            x.kind = a["kind"];
            x.ref = a["ref"];
            x.flip = a.value("flip", false);
            x.label = a["label"];
            x.mate = a.value("mate", std::string());
            x.optional = a.value("optional", false);
            x.autoRule = a.value("auto", std::string());
            x.matchDiameter = a.value("matchDiameter", false);
            x.diameterKey = a.value("diameterKey", std::string());
            x.diameter = a.value("diameter", std::string());
            if (a.contains("range")) x.rangeMin = a["range"][0], x.rangeMax = a["range"][1];
            x.offset = a.value("offset", std::string());
            d.attachments.push_back(x);
        }
    if (j.contains("cuts"))
        for (const auto& c : j["cuts"]) {
            Cut x;
            x.name = c["name"];
            x.title = c["title"];
            x.attachment = c["attachment"];
            x.atPlace = c.value("atPlace", false);
            auto range = [](const Json& r) { return Cut::Range{r[0].get<std::string>(), r[1].get<std::string>()}; };
            if (c.contains("revolve")) {
                bool arcs = false;
                for (const auto& v : c["revolve"]) arcs = arcs || v.is_object();
                for (const auto& v : c["revolve"]) {
                    x.revolve.push_back(range(v.is_object() ? v["to"] : v));
                    if (arcs) x.through.push_back(v.is_object() ? std::optional<Cut::Range>(range(v["through"])) : std::nullopt);
                }
            }
            if (c.contains("box")) x.box = std::array<Cut::Range, 3>{range(c["box"]["x"]), range(c["box"]["y"]), range(c["box"]["z"])};
            if (c.contains("disc")) {
                const auto& dj = c["disc"];
                Cut::Disc dd;
                for (size_t k = 0; k < 3; ++k) dd.center[k] = dj["center"][k];
                dd.radius = dj["radius"];
                dd.width = dj["width"];
                dd.axis = dj.value("axis", std::string("x"));
                x.disc = dd;
            }
            if (c.contains("prism")) {
                Cut::Prism pz;
                for (const auto& v : c["prism"]["profile"]) pz.profile.push_back(range(v));
                pz.z = range(c["prism"]["z"]);
                x.prism = pz;
            }
            if (c.contains("pattern")) {
                x.patternCount = c["pattern"]["count"];
                x.patternAngle = c["pattern"].value("angle", std::string());
            }
            d.cuts.push_back(x);
        }
    d.kit = j.contains("kit");
    if (j.contains("version")) d.version = j["version"].get<int>();
    if (j.contains("profile")) d.profile = j["profile"];
    if (j.contains("options"))
        for (const auto& o : j["options"]) {
            Option x;
            x.variable = o["variable"];
            x.title = o["title"];
            for (const auto& v : o["values"]) x.values.push_back({v["value"], v["label"], v.value("when", std::string())});
            d.options.push_back(x);
        }
    return d;
}

bool optionDiameterKey(const Description& d, const Attachment& a) {
    return !a.diameterKey.empty() && std::find(d.keyVariables.begin(), d.keyVariables.end(), a.diameterKey) == d.keyVariables.end() &&
           std::any_of(d.options.begin(), d.options.end(), [&](const Option& o) { return o.variable == a.diameterKey; });
}

bool v5Rule(const std::string& rule) {
    static const std::regex format(R"(\{[^{}:]+:(pick|pre):)");
    return std::regex_search(rule, format);
}
bool v5Designation(const Description& d) {
    return v5Rule(d.designation) || std::any_of(d.standards.begin(), d.standards.end(), [](const StandardRef& s) { return v5Rule(s.designation); });
}

Json descriptionToJson(const Description& d) {
    Json j = Json::object();
    j["format"] = "construe-library-part";
    const bool v4 = std::any_of(d.cuts.begin(), d.cuts.end(), [](const Cut& c) { return c.v4(); }) ||
                    std::any_of(d.attachments.begin(), d.attachments.end(), [](const Attachment& a) { return a.v4(); });
    const bool v3 = std::any_of(d.cuts.begin(), d.cuts.end(), [](const Cut& c) { return c.v3(); }) ||
                    std::any_of(d.attachments.begin(), d.attachments.end(), [](const Attachment& a) { return a.cutOnly(); });
    const bool v5 = std::any_of(d.attachments.begin(), d.attachments.end(), [&](const Attachment& a) { return optionDiameterKey(d, a); }) ||
                    v5Designation(d);
    j["formatVersion"] = d.version > 0 || v5 ? 5 : d.kit || v4 ? 4 : v3 ? 3 : std::any_of(d.cuts.begin(), d.cuts.end(), [](const Cut& c) { return c.v2(); }) ? 2 : 1;
    j["id"] = d.id;
    j["title"] = d.title;
    if (!d.description.empty()) j["description"] = d.description;
    j["section"] = d.section;
    auto stdJson = [](const StandardRef& s, bool withRule) {
        Json o = Json::object();
        o["code"] = s.code;
        if (s.year) o["year"] = *s.year;
        if (withRule && !s.designation.empty()) o["designation"] = s.designation;
        if (withRule && !s.sizes.empty()) o["sizes"] = s.sizes;
        if (!withRule && !s.degree.empty()) o["degree"] = s.degree;
        return o;
    };
    Json st = Json::array();
    for (const auto& s : d.standards) st.push_back(stdJson(s, true));
    j["standards"] = st;
    if (!d.equivalents.empty()) {
        Json eq = Json::array();
        for (const auto& s : d.equivalents) eq.push_back(stdJson(s, false));
        j["equivalents"] = eq;
    }
    if (!d.icon.empty()) j["icon"] = d.icon;
    if (d.templateFile != LIB_TEMPLATE_DEFAULT) j["template"] = d.templateFile;
    if (!d.element.empty()) j["element"] = d.element;
    if (d.sizesFile != LIB_SIZES_DEFAULT) j["sizes"] = d.sizesFile;
    j["keyVariables"] = d.keyVariables;
    if (!d.defaultSize.empty()) j["defaultSize"] = d.defaultSize;
    j["designation"] = d.designation;
    if (d.isoAnalog) j["isoAnalog"] = true;
    if (!d.kind.empty()) j["kind"] = d.kind;
    if (!d.source.empty()) {
        Json src = Json::array();
        for (const auto& s : d.source) {
            Json o = Json::object();
            o["standard"] = s.standard;
            if (!s.table.empty()) o["table"] = s.table;
            if (!s.note.empty()) o["note"] = s.note;
            src.push_back(o);
        }
        j["source"] = src;
    }
    if (!d.attachments.empty()) {
        Json at = Json::array();
        for (const auto& a : d.attachments) {
            Json o = Json::object();
            o["name"] = a.name;
            o["kind"] = a.kind;
            o["ref"] = a.ref;
            if (a.flip) o["flip"] = true;
            o["label"] = a.label;
            if (!a.mate.empty()) o["mate"] = a.mate;
            if (a.optional) o["optional"] = true;
            if (!a.autoRule.empty()) o["auto"] = a.autoRule;
            if (a.matchDiameter) o["matchDiameter"] = true;
            if (!a.diameterKey.empty()) o["diameterKey"] = a.diameterKey;
            if (!a.diameter.empty()) o["diameter"] = a.diameter;
            if (!a.rangeMin.empty()) o["range"] = Json::array({a.rangeMin, a.rangeMax});
            if (!a.offset.empty()) o["offset"] = a.offset;
            at.push_back(o);
        }
        j["attachments"] = at;
    }
    if (!d.cuts.empty()) {
        Json cs = Json::array();
        auto range = [](const Cut::Range& r) { return Json::array({r.first, r.second}); };
        for (const auto& c : d.cuts) {
            Json o = Json::object();
            o["name"] = c.name;
            o["title"] = c.title;
            o["attachment"] = c.attachment;
            if (c.atPlace) o["atPlace"] = true;
            if (!c.revolve.empty()) {
                Json pts = Json::array();
                for (size_t i = 0; i < c.revolve.size(); ++i)
                    if (i < c.through.size() && c.through[i]) pts.push_back(Json{{"to", range(c.revolve[i])}, {"through", range(*c.through[i])}});
                    else pts.push_back(range(c.revolve[i]));
                o["revolve"] = pts;
            }
            if (c.box) o["box"] = Json{{"x", range((*c.box)[0])}, {"y", range((*c.box)[1])}, {"z", range((*c.box)[2])}};
            if (c.disc) {
                Json dj{{"center", Json::array({c.disc->center[0], c.disc->center[1], c.disc->center[2]})},
                             {"radius", c.disc->radius}, {"width", c.disc->width}};
                if (c.disc->axis != "x") dj["axis"] = c.disc->axis;
                o["disc"] = dj;
            }
            if (c.prism) {
                Json pts = Json::array();
                for (const auto& v : c.prism->profile) pts.push_back(range(v));
                o["prism"] = Json{{"profile", pts}, {"z", range(c.prism->z)}};
            }
            if (!c.patternCount.empty()) {
                Json pj{{"count", c.patternCount}};
                if (!c.patternAngle.empty()) pj["angle"] = c.patternAngle;
                o["pattern"] = pj;
            }
            cs.push_back(o);
        }
        j["cuts"] = cs;
    }
    if (d.kit) j["kit"] = true;
    if (d.version > 0) j["version"] = d.version;
    if (!d.profile.is_null()) j["profile"] = d.profile;
    if (!d.options.empty()) {
        Json os = Json::array();
        for (const auto& o : d.options) {
            Json vs = Json::array();
            for (const auto& v : o.values) {
                Json vj{{"value", v.value}, {"label", v.label}};
                if (!v.when.empty()) vj["when"] = v.when;
                vs.push_back(vj);
            }
            os.push_back(Json{{"variable", o.variable}, {"title", o.title}, {"values", vs}});
        }
        j["options"] = os;
    }
    return j;
}

std::string extensionOf(const std::string& p) {
    const size_t slash = p.rfind('/');
    const size_t dot = p.rfind('.');
    if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) return {};
    std::string e = p.substr(dot);
    for (auto& c : e) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return e;
}

Result<Sizes> parseSizes(const std::string& text, bool json, const std::string& dir, const std::string& file) {
    Sizes out;
    auto textErr = [&](const std::string& reason, int line, int column) {
        return libError("LIB_SIZES_TEXT", dir, file).with("reason", reason).with("line", double(line)).with("column", double(column));
    };
    if (!json) {
        auto t = doc::parseTableText(text);
        if (!t) {
            const Error& e = t.error();
            const std::string reason = e.stringParam("reason") ? *e.stringParam("reason") : std::string();
            const double line = e.numberParam("line").value_or(1), col = e.numberParam("column").value_or(1);
            if (reason == "duplicateName")
                return libError("LIB_DUPLICATE_SIZE", dir, file).with("line", line).with("name", e.stringParam("name") ? *e.stringParam("name") : std::string());
            return textErr(reason, int(line), int(col));
        }
        out.columns = t->header;
        for (const auto& r : t->rows) out.rows.push_back({r.name, r.values});
        return out;
    }
    auto j = parseJsonStrict(text);
    if (!j) {
        const auto [l, c] = lineColumn(text, size_t(j.error().numberParam("position").value_or(0)));
        return textErr("syntax", l, c);
    }
    if (auto s = librarySchema().validateDef(*j, "sizes"); !s) {
        const std::string path = s.error().path.value_or("");
        int line = 1;
        if (path.rfind("/rows/", 0) == 0) line = std::stoi(path.substr(6)) + 2;
        return textErr("schema", line, 1);
    }
    out.columns = (*j)["columns"].get<std::vector<std::string>>();
    std::set<std::string> cols;
    for (size_t k = 0; k < out.columns.size(); ++k)
        if (!cols.insert(out.columns[k]).second) return textErr("duplicateColumn", 1, int(k) + 2);
    std::set<std::string> names;
    const auto& rows = (*j)["rows"];
    for (size_t r = 0; r < rows.size(); ++r) {
        SizeRow row{rows[r]["name"], rows[r]["values"].get<std::vector<std::string>>()};
        if (row.values.size() != out.columns.size()) return textErr("cellCount", int(r) + 2, 1);
        if (!names.insert(row.name).second) return libError("LIB_DUPLICATE_SIZE", dir, file).with("line", double(r + 2)).with("name", row.name);
        out.rows.push_back(std::move(row));
    }
    return out;
}

const doc::Variable* variableNamed(const doc::Document& d, const std::string& name) {
    for (const auto& v : d.variables())
        if (v.name == name) return &v;
    return nullptr;
}

expr::DocumentUnits unitsOf(const doc::Document& d) {
    expr::DocumentUnits u;
    if (auto l = expr::parseLengthUnit(d.lengthUnit())) u.length = *l;
    if (auto a = expr::parseAngleUnit(d.angleUnit())) u.angle = *a;
    return u;
}

}

bool Cut::v2() const {
    return bool(disc) || !patternCount.empty() || std::any_of(through.begin(), through.end(), [](const auto& x) { return x.has_value(); });
}

std::string Attachment::mateType() const { return !mate.empty() ? mate : kind == "axis" ? "concentric" : "coincident"; }

bool Attachment::cutOnly() const { return mate == "none"; }

bool Attachment::v4() const { return !diameter.empty() || !rangeMin.empty() || !offset.empty(); }

bool Cut::v3() const { return bool(prism) || atPlace; }

bool Cut::v4() const { return disc && disc->axis == "y"; }

std::string StandardRef::full() const { return year ? code + "-" + std::to_string(*year) : code; }

int Sizes::column(const std::string& name) const {
    for (size_t k = 0; k < columns.size(); ++k)
        if (columns[k] == name) return int(k);
    return -1;
}

Result<Package> loadPackage(const std::string& dirIn) {
    const fs::path dirPath = u8path(dirIn).lexically_normal();
    std::string dir = u8str(dirPath);
    while (dir.size() > 1 && dir.back() == '/') dir.pop_back();
    const std::string descFile = LIB_DESCRIPTION_FILE;
    const auto descText = readFileBytes(dirPath / descFile);
    if (!descText) return libError("LIB_DESCRIPTION_NOT_FOUND", dir, descFile);
    auto pj = parseJsonStrict(*descText);
    if (!pj) {
        const auto [l, c] = lineColumn(*descText, size_t(pj.error().numberParam("position").value_or(0)));
        return libError("LIB_DESCRIPTION_SYNTAX", dir, descFile).with("line", double(l)).with("column", double(c));
    }
    const Json& j = *pj;
    if (j.is_object() && j.contains("format") && j["format"] == "construe-library-part" && j.contains("formatVersion") &&
        j["formatVersion"].is_number() && j["formatVersion"].get<double>() > LIB_FORMAT_VERSION &&
        std::floor(j["formatVersion"].get<double>()) == j["formatVersion"].get<double>())
        return libError("LIB_NEWER_VERSION", dir, descFile).with("field", std::string("/formatVersion"));
    if (auto s = librarySchema().validate(j); !s) {
        Error e = libError("LIB_DESCRIPTION_SCHEMA", dir, descFile).with("field", s.error().path.value_or(""));
        if (auto* d = s.error().stringParam("detail")) e.with("detail", *d);
        if (auto* n = s.error().stringParam("name")) e.with("name", *n).with("field", s.error().path.value_or("") + "/" + *n);
        return e;
    }
    Package p;
    p.dir = dir;
    p.description = descriptionFrom(j);
    const int formatVersion = static_cast<int>(j["formatVersion"].get<double>());
    const Description& D = p.description;
    if (D.version > 0 && formatVersion < 5) return libError("LIB_DESCRIPTION_SCHEMA", dir, descFile).with("field", std::string("/version"));
    if (D.designation.find_first_not_of(" \t\r\n") == std::string::npos)
        return libError("LIB_EMPTY_DESIGNATION", dir, descFile).with("field", std::string("/designation"));
    for (const auto& [field, value] : std::vector<std::pair<std::string, std::string>>{
             {"/template", D.templateFile}, {"/sizes", D.sizesFile}, {"/icon", D.icon}})
        if (!(field == "/icon" && value.empty()) && badPackagePath(value))
            return libError("LIB_BAD_PATH", dir, descFile).with("field", field);
    const auto templText = readFileBytes(dirPath / u8path(D.templateFile));
    if (!templText) return libError("LIB_TEMPLATE_NOT_FOUND", dir, D.templateFile);
    auto td = doc::parse(*templText);
    if (!td) {
        Error e = libError("LIB_TEMPLATE_INVALID", dir, D.templateFile).with("detail", td.error().code);
        if (td.error().path) e.with("path", *td.error().path);
        return e;
    }
    p.templateDoc = std::move(*td);
    if (!D.element.empty()) {
        const int ei = p.templateDoc->elementIndex(D.element);
        if (ei < 0 || (p.templateDoc->elements()[size_t(ei)].kind() != "part" && p.templateDoc->elements()[size_t(ei)].kind() != "assembly"))
            return libError("LIB_TEMPLATE_ELEMENT", dir, D.templateFile).with("field", std::string("/element"));
        p.element = D.element;
    } else {
        int parts = 0;
        for (const auto& el : p.templateDoc->elements())
            if (el.kind() == "part") ++parts, p.element = el.id();
        if (parts != 1) return libError("LIB_TEMPLATE_ELEMENT", dir, D.templateFile).with("field", std::string("/element"));
    }
    if (D.kit && (formatVersion < 4 || p.templateDoc->elements()[size_t(p.templateDoc->elementIndex(p.element))].kind() != "assembly"))
        return libError("LIB_TEMPLATE_ELEMENT", dir, D.templateFile).with("field", std::string("/kit"));
    {
        bool files = false;
        doc::forEachFileRef(p.templateDoc, [&](const std::string& f) { files = files || !doc::isLibraryRef(f); });
        const bool assemblyElement = p.templateDoc->elements()[size_t(p.templateDoc->elementIndex(p.element))].kind() == "assembly";
        if (files || (!p.templateDoc->libraryParts().empty() && !assemblyElement)) return libError("LIB_TEMPLATE_LINKS", dir, D.templateFile);
    }
    if (!D.icon.empty()) {
        std::error_code ec;
        if (!fs::is_regular_file(dirPath / u8path(D.icon), ec))
            return libError("LIB_ICON_NOT_FOUND", dir, D.icon).with("field", std::string("/icon"));
        p.iconPath = u8str((dirPath / u8path(D.icon)).lexically_normal());
    }
    const std::string ext = extensionOf(D.sizesFile);
    const auto sizesText = (ext == ".csv" || ext == ".json") ? readFileBytes(dirPath / u8path(D.sizesFile)) : std::nullopt;
    if (!sizesText) return libError("LIB_SIZES_NOT_FOUND", dir, D.sizesFile);
    auto sz = parseSizes(*sizesText, ext == ".json", dir, D.sizesFile);
    if (!sz) return sz.error();
    p.sizes = std::move(*sz);
    for (size_t k = 0; k < p.sizes.columns.size(); ++k) {
        const doc::Variable* v = variableNamed(p.templateDoc, p.sizes.columns[k]);
        if (!v)
            return libError("LIB_UNKNOWN_VARIABLE", dir, D.sizesFile).with("line", 1.0).with("column", double(k + 2)).with("name", p.sizes.columns[k]);
        if (p.templateDoc->tableOfVariable(v->id))
            return libError("LIB_TABLE_CONFLICT", dir, D.sizesFile).with("line", 1.0).with("column", double(k + 2)).with("name", p.sizes.columns[k]);
    }
    std::vector<int> keyCols;
    for (size_t i = 0; i < D.keyVariables.size(); ++i) {
        const int c = p.sizes.column(D.keyVariables[i]);
        if (c < 0)
            return libError("LIB_KEY_VARIABLE", dir, descFile).with("field", "/keyVariables/" + std::to_string(i)).with("name", D.keyVariables[i]);
        keyCols.push_back(c);
    }
    {
        std::set<std::vector<std::string>> seen;
        for (size_t r = 0; r < p.sizes.rows.size(); ++r) {
            std::vector<std::string> key;
            for (int c : keyCols) key.push_back(trimmed(p.sizes.rows[r].values[size_t(c)]));
            if (!seen.insert(key).second)
                return libError("LIB_DUPLICATE_KEY", dir, D.sizesFile).with("line", double(r + 2)).with("name", p.sizes.rows[r].name);
        }
    }
    std::vector<std::string> standardTexts;
    for (size_t i = 0; i < D.standards.size(); ++i) {
        const StandardRef& st = D.standards[i];
        if (st.sizes.empty()) continue;
        const std::string field = "/standards/" + std::to_string(i) + "/sizes";
        auto fail = [&](const std::string& file, const std::string& detail) {
            return libError("LIB_STANDARD_SIZES", dir, file).with("field", field).with("detail", detail);
        };
        if (i == 0 || st.designation.empty()) return fail(descFile, "designation");
        if (badPackagePath(st.sizes)) return fail(descFile, "path");
        const std::string sext = extensionOf(st.sizes);
        const auto text = (sext == ".csv" || sext == ".json") ? readFileBytes(dirPath / u8path(st.sizes)) : std::nullopt;
        if (!text) return fail(st.sizes, "notFound");
        auto own = parseSizes(*text, sext == ".json", dir, st.sizes);
        if (!own) {
            const Error& e = own.error();
            Error x = fail(st.sizes, e.code == "LIB_DUPLICATE_SIZE" ? "duplicateSize" : "text");
            for (const char* k : {"reason", "name"})
                if (const auto v = e.stringParam(k)) x.with(k, *v);
            if (const auto v = e.numberParam("line")) x.with("line", *v);
            return x;
        }
        if (own->columns != p.sizes.columns) return fail(st.sizes, "columns");
        std::set<std::vector<std::string>> seen;
        for (size_t r = 0; r < own->rows.size(); ++r) {
            const std::string copyName = standardRowName(own->rows[r].name, st.full());
            if (std::any_of(p.sizes.rows.begin(), p.sizes.rows.end(), [&](const SizeRow& m) { return m.name == copyName; }))
                return fail(st.sizes, "duplicateSize").with("line", double(r + 2)).with("name", own->rows[r].name);
            std::vector<std::string> key;
            for (int c : keyCols) key.push_back(trimmed(own->rows[r].values[size_t(c)]));
            if (!seen.insert(key).second) return fail(st.sizes, "duplicateKey").with("line", double(r + 2)).with("name", own->rows[r].name);
        }
        p.standardTables.push_back({i, std::move(*own)});
        standardTexts.push_back(*text);
    }
    {
        std::vector<std::pair<std::string, std::string>> rules{{"/designation", D.designation}};
        for (size_t i = 0; i < D.standards.size(); ++i)
            if (!D.standards[i].designation.empty()) rules.push_back({"/standards/" + std::to_string(i) + "/designation", D.standards[i].designation});
        for (const auto& [field, rule] : rules) {
            if (formatVersion < 5 && v5Rule(rule))
                return libError("LIB_DESIGNATION_VARIABLE", dir, descFile).with("field", field).with("detail", std::string("version"));
            for (const auto& n : expr::templateNames(rule))
                if (n != LIB_TITLE_PLACEHOLDER && !variableNamed(p.templateDoc, n))
                    return libError("LIB_DESIGNATION_VARIABLE", dir, descFile).with("field", field).with("name", n);
        }
    }
    if (!D.defaultSize.empty()) {
        bool found = false;
        for (const auto& r : p.sizes.rows) found = found || r.name == D.defaultSize;
        if (!found) return libError("LIB_DEFAULT_SIZE", dir, descFile).with("field", std::string("/defaultSize")).with("name", D.defaultSize);
    }
    {
        std::set<std::string> names;
        const bool hasAxis = std::any_of(D.attachments.begin(), D.attachments.end(), [](const Attachment& a) { return a.kind == "axis"; });
        auto freeVariable = [&](const std::string& n) { return n.empty() || (variableNamed(p.templateDoc, n) && p.sizes.column(n) < 0); };
        for (size_t i = 0; i < D.attachments.size(); ++i) {
            const Attachment& a = D.attachments[i];
            std::string detail;
            if (!names.insert(a.name).second) detail = "duplicate";
            else if (a.mate == "concentric" && a.kind != "axis") detail = "mate";
            else if (a.cutOnly() && formatVersion < 3) detail = "version";
            else if (a.cutOnly() && (!a.autoRule.empty() || a.matchDiameter)) detail = "mate";
            else if (!a.autoRule.empty() && (a.kind != "plane" || !hasAxis)) detail = "auto";
            else if ((a.matchDiameter || !a.diameterKey.empty()) && a.kind != "axis") detail = "axis";
            else if ((!a.diameterKey.empty() && std::find(D.keyVariables.begin(), D.keyVariables.end(), a.diameterKey) == D.keyVariables.end() &&
                      !optionDiameterKey(D, a)) ||
                     (a.matchDiameter && a.diameterKey.empty()))
                detail = "key";
            else if (optionDiameterKey(D, a) && formatVersion < 5) detail = "version";
            else if (a.v4() && formatVersion < 4) detail = "version";
            else if ((!a.diameter.empty() && a.kind != "axis") || (!a.offset.empty() && a.kind != "plane")) detail = "kind";
            else if (!a.rangeMin.empty() && (a.diameter.empty() || p.sizes.column(a.rangeMin) < 0 || p.sizes.column(a.rangeMax) < 0))
                detail = "range";
            else if (!freeVariable(a.diameter) || !freeVariable(a.offset))
                detail = "variable";
            if (!detail.empty())
                return libError("LIB_ATTACHMENT", dir, descFile).with("field", "/attachments/" + std::to_string(i)).with("name", a.name).with("detail", detail);
        }
    }
    {
        std::set<std::string> names;
        for (size_t i = 0; i < D.cuts.size(); ++i) {
            const Cut& c = D.cuts[i];
            std::string detail;
            if (!names.insert(c.name).second) detail = "duplicate";
            else if (std::none_of(D.attachments.begin(), D.attachments.end(), [&](const Attachment& a) { return a.name == c.attachment; }))
                detail = "attachment";
            else if (int(!c.revolve.empty()) + int(bool(c.box)) + int(bool(c.disc)) + int(bool(c.prism)) != 1) detail = "tool";
            else if (c.v2() && formatVersion < 2) detail = "version";
            else if (c.v3() && formatVersion < 3) detail = "version";
            else if (c.v4() && formatVersion < 4) detail = "version";
            else if (!c.through.empty() && c.through.front()) detail = "arc";
            else if (c.atPlace && (c.revolve.empty() || std::none_of(D.attachments.begin(), D.attachments.end(), [&](const Attachment& a) {
                                       return a.name == c.attachment && a.kind == "plane";
                                   })))
                detail = "atPlace";
            if (!detail.empty())
                return libError("LIB_CUT", dir, descFile).with("field", "/cuts/" + std::to_string(i)).with("name", c.name).with("detail", detail);
        }
    }
    if (!D.profile.is_null()) {
        auto fail = [&](const std::string& field, const std::string& detail, const std::string& name = {}) {
            Error e = libError("LIB_PROFILE", dir, descFile).with("field", field).with("detail", detail);
            if (!name.empty()) e.with("name", name);
            return e;
        };
        const int ei = p.templateDoc->elementIndex(p.element);
        const doc::Element* el = ei >= 0 ? &p.templateDoc->elements()[size_t(ei)] : nullptr;
        if (!el || el->kind() != "part") return fail("/profile", "element");
        const std::string sk = D.profile["sketch"];
        const sketch::SketchData* sd = nullptr;
        for (const auto& f : el->features())
            if (f->id() == sk) sd = f->sketchData();
        if (!sd) return fail("/profile/sketch", "sketch", sk);
        std::set<std::string> names;
        if (D.profile.contains("anchors"))
            for (size_t i = 0; i < D.profile["anchors"].size(); ++i) {
                const Json& a = D.profile["anchors"][i];
                const std::string name = a["name"], point = a["point"];
                const std::string field = "/profile/anchors/" + std::to_string(i);
                if (!names.insert(name).second) return fail(field, "duplicate", name);
                if (std::none_of(sd->entities.begin(), sd->entities.end(),
                                 [&](const sketch::Entity& e) { return e.id == point && e.type == sketch::EntityType::Point; }))
                    return fail(field, "point", name);
            }
        if (D.profile.contains("defaultAnchor")) {
            const std::string a = D.profile["defaultAnchor"];
            if (a.rfind("point:", 0) == 0 && !names.count(a.substr(6))) return fail("/profile/defaultAnchor", "defaultAnchor", a);
        }
    }
    {
        std::set<std::string> seen;
        for (size_t i = 0; i < D.options.size(); ++i) {
            const Option& o = D.options[i];
            const doc::Variable* var = nullptr;
            for (const auto& v : p.templateDoc->variables())
                if (v.name == o.variable) var = &v;
            std::string detail;
            if (!var) detail = "variable";
            else if (p.sizes.column(o.variable) >= 0) detail = "column";
            else if (!seen.insert(o.variable).second) detail = "duplicate";
            else if (o.values.front().value != p.templateDoc->effectiveExpr(*var)) detail = "default";
            if (!detail.empty())
                return libError("LIB_OPTION", dir, descFile).with("field", "/options/" + std::to_string(i)).with("name", o.variable).with("detail", detail);
        }
    }
    std::string bytes = "construe-library-part\n";
    bytes += *descText;
    bytes += '\0';
    bytes += *templText;
    bytes += '\0';
    bytes += *sizesText;
    for (const auto& t : standardTexts) {
        bytes += '\0';
        bytes += t;
    }
    char hex[17];
    std::snprintf(hex, sizeof(hex), "%016llx", static_cast<unsigned long long>(hash64(bytes)));
    p.fingerprint = hex;
    return p;
}

std::string writeDescription(const Description& d) { return librarySchema().writeCanonical(descriptionToJson(d)); }

std::string designationRule(const Package& p) { return p.description.designation; }

Result<std::vector<doc::InstanceOverride>> optionOverrides(const Package& p, const std::string& row,
                                                          const std::map<std::string, std::string>& chosen) {
    std::vector<doc::InstanceOverride> out;
    for (const auto& [variable, value] : chosen) {
        const Option* o = nullptr;
        for (const auto& x : p.description.options)
            if (x.variable == variable) o = &x;
        auto bad = [&] { return Error("API_INVALID_ARGUMENT").with("name", variable); };
        if (!o) return bad();
        const Option::Value* v = nullptr;
        for (const auto& x : o->values)
            if (x.value == value) v = &x;
        if (!v || !optionAvailable(p, row, *v)) return bad();
        if (v == &o->values.front()) continue;
        for (const auto& tv : p.templateDoc->variables())
            if (tv.name == variable) out.push_back({tv.id, value});
    }
    return out;
}

std::optional<DiameterOption> optionForDiameter(const Package& p, const std::string& row, const std::string& variable,
                                                double d, double tol) {
    const Option* o = nullptr;
    for (const auto& x : p.description.options)
        if (x.variable == variable) o = &x;
    std::string id;
    for (const auto& tv : p.templateDoc->variables())
        if (tv.name == variable) id = tv.id;
    if (!o || id.empty()) return std::nullopt;
    std::optional<DiameterOption> best;
    for (const auto& v : o->values) {
        if (!optionAvailable(p, row, v)) continue;
        const expr::VariableTable vars = rowVariables(p, row, {{id, v.value}});
        const expr::VariableEntry* e = vars.find(variable);
        if (!e || !e->value.ok() || e->value->dim != expr::LENGTH) continue;
        const double x = e->value->value;
        if (std::abs(x - d) <= tol * std::max(1.0, d)) return DiameterOption{.value = v.value, .label = v.label, .diameter = x, .nearest = false};
        if (!best || std::abs(x - d) < std::abs(best->diameter - d)) best = DiameterOption{.value = v.value, .label = v.label, .diameter = x, .nearest = true};
    }
    return best;
}

bool optionAvailable(const Package& p, const std::string& row, const Option::Value& v) {
    if (v.when.empty()) return true;
    const expr::VariableTable vars = rowVariables(p, row);
    auto q = expr::evaluateField(v.when, expr::DIMLESS, vars.env(), unitsOf(p.templateDoc));
    return q && q->value != 0;
}

std::string standardRowName(const std::string& row, const std::string& standard) { return row + " (" + standard + ")"; }

const Package::StandardTable* standardTable(const Package& p, const std::string& standard) {
    if (standard.empty()) return nullptr;
    for (const auto& t : p.standardTables)
        if (p.description.standards[t.standard].full() == standard) return &t;
    return nullptr;
}

const SizeRow* findRow(const Package& p, const std::string& copyRow) {
    for (const auto& x : p.sizes.rows)
        if (x.name == copyRow) return &x;
    for (const auto& t : p.standardTables) {
        const std::string full = p.description.standards[t.standard].full();
        for (const auto& x : t.sizes.rows)
            if (standardRowName(x.name, full) == copyRow) return &x;
    }
    return nullptr;
}

std::optional<std::string> copyRowOf(const Package& p, const std::string& size, const std::string& standard) {
    const Package::StandardTable* t = standardTable(p, standard);
    const auto& rows = t ? t->sizes.rows : p.sizes.rows;
    if (std::none_of(rows.begin(), rows.end(), [&](const SizeRow& r) { return r.name == size; })) return std::nullopt;
    return t ? standardRowName(size, standard) : size;
}

expr::VariableTable rowVariables(const Package& p, const std::string& row, const std::map<std::string, std::string>& formulas) {
    const SizeRow* r = findRow(p, row);
    std::vector<expr::VariableInput> in;
    for (const auto& v : p.templateDoc->variables()) {
        std::string e = p.templateDoc->effectiveExpr(v);
        const int c = p.sizes.column(v.name);
        if (r && c >= 0)
            e = r->values[size_t(c)];
        else if (const auto f = formulas.find(v.id); c < 0 && f != formulas.end())
            e = f->second;
        expr::VariableInput vi;
        vi.id = v.id, vi.name = v.name, vi.expression = e;
        vi.type = expr::parseVarType(v.type).value_or(expr::VarType::Float);
        vi.values = v.values;
        vi.textValues = v.textValues;
        vi.params = v.params;
        in.push_back(std::move(vi));
    }
    return expr::evaluateVariables(in, unitsOf(p.templateDoc));
}

namespace {

bool simplePolygon(const std::vector<std::array<double, 2>>& q) {
    const size_t n = q.size();
    if (n < 3) return false;
    double area = 0;
    for (size_t i = 0; i < n; ++i) area += q[i][0] * q[(i + 1) % n][1] - q[(i + 1) % n][0] * q[i][1];
    if (!(std::abs(area) / 2 > 1e-9)) return false;
    auto orient = [](const std::array<double, 2>& a, const std::array<double, 2>& b, const std::array<double, 2>& c) {
        const double v = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]);
        return (v > 0) - (v < 0);
    };
    for (size_t i = 0; i < n; ++i)
        for (size_t j = i + 1; j < n; ++j) {
            if (j == i + 1 || (i == 0 && j == n - 1)) continue;
            const auto &a = q[i], &b = q[(i + 1) % n], &c = q[j], &d = q[(j + 1) % n];
            const int o1 = orient(a, b, c), o2 = orient(a, b, d), o3 = orient(c, d, a), o4 = orient(c, d, b);
            if (o1 == 0 && o2 == 0 && o3 == 0 && o4 == 0) {
                bool overlap = true;
                for (int k = 0; k < 2; ++k)
                    overlap = overlap && std::max(std::min(a[k], b[k]), std::min(c[k], d[k])) <= std::min(std::max(a[k], b[k]), std::max(c[k], d[k]));
                if (overlap) return false;
            } else if (o1 * o2 <= 0 && o3 * o4 <= 0) {
                return false;
            }
        }
    return true;
}

}

Result<CutTool> cutTool(const Package& p, const Cut& c, const std::string& row, const std::map<std::string, std::string>& formulas) {
    const expr::VariableTable vars = rowVariables(p, row, formulas);
    const expr::DocumentUnits units = unitsOf(p.templateDoc);
    auto fail = [&](const std::string& detail) { return Error("API_ATTACH_CUT").with("name", c.name).with("detail", detail); };
    std::optional<Error> err;
    auto value = [&](const std::string& text) {
        auto q = expr::evaluateField(text, expr::LENGTH, vars.env(), units);
        if (!q) {
            if (!err) err = fail(q.error().code);
            return 0.0;
        }
        return q->value;
    };
    CutTool t;
    for (size_t i = 0; i < c.revolve.size(); ++i) {
        const auto& [r, z] = c.revolve[i];
        t.revolve.push_back({value(r), value(z)});
        if (!err && t.revolve.back()[0] < 0) err = fail("radius");
    }
    if (!c.through.empty()) {
        for (size_t i = 0; i < c.through.size(); ++i) {
            if (!c.through[i]) {
                t.through.push_back(std::nullopt);
                continue;
            }
            const std::array<double, 2> m{value(c.through[i]->first), value(c.through[i]->second)};
            t.through.push_back(m);
            if (err) continue;
            const auto& a = t.revolve[(i + t.revolve.size() - 1) % t.revolve.size()];
            const auto& b = t.revolve[i];
            const double cross = (m[0] - a[0]) * (b[1] - a[1]) - (m[1] - a[1]) * (b[0] - a[0]);
            const double span = std::max({std::hypot(b[0] - a[0], b[1] - a[1]), std::hypot(m[0] - a[0], m[1] - a[1]), 1e-9});
            if (m[0] < 0) err = fail("radius");
            else if (std::abs(cross) <= 1e-9 * span * span) err = fail("arc");
        }
    }
    if (c.disc) {
        CutTool::Disc d;
        for (size_t k = 0; k < 3; ++k) d.center[k] = value(c.disc->center[k]);
        d.radius = value(c.disc->radius);
        d.width = value(c.disc->width);
        d.axis = c.disc->axis == "z" ? 'z' : c.disc->axis == "y" ? 'y' : 'x';
        if (!err && !(d.radius > 0 && d.width > 0)) err = fail("disc");
        t.disc = d;
    }
    if (!c.patternCount.empty()) {
        auto n = expr::evaluateField(c.patternCount, expr::DIMLESS, vars.env(), units);
        if (!n) {
            if (!err) err = fail(n.error().code);
        } else if (!(n->value >= 1 && std::abs(n->value - std::round(n->value)) <= expr::INT_VALUE_TOL)) {
            if (!err) err = fail("count");
        } else {
            t.count = int(std::lround(n->value));
        }
        if (!c.patternAngle.empty()) {
            auto a = expr::evaluateField(c.patternAngle, expr::ANGLE, vars.env(), units);
            if (!a) {
                if (!err) err = fail(a.error().code);
            } else {
                t.angle = a->value * 180.0 / 3.14159265358979323846;
            }
        }
    }
    if (c.box) {
        std::array<std::array<double, 2>, 3> b{};
        for (size_t k = 0; k < 3; ++k) {
            b[k] = {value((*c.box)[k].first), value((*c.box)[k].second)};
            if (!err && !(b[k][0] < b[k][1])) err = fail("range");
        }
        t.box = b;
    }
    if (c.prism) {
        CutTool::Prism pz;
        for (const auto& [x, y] : c.prism->profile) pz.profile.push_back({value(x), value(y)});
        pz.z = {value(c.prism->z.first), value(c.prism->z.second)};
        if (!err && !(pz.z[0] < pz.z[1])) err = fail("range");
        if (!err && !simplePolygon(pz.profile)) err = fail("prism");
        t.prism = pz;
    }
    if (err) return *err;
    return t;
}

std::string rowDesignation(const Package& p, const std::string& row) {
    return expr::substitute(expandTitle(designationRule(p), p.description.title), rowVariables(p, row), unitsOf(p.templateDoc));
}

std::string expandTitle(const std::string& rule, const std::string& title) { return doc::expandLibraryTitle(rule, title); }

std::string rowIso(const Package& p, const std::string& row) {
    const int c = p.sizes.column(LIB_ISO_COLUMN);
    if (c < 0) return {};
    const SizeRow* r = findRow(p, row);
    return r ? trimmed(r->values[size_t(c)]) : std::string();
}

const char* familyKey(StandardFamily f) {
    switch (f) {
        case StandardFamily::Gost: return "gost";
        case StandardFamily::Iso: return "iso";
        case StandardFamily::Din: return "din";
        case StandardFamily::Ansi: return "ansi";
        case StandardFamily::Jis: return "jis";
        case StandardFamily::Gb: return "gb";
        case StandardFamily::Bs: return "bs";
        case StandardFamily::None: break;
    }
    return "none";
}

bool StandardFilter::enabled(StandardFamily f) const {
    switch (f) {
        case StandardFamily::Gost: return gost;
        case StandardFamily::Iso: return iso;
        case StandardFamily::Din: return din;
        case StandardFamily::Ansi: return ansi;
        case StandardFamily::Jis: return jis;
        case StandardFamily::Gb: return gb;
        case StandardFamily::Bs: return bs;
        case StandardFamily::None: break;
    }
    return true;
}

bool StandardFilter::all() const { return gost && iso && din && ansi && jis && gb && bs; }

bool StandardFilter::isoNames() const { return !gost; }

bool PackageFamilies::has(StandardFamily f) const { return systems.count(f) > 0; }

bool PackageFamilies::gost() const { return has(StandardFamily::Gost); }

bool PackageFamilies::iso() const { return has(StandardFamily::Iso); }

bool SystemAvailability::available() const { return status != SystemStatus::Unavailable; }

void StandardFilter::set(StandardFamily f, bool on) {
    switch (f) {
        case StandardFamily::Gost: gost = on; break;
        case StandardFamily::Iso: iso = on; break;
        case StandardFamily::Din: din = on; break;
        case StandardFamily::Ansi: ansi = on; break;
        case StandardFamily::Jis: jis = on; break;
        case StandardFamily::Gb: gb = on; break;
        case StandardFamily::Bs: bs = on; break;
        case StandardFamily::None: break;
    }
}

std::vector<SystemAvailability> systemAvailability(const Catalog& catalog, const std::set<StandardFamily>& drawingSystems) {
    std::vector<SystemAvailability> out;
    for (StandardFamily f : STANDARD_SYSTEMS) {
        SystemAvailability a;
        a.system = f;
        a.drawing = drawingSystems.count(f) > 0;
        out.push_back(a);
    }
    for (const auto& it : catalog.items) {
        if (!it.shadowedBy.empty()) continue;
        const PackageFamilies fam = packageFamilies(it.package);
        for (auto& a : out)
            if (fam.has(a.system)) ++a.parts;
    }
    int maxParts = 0;
    for (const auto& a : out) maxParts = std::max(maxParts, a.parts);
    for (auto& a : out) {
        if (a.parts >= LIB_SYSTEM_MIN_PARTS)
            a.status = 2 * a.parts >= maxParts ? SystemStatus::Full : SystemStatus::Incomplete;
        else
            a.status = a.drawing ? SystemStatus::DrawingOnly : SystemStatus::Unavailable;
    }
    return out;
}

StandardFamily standardFamily(const std::string& code) {
    const std::string c = trimmed(code);
    auto starts = [&](const char* prefix) {
        const size_t n = std::char_traits<char>::length(prefix);
        if (c.compare(0, n, prefix) != 0) return false;
        if (c.size() == n) return true;
        const unsigned char next = static_cast<unsigned char>(c[n]);
        return !std::isalpha(next) || next >= 0x80;
    };
    static const std::vector<std::pair<const char*, StandardFamily>> prefixes{
        {"ГОСТ", StandardFamily::Gost}, {"ОСТ", StandardFamily::Gost},  {"ISO", StandardFamily::Iso},  {"ИСО", StandardFamily::Iso},
        {"DIN", StandardFamily::Din},   {"ASME", StandardFamily::Ansi}, {"ANSI", StandardFamily::Ansi},
        {"ABMA", StandardFamily::Ansi}, {"AGMA", StandardFamily::Ansi}, {"SAE", StandardFamily::Ansi},
        {"JIS", StandardFamily::Jis},   {"GB", StandardFamily::Gb},     {"JB", StandardFamily::Gb},
        {"HG", StandardFamily::Gb},     {"BS", StandardFamily::Bs}};
    for (const auto& [prefix, family] : prefixes)
        if (starts(prefix)) return family;
    return StandardFamily::None;
}

PackageFamilies packageFamilies(const Package& p) {
    PackageFamilies out;
    auto add = [&](const std::vector<StandardRef>& refs, bool equivalents) {
        for (const auto& r : refs) {
            if (equivalents && !r.degree.empty() && r.degree != "IDT") continue;
            if (const StandardFamily f = standardFamily(r.code); f != StandardFamily::None) out.systems.insert(f);
        }
    };
    add(p.description.standards, false);
    add(p.description.equivalents, true);
    const int c = p.sizes.column(LIB_ISO_COLUMN);
    if (c >= 0)
        for (const auto& r : p.sizes.rows)
            if (!trimmed(r.values[size_t(c)]).empty()) out.systems.insert(StandardFamily::Iso);
    return out;
}

bool visibleUnder(const Package& p, StandardFilter f) {
    if (f.all()) return true;
    const PackageFamilies k = packageFamilies(p);
    if (k.systems.empty()) return true;
    return std::any_of(k.systems.begin(), k.systems.end(), [&](StandardFamily s) { return f.enabled(s); });
}

std::vector<StandardRef> shownStandards(const Description& d, StandardFilter f) {
    std::vector<StandardRef> out;
    for (const auto* refs : {&d.standards, &d.equivalents})
        for (const auto& r : *refs)
            if (f.enabled(standardFamily(r.code))) out.push_back(r);
    return out;
}

std::vector<size_t> shownRows(const Package& p, StandardFilter f) {
    std::vector<size_t> out;
    const int c = p.sizes.column(LIB_ISO_COLUMN);
    for (size_t i = 0; i < p.sizes.rows.size(); ++i)
        if (!f.isoNames() || c < 0 || !trimmed(p.sizes.rows[i].values[size_t(c)]).empty()) out.push_back(i);
    return out;
}

std::string shownRowName(const Package& p, size_t row, StandardFilter f) {
    if (row >= p.sizes.rows.size()) return {};
    const SizeRow& r = p.sizes.rows[row];
    const int c = p.sizes.column(LIB_ISO_COLUMN);
    if (f.isoNames() && c >= 0) {
        const std::string iso = trimmed(r.values[size_t(c)]);
        if (!iso.empty()) return iso;
    }
    return r.name;
}

std::optional<size_t> keptSize(const Package& from, const std::string& size, const Package& to, const std::vector<size_t>& rows) {
    if (rows.empty()) return std::nullopt;
    for (size_t i : rows)
        if (i < to.sizes.rows.size() && to.sizes.rows[i].name == size) return i;
    const SizeRow* old = nullptr;
    for (const auto& r : from.sizes.rows)
        if (r.name == size) old = &r;
    if (!old) return std::nullopt;
    std::vector<size_t> left;
    for (size_t i : rows)
        if (i < to.sizes.rows.size()) left.push_back(i);
    bool any = false;
    for (const auto& key : from.description.keyVariables) {
        const int fc = from.sizes.column(key), tc = to.sizes.column(key);
        if (fc < 0 || tc < 0) continue;
        const auto want = parseDoublePrefix(trimmed(old->values[size_t(fc)]));
        if (!want) continue;
        std::vector<size_t> best;
        double bestDist = 0;
        for (size_t i : left) {
            const auto v = parseDoublePrefix(trimmed(to.sizes.rows[i].values[size_t(tc)]));
            if (!v) continue;
            const double dist = std::abs(*v - *want);
            if (best.empty() || dist < bestDist - 1e-9) {
                best = {i};
                bestDist = dist;
            } else if (std::abs(dist - bestDist) <= 1e-9) {
                best.push_back(i);
            }
        }
        if (best.empty()) continue;
        left = std::move(best);
        any = true;
    }
    if (!any) return std::nullopt;
    return left.front();
}

std::optional<std::string> sizeForDiameter(const Package& p, const Attachment& a, const std::string& row, double d) {
    if (a.rangeMin.empty()) return row;
    const int lo = p.sizes.column(a.rangeMin), hi = p.sizes.column(a.rangeMax);
    if (lo < 0 || hi < 0) return row;
    const double tol = doc::LIBRARY_DIAMETER_TOL * std::max(1.0, d);
    auto holds = [&](const SizeRow& r) {
        const auto a0 = parseDoublePrefix(trimmed(r.values[size_t(lo)])), a1 = parseDoublePrefix(trimmed(r.values[size_t(hi)]));
        return a0 && a1 && d >= *a0 - tol && d <= *a1 + tol;
    };
    if (const SizeRow* cur = findRow(p, row); cur && holds(*cur)) return row;
    std::vector<size_t> fit;
    for (size_t i = 0; i < p.sizes.rows.size(); ++i)
        if (holds(p.sizes.rows[i])) fit.push_back(i);
    if (fit.empty()) return std::nullopt;
    const auto k = keptSize(p, row, p, fit);
    return p.sizes.rows[k ? *k : fit.front()].name;
}

doc::LibraryPart embed(const Package& p) {
    doc::Document d = p.templateDoc;
    d.savedBy().reset();
    d.activeElement().clear();
    doc::VariantTable t;
    t.id = doc::allocate(d, doc::IdKind::Table);
    t.name = LIB_SIZES_TABLE_NAME;
    for (const auto& c : p.sizes.columns) t.columns.push_back(variableNamed(d, c)->id);
    for (const auto& r : p.sizes.rows) t.variants.push_back({r.name, r.values});
    std::map<std::string, std::vector<std::string>> standardRows;
    for (const auto& st : p.standardTables) {
        const std::string full = p.description.standards[st.standard].full();
        for (const auto& r : st.sizes.rows) {
            t.variants.push_back({standardRowName(r.name, full), r.values});
            standardRows[full].push_back(t.variants.back().name);
        }
    }
    t.active = p.description.defaultSize.empty() ? p.sizes.rows.front().name : p.description.defaultSize;
    d.variantTables().push_back(t);
    doc::LibraryPart lp;
    lp.package = p.description.id;
    lp.fingerprint = p.fingerprint;
    lp.id = lp.package + "@" + lp.fingerprint;
    lp.title = p.description.title;
    lp.standard = p.description.standards.front().full();
    lp.designation = designationRule(p);
    lp.kit = p.description.kit;
    lp.version = p.description.version;
    lp.kind = p.description.kind;
    for (size_t i = 1; i < p.description.standards.size(); ++i)
        if (const auto& s = p.description.standards[i]; !s.designation.empty())
            lp.designations.push_back({s.full(), s.designation, standardRows[s.full()]});
    lp.sizesTable = t.id;
    lp.profile = p.description.profile;
    for (const auto& a : p.description.attachments)
        if (!a.diameter.empty() && !a.rangeMin.empty() && lp.placeDiameter.variable.empty()) lp.placeDiameter = {a.diameter, a.rangeMin, a.rangeMax};
    lp.document = std::make_shared<const doc::Document>(std::move(d));
    return lp;
}

std::vector<std::string> keyValues(const Package& p, size_t k, const std::vector<std::string>& chosen) {
    std::vector<std::string> out;
    const auto& keys = p.description.keyVariables;
    if (k >= keys.size()) return out;
    for (const auto& r : p.sizes.rows) {
        bool match = true;
        for (size_t i = 0; i < k && i < chosen.size(); ++i)
            match = match && trimmed(r.values[size_t(p.sizes.column(keys[i]))]) == chosen[i];
        if (!match) continue;
        const std::string v = trimmed(r.values[size_t(p.sizes.column(keys[k]))]);
        if (std::find(out.begin(), out.end(), v) == out.end()) out.push_back(v);
    }
    return out;
}

std::optional<std::string> rowOfKeys(const Package& p, const std::vector<std::string>& values) {
    const auto& keys = p.description.keyVariables;
    if (values.size() != keys.size()) return std::nullopt;
    for (const auto& r : p.sizes.rows) {
        bool match = true;
        for (size_t i = 0; i < keys.size(); ++i) match = match && trimmed(r.values[size_t(p.sizes.column(keys[i]))]) == values[i];
        if (match) return r.name;
    }
    return std::nullopt;
}

doc::Document templateForSave(const doc::Document& d, const std::string& element, const std::vector<std::string>& sizeColumns) {
    doc::Document t = d;
    t.savedBy().reset();
    t.activeElement().clear();
    std::set<std::string> keep = {element}, copies;
    const doc::Element* root = nullptr;
    for (const auto& e : d.elements())
        if (e.id() == element) root = &e;
    if (root && root->kind() == "assembly") {
        std::vector<const doc::Element*> todo = {root};
        while (!todo.empty()) {
            const doc::Element* e = todo.back();
            todo.pop_back();
            for (const auto& in : e->instances()) {
                if (doc::isLibraryRef(in.refFile())) {
                    copies.insert(doc::libraryRefId(in.refFile()));
                    continue;
                }
                if (!in.refFile().empty() || !keep.insert(in.refElement()).second) continue;
                for (const auto& x : d.elements())
                    if (x.id() == in.refElement()) todo.push_back(&x);
            }
        }
    }
    std::erase_if(t.libraryParts(), [&](const doc::LibraryPart& lp) { return !copies.count(lp.id); });
    std::erase_if(t.elements(), [&](const doc::Element& e) { return !keep.count(e.id()); });
    std::set<std::string> ids;
    for (const auto& n : sizeColumns)
        if (const doc::Variable* v = variableNamed(t, n)) ids.insert(v->id);
    for (auto& vt : t.variantTables())
        for (size_t k = vt.columns.size(); k-- > 0;)
            if (ids.count(vt.columns[k])) {
                vt.columns.erase(vt.columns.begin() + std::ptrdiff_t(k));
                for (auto& r : vt.variants) r.values.erase(r.values.begin() + std::ptrdiff_t(k));
            }
    std::erase_if(t.variantTables(), [](const doc::VariantTable& vt) { return vt.columns.empty(); });
    return t;
}

Result<std::string> savePackage(const std::string& parent, const std::string& folder, const Description& def,
                                const doc::Document& templateDoc, const std::string& sizesCsv) {
    if (badPackageName(folder)) return Error("API_INVALID_ARGUMENT").with("name", std::string("folder"));
    const fs::path dir = u8path(parent) / u8path(folder);
    if (auto tooLong = pathTooLong(u8str(dir / u8path(LIB_DESCRIPTION_FILE)))) return *tooLong;
    if (auto made = createPackageFolder(dir); !made) return made.error();
    std::error_code ec;
    Description d = def;
    d.templateFile = LIB_TEMPLATE_DEFAULT;
    d.sizesFile = LIB_SIZES_DEFAULT;
    d.icon.clear();
    auto write = [&](const std::string& name, const std::string& bytes) {
        std::ofstream f(dir / u8path(name), std::ios::binary | std::ios::trunc);
        f << bytes;
        return bool(f);
    };
    if (!write(LIB_DESCRIPTION_FILE, writeDescription(d)) || !write(LIB_TEMPLATE_DEFAULT, doc::serialize(templateDoc)) ||
        !write(LIB_SIZES_DEFAULT, sizesCsv)) {
        fs::remove_all(dir, ec);
        return Error("IO_WRITE").with("path", u8str(dir));
    }
    auto p = loadPackage(u8str(dir));
    if (!p) {
        fs::remove_all(dir, ec);
        return p.error();
    }
    return p->dir;
}

int libFormatVersion() { return LIB_FORMAT_VERSION; }

}
