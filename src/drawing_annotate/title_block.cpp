// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_annotate/title_block.h"
#include "drawing_annotate/designation.h"
#include "drawing_views/primitive_builders.h"

#include "base_util/number_format.h"

#include "drawing_views/render.h"
#include "drawing_views/standard.h"
#include "regen/assembly_model.h"
#include "regen/sheet_part.h"
#include "base_geom/constants.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_mass.h"
#include "doc/model.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <ctime>
#include <optional>
#include <span>
#include <string_view>

namespace construe::drawing {

namespace {

constexpr double FIELD_LEFT = 20, FIELD = 5;
constexpr double BLOCK_W = 185;
constexpr double LABEL_H = 2.5;
constexpr double CHANGE_ROW_H = 5;
constexpr double ZONE_BAND_MM = 5;
constexpr double ZONE_TEXT_MM = 3.5;
constexpr double CHANGE_ZONE_W = 10;

struct LineRow {
    double u0, v0, u1, v1;
    Weight w;
};
constexpr Weight K = Weight::Thick, T = Weight::Thin;

constexpr LineRow FORM1_LINES[] = {
    {0, 0, 0, 55, K},      {0, 55, 185, 55, K},   {7, 30, 7, 55, K},     {17, 0, 17, 55, K},    {40, 0, 40, 55, K},
    {55, 0, 55, 55, K},    {65, 0, 65, 55, K},    {0, 30, 65, 30, K},    {0, 35, 65, 35, K},    {0, 40, 65, 40, T},
    {0, 45, 65, 45, T},    {0, 50, 65, 50, T},    {0, 5, 65, 5, T},      {0, 10, 65, 10, T},    {0, 15, 65, 15, T},
    {0, 20, 65, 20, T},    {0, 25, 65, 25, T},    {65, 40, 185, 40, K},  {65, 15, 185, 15, K},  {135, 0, 135, 40, K},
    {135, 35, 185, 35, K}, {135, 20, 185, 20, K}, {150, 20, 150, 40, K}, {167, 20, 167, 40, K}, {140, 20, 140, 35, K},
    {145, 20, 145, 35, K}, {155, 15, 155, 20, K},
};
constexpr LineRow FORM2A_LINES[] = {
    {0, 0, 0, 15, K},   {0, 15, 185, 15, K}, {7, 0, 7, 15, K},   {17, 0, 17, 15, K},   {40, 0, 40, 15, K}, {55, 0, 55, 15, K},
    {65, 0, 65, 15, K}, {0, 5, 65, 5, K},    {0, 10, 65, 10, T}, {175, 0, 175, 15, K}, {175, 10, 185, 10, K},
};

struct TextRow {
    const char* label;
    const char* key;
    double u, v, h;
    const char* align;
    double fit;
};
constexpr const char* CM = "center middle";
constexpr const char* LM = "left middle";
constexpr const char* RM = "right middle";

constexpr TextRow FORM1_TEXTS[] = {
    {"Изм.", nullptr, 3.5, 32.5, LABEL_H, CM, 0},
    {"Лист", nullptr, 12, 32.5, LABEL_H, CM, 0},
    {"№ докум.", nullptr, 28.5, 32.5, LABEL_H, CM, 0},
    {"Подп.", nullptr, 47.5, 32.5, LABEL_H, CM, 0},
    {"Дата", nullptr, 60, 32.5, LABEL_H, CM, 0},
    {"Разраб.", nullptr, 1, 27.5, LABEL_H, LM, 0},
    {"Пров.", nullptr, 1, 22.5, LABEL_H, LM, 0},
    {"Т. контр.", nullptr, 1, 17.5, LABEL_H, LM, 0},
    {nullptr, "extraRole", 1, 12.5, LABEL_H, LM, 15},
    {"Н. контр.", nullptr, 1, 7.5, LABEL_H, LM, 0},
    {"Утв.", nullptr, 1, 2.5, LABEL_H, LM, 0},
    {nullptr, "developer", 18, 27.5, 3.5, LM, 21},
    {nullptr, "checker", 18, 22.5, 3.5, LM, 21},
    {nullptr, "techControl", 18, 17.5, 3.5, LM, 21},
    {nullptr, "extraName", 18, 12.5, 3.5, LM, 21},
    {nullptr, "normControl", 18, 7.5, 3.5, LM, 21},
    {nullptr, "approver", 18, 2.5, 3.5, LM, 21},
    {nullptr, "developerDate", 60, 27.5, LABEL_H, CM, 9},
    {nullptr, "checkerDate", 60, 22.5, LABEL_H, CM, 9},
    {nullptr, "techControlDate", 60, 17.5, LABEL_H, CM, 9},
    {nullptr, "extraDate", 60, 12.5, LABEL_H, CM, 9},
    {nullptr, "normControlDate", 60, 7.5, LABEL_H, CM, 9},
    {nullptr, "approverDate", 60, 2.5, LABEL_H, CM, 9},
    {"Лит.", nullptr, 142.5, 37.5, LABEL_H, CM, 0},
    {"Масса", nullptr, 158.5, 37.5, LABEL_H, CM, 0},
    {"Масштаб", nullptr, 176, 37.5, LABEL_H, CM, 0},
    {nullptr, "letter1", 137.5, 27.5, 3.5, CM, 4},
    {nullptr, "letter2", 142.5, 27.5, 3.5, CM, 4},
    {nullptr, "letter3", 147.5, 27.5, 3.5, CM, 4},
    {nullptr, "mass", 158.5, 27.5, 5, CM, 15},
    {nullptr, "scale", 176, 27.5, 5, CM, 16},
    {"Лист", nullptr, 136, 17.5, LABEL_H, LM, 0},
    {nullptr, "sheet", 154, 17.5, 3.5, RM, 8},
    {"Листов", nullptr, 156, 17.5, LABEL_H, LM, 0},
    {nullptr, "sheets", 184, 17.5, 3.5, RM, 12},
    {nullptr, "designation", 125, 47.5, 7, CM, 118},
    {nullptr, "name", 100, 27.5, 7, CM, 68},
    {nullptr, "material", 100, 7.5, 5, CM, 68},
    {nullptr, "organization", 160, 7.5, 5, CM, 48},
};
constexpr LineRow FORM2_LINES[] = {
    {0, 0, 0, 40, K},      {0, 40, 185, 40, K},   {7, 25, 7, 40, K},     {17, 0, 17, 40, K},    {40, 0, 40, 40, K},
    {55, 0, 55, 40, K},    {65, 0, 65, 40, K},    {0, 25, 65, 25, K},    {0, 30, 65, 30, K},    {0, 35, 65, 35, T},
    {0, 5, 65, 5, T},      {0, 10, 65, 10, T},    {0, 15, 65, 15, T},    {0, 20, 65, 20, T},    {65, 25, 185, 25, K},
    {135, 0, 135, 25, K},  {135, 20, 185, 20, K}, {135, 15, 185, 15, K}, {150, 15, 150, 25, K}, {165, 15, 165, 25, K},
    {140, 15, 140, 20, K}, {145, 15, 145, 20, K},
};
constexpr TextRow FORM2_TEXTS[] = {
    {"Изм.", nullptr, 3.5, 27.5, LABEL_H, CM, 0},
    {"Лист", nullptr, 12, 27.5, LABEL_H, CM, 0},
    {"№ докум.", nullptr, 28.5, 27.5, LABEL_H, CM, 0},
    {"Подп.", nullptr, 47.5, 27.5, LABEL_H, CM, 0},
    {"Дата", nullptr, 60, 27.5, LABEL_H, CM, 0},
    {"Разраб.", nullptr, 1, 22.5, LABEL_H, LM, 0},
    {"Пров.", nullptr, 1, 17.5, LABEL_H, LM, 0},
    {nullptr, "extraRole", 1, 12.5, LABEL_H, LM, 15},
    {"Н. контр.", nullptr, 1, 7.5, LABEL_H, LM, 0},
    {"Утв.", nullptr, 1, 2.5, LABEL_H, LM, 0},
    {nullptr, "developer", 18, 22.5, 3.5, LM, 21},
    {nullptr, "checker", 18, 17.5, 3.5, LM, 21},
    {nullptr, "extraName", 18, 12.5, 3.5, LM, 21},
    {nullptr, "normControl", 18, 7.5, 3.5, LM, 21},
    {nullptr, "approver", 18, 2.5, 3.5, LM, 21},
    {nullptr, "developerDate", 60, 22.5, LABEL_H, CM, 9},
    {nullptr, "checkerDate", 60, 17.5, LABEL_H, CM, 9},
    {nullptr, "extraDate", 60, 12.5, LABEL_H, CM, 9},
    {nullptr, "normControlDate", 60, 7.5, LABEL_H, CM, 9},
    {nullptr, "approverDate", 60, 2.5, LABEL_H, CM, 9},
    {"Лит.", nullptr, 142.5, 22.5, LABEL_H, CM, 0},
    {"Лист", nullptr, 157.5, 22.5, LABEL_H, CM, 0},
    {"Листов", nullptr, 175, 22.5, LABEL_H, CM, 0},
    {nullptr, "letter1", 137.5, 17.5, 3.5, CM, 4},
    {nullptr, "letter2", 142.5, 17.5, 3.5, CM, 4},
    {nullptr, "letter3", 147.5, 17.5, 3.5, CM, 4},
    {nullptr, "sheet", 157.5, 17.5, 3.5, CM, 13},
    {nullptr, "sheets", 175, 17.5, 3.5, CM, 18},
    {nullptr, "designation", 125, 32.5, 7, CM, 118},
    {nullptr, "name", 100, 12.5, 7, CM, 68},
    {nullptr, "organization", 160, 7.5, 5, CM, 48},
};
constexpr TextRow FORM2A_TEXTS[] = {
    {"Изм.", nullptr, 3.5, 2.5, LABEL_H, CM, 0},
    {"Лист", nullptr, 12, 2.5, LABEL_H, CM, 0},
    {"№ докум.", nullptr, 28.5, 2.5, LABEL_H, CM, 0},
    {"Подп.", nullptr, 47.5, 2.5, LABEL_H, CM, 0},
    {"Дата", nullptr, 60, 2.5, LABEL_H, CM, 0},
    {nullptr, "designation", 120, 7.5, 7, CM, 108},
    {"Лист", nullptr, 180, 12.5, LABEL_H, CM, 0},
    {nullptr, "sheet", 180, 5, 5, CM, 8},
};

struct StripRow {
    const char* label;
    const char* key;
    double y0, y1;
};

struct KeyRow {
    const char* key;
    bool inherit;
};
constexpr KeyRow KEYS[] = {
    {"designation", true},       {"name", true},           {"material", true},           {"letter1", true},
    {"letter2", true},           {"letter3", true},        {"mass", true},               {"scale", true},
    {"sheet", false},            {"sheets", true},         {"organization", true},       {"developer", true},
    {"checker", true},           {"techControl", true},    {"extraName", true},          {"normControl", true},
    {"approver", true},          {"extraRole", true},      {"developerDate", true},      {"checkerDate", true},
    {"techControlDate", true},   {"extraDate", true},      {"normControlDate", true},    {"approverDate", true},
    {"inventoryOriginal", true}, {"replacedInventory", true}, {"duplicateInventory", true}, {"firstUse", true},
    {"referenceNumber", true},
    {"customerSign", true},      {"letterDecision", true}, {"customerDecision", true}, {"customerIndex", true},
    {"patents", true},           {"version", true},
    {"format", false},
    {"department", true},        {"technicalReference", true}, {"documentType", true}, {"documentStatus", true},
    {"revision", true},          {"issueDate", true},      {"language", true},
    {"dimensionUnits", true},    {"tolerances", true},     {"finish", true},             {"contract", true},
    {"engineer", true},          {"engineerDate", true},   {"size", false},              {"cageCode", true},
    {"nextAssy", true},          {"usedOn", true},
    {"process", true},           {"processDate", true},    {"letter4", true},
};

void addLine(SheetGraphics& g, const Point2& a, const Point2& b, Weight w) {
    g.primitives.push_back(makeLine(a, b, LineType::Solid, w, "titleBlock"));
}

void addText(SheetGraphics& g, const Point2& pos, const std::string& text, double h, const char* align, double angle, double fit) {
    addFittedText(g, pos, text, h, align, angle, fit, "titleBlock");
}

}

std::optional<std::pair<std::string, std::string>> twoLineName(const std::string& name, double h, double fit) {
    const auto w = textWidth(name, h);
    if (!w || !(*w > fit)) return std::nullopt;
    std::optional<std::pair<std::string, std::string>> best;
    double bestW = 0;
    for (size_t at = name.find(' '); at != std::string::npos; at = name.find(' ', at + 1)) {
        std::string a = name.substr(0, at), b = name.substr(at + 1);
        while (!a.empty() && a.back() == ' ') a.pop_back();
        while (!b.empty() && b.front() == ' ') b.erase(b.begin());
        if (a.empty() || b.empty()) continue;
        const auto wa = textWidth(a, NAME_TWO_LINE_H), wb = textWidth(b, NAME_TWO_LINE_H);
        if (!wa || !wb) continue;
        const double wide = std::max(*wa, *wb);
        if (!best || wide < bestW - 1e-9) best = std::make_pair(std::move(a), std::move(b)), bestW = wide;
    }
    return best;
}

namespace {

std::optional<double> densityOf(const doc::Element& e) {
    if (!e.material() || !e.material()->contains("density")) return std::nullopt;
    const auto& dj = (*e.material())["density"];
    if (!dj.is_number()) return std::nullopt;
    return dj.get<double>();
}

std::string assemblyMassOf(const doc::Document& d, const doc::Element& m, const ModelProvider& models, const std::string& file) {
    const regen::AssemblyPtr a = models.modelAssembly(file, m.id());
    if (!a) return {};
    auto spots = [](const doc::Element& el) {
        return std::any_of(el.welds().begin(), el.welds().end(), [](const auto& w) { return w.contains("points") || w.contains("facePoints"); });
    };
    bool welds = !m.welds().empty();
    if (spots(m)) return {};
    double kg = 0;
    bool any = false;
    for (const auto& e : a->instances) {
        if (e.suppressed) continue;
        if (e.error || !e.file.empty()) return {};
        const int ei = d.elementIndex(e.element);
        if (ei < 0) return {};
        const doc::Element& el = d.elements()[size_t(ei)];
        if (e.kind == "assembly") {
            if (spots(el)) return {};
            welds = welds || !el.welds().empty();
            continue;
        }
        if (!e.state) return {};
        const auto rho = densityOf(el);
        if (!rho) return {};
        double v = 0;
        for (const auto& b : e.state->bodies) v += mass(models.kernel()).volume(b.shape);
        kg += *rho * v * 1e-9;
        any = true;
    }
    if (welds) {
        auto bodies = models.modelBodies(file, m.id());
        if (!bodies) return {};
        const auto keys = models.modelPartKeys(file, m.id());
        const auto hosts = models.modelWeldHosts(file, m.id());
        for (size_t i = 0; i < bodies->size() && i < keys.size(); ++i) {
            if (keys[i].rfind("weld:", 0) != 0) continue;
            const std::string host = i < hosts.size() ? hosts[i] : std::string();
            const size_t hash = host.find('#');
            if (hash == std::string::npos || hash != 0) return {};
            const int hi = d.elementIndex(host.substr(1));
            if (hi < 0) return {};
            const auto rho = densityOf(d.elements()[size_t(hi)]);
            if (!rho) return {};
            kg += *rho * mass(models.kernel()).volume((*bodies)[i].shape) * 1e-9;
        }
    }
    if (!any || !(kg > 0)) return {};
    return formatMass(kg);
}

std::string massOf(const doc::Document& d, const doc::Element& m, const ModelProvider& models, const std::string& file) {
    if (m.kind() == "assembly") return assemblyMassOf(d, m, models, file);
    if ((m.kind() != "part" && m.kind() != "body") || !m.material() || !m.material()->contains("density")) return {};
    const auto& dj = (*m.material())["density"];
    if (!dj.is_number()) return {};
    auto st = models.model(file, m.id());
    if (!st || !*st) return {};
    double v = 0;
    for (const auto& b : (*st)->bodies) v += mass(models.kernel()).volume(b.shape);
    if (!(v > 0)) return {};
    return formatMass(dj.get<double>() * v * 1e-9);
}

}

const std::vector<std::string>& titleBlockKeys() {
    static const std::vector<std::string> keys = [] {
        std::vector<std::string> v;
        for (const auto& k : KEYS) v.emplace_back(k.key);
        return v;
    }();
    return keys;
}

const std::vector<std::string>& contract::titleBlockShownKeys(DrawingKind kind) {
    static const std::vector<std::string> gost = [] {
        std::vector<std::string> v;
        for (const auto& k : KEYS) {
            v.emplace_back(k.key);
            if (std::string(k.key) == "format") break;
        }
        return v;
    }();
    static const std::vector<std::string> iso = {"department", "technicalReference", "documentType", "documentStatus", "organization",
                                                 "developer", "approver", "name", "designation", "revision", "scale", "material",
                                                 "mass", "issueDate", "language", "sheet"};
    static const std::vector<std::string> ansi = {"dimensionUnits", "tolerances", "material", "finish", "contract", "developer",
                                                  "developerDate", "checker", "checkerDate", "engineer", "engineerDate", "approver",
                                                  "approverDate", "organization", "name", "size", "cageCode", "designation",
                                                  "revision", "scale", "mass", "sheet", "nextAssy", "usedOn"};
    static const std::vector<std::string> gb = {"developer", "developerDate", "normControl", "normControlDate", "checker",
                                                "checkerDate", "process", "processDate", "approver", "approverDate", "material",
                                                "letter1", "letter2", "letter3", "letter4", "mass", "scale", "organization", "name",
                                                "designation", "sheet", "sheets"};
    switch (kind) {
        case DrawingKind::Iso: return iso;
        case DrawingKind::Ansi: return ansi;
        case DrawingKind::Gb: return gb;
        case DrawingKind::Gost: break;
    }
    return gost;
}

std::string formatMass(double kg) {
    if (!(kg > 0) || !std::isfinite(kg)) return {};
    const int d = std::clamp(2 - int(std::floor(std::log10(kg))), 0, 6);
    const std::string s = fixedTrimmed(kg, d);
    return s == "0" ? std::string() : localizeNumber(s);
}

std::map<std::string, std::string> contract::titleBlockDefaults(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet,
                                                      const ModelProvider& models) {
    const ScopedDecimalSeparator separatorScope(drawingDecimalSeparator(drawing));
    std::map<std::string, std::string> out;
    for (const auto& k : KEYS) out[k.key] = {};
    int index = 0;
    for (size_t i = 0; i < drawing.sheets().size(); ++i)
        if (drawing.sheets()[i].id() == sheet.id()) index = int(i);
    const size_t count = drawing.sheets().size();
    const DrawingModelRef mr = drawingModelRef(drawing);
    const doc::Document* md = mr.file.empty() ? &d : models.linkedDocument(mr.file);
    const int mi = md && !mr.element.empty() ? md->elementIndex(mr.element) : -1;
    const doc::Element* m = mi < 0 ? nullptr : &md->elements()[size_t(mi)];
    const bool sb = m && m->isAssembly() && drawingKind(drawing) == DrawingKind::Gost;
    if (auto des = documentDesignation(d, drawing, m, sb ? " СБ" : "", md)) out["designation"] = *des;
    if (m) {
        out["name"] = m->name();
        if (m->material() && m->material()->contains("name") && (*m->material())["name"].is_string())
            out["material"] = (*m->material())["name"].get<std::string>();
        if (m->sheetStock() && m->kind() == "part")
            if (auto st = models.model(mr.file, m->id()); st && *st && regen::sheetThicknessOf(**st))
                if (const std::string des = regen::sheetStockDesignation(*m->sheetStock(), *regen::sheetThicknessOf(**st),
                                                                         m->material() ? *m->material() : Json());
                    !des.empty())
                    out["material"] = des;
        out["mass"] = massOf(*md, *m, models, mr.file);
    }
    out["scale"] = scaleText(sheet.scale());
    out["sheet"] = count > 1 ? std::to_string(index + 1) : std::string();
    const DrawingKind kind = drawingKind(drawing);
    if (kind == DrawingKind::Iso) out["sheet"] = std::to_string(index + 1) + "/" + std::to_string(count);
    if (kind == DrawingKind::Ansi) out["sheet"] = std::to_string(index + 1) + " OF " + std::to_string(count);
    if (kind == DrawingKind::Gb) out["sheet"] = std::to_string(index + 1);
    out["sheets"] = std::to_string(count);
    out["dimensionUnits"] = d.lengthUnit() == "in" ? "DIMENSIONS ARE IN INCHES" : "DIMENSIONS ARE IN MILLIMETERS";
    out["size"] = sheet.format().rfind("ANSI-", 0) == 0 ? sheet.format().substr(5) : replaceAll(sheet.format(), "x", "\xC3\x97");
    out["format"] = formatLabel(sheet.format());
    if (index > 0) {
        const auto& first = drawing.sheets().front().titleBlock();
        for (const auto& k : KEYS)
            if (k.inherit)
                if (const auto it = first.find(k.key); it != first.end()) out[k.key] = it->second;
    }
    return out;
}

CalendarDate today() {
    const std::time_t t = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    return {tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday};
}

namespace {
constexpr const char* DATE_TEMPLATE_OPEN = "{now:";
std::string twoDigits(int v) {
    v = ((v % 100) + 100) % 100;
    return std::string(1, char('0' + v / 10)) + char('0' + v % 10);
}
}

bool hasDateTemplate(const std::string& value) {
    const size_t at = value.find(DATE_TEMPLATE_OPEN);
    return at != std::string::npos && value.find('}', at) != std::string::npos;
}

std::string expandDateTemplates(const std::string& value, const CalendarDate& date) {
    std::string out;
    size_t i = 0;
    const size_t open = std::string(DATE_TEMPLATE_OPEN).size();
    while (i < value.size()) {
        const size_t at = value.find(DATE_TEMPLATE_OPEN, i);
        const size_t close = at == std::string::npos ? std::string::npos : value.find('}', at + open);
        if (close == std::string::npos) {
            out += value.substr(i);
            break;
        }
        out += value.substr(i, at - i);
        for (size_t k = at + open; k < close; ++k) {
            const char c = value[k];
            if (c == 'd') out += twoDigits(date.day);
            else if (c == 'm') out += twoDigits(date.month);
            else if (c == 'Y') out += std::to_string(date.year);
            else if (c == 'y') out += twoDigits(date.year);
            else out += c;
        }
        i = close + 1;
    }
    return out;
}

std::map<std::string, std::string> titleBlockValues(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet,
                                                    const ModelProvider& models) {
    auto values = titleBlockDefaults(d, drawing, sheet, models);
    for (const auto& [k, v] : sheet.titleBlock())
        if (values.count(k)) values[k] = v;
    return values;
}

namespace {
constexpr std::pair<const char*, const char*> FIELD_NAMES[] = {
    {"обозначение", "designation"}, {"наименование", "name"}, {"материал", "material"},
    {"масса", "mass"},              {"масштаб", "scale"},     {"лист", "sheet"},
    {"листов", "sheets"},           {"формат", "format"},     {"организация", "organization"},
};
size_t utf8CodePoints(std::string_view s) {
    size_t n = 0;
    for (unsigned char c : s) n += (c & 0xC0) != 0x80;
    return n;
}
}

CellText expandCellTemplates(const std::string& text, const std::vector<font::StyleSpan>& styles,
                             const std::map<std::string, std::string>* fields, const CalendarDate& date) {
    struct Replaced {
        int from, to, value;
    };
    std::vector<Replaced> done;
    CellText out;
    size_t i = 0;
    int cp = 0;
    while (i < text.size()) {
        const size_t open = text.find('{', i);
        const size_t close = open == std::string::npos ? std::string::npos : text.find('}', open + 1);
        if (close == std::string::npos) {
            out.text += text.substr(i);
            break;
        }
        out.text += text.substr(i, open - i);
        cp += int(utf8CodePoints(std::string_view(text).substr(i, open - i)));
        const std::string inner = text.substr(open + 1, close - open - 1);
        const std::string whole = text.substr(open, close - open + 1);
        std::optional<std::string> value;
        if (inner.rfind("now:", 0) == 0) {
            value = expandDateTemplates(whole, date);
        } else if (fields) {
            std::string key = inner;
            for (const auto& [ru, k] : FIELD_NAMES)
                if (inner == ru) key = k;
            if (const auto it = fields->find(key); it != fields->end())
                value = hasDateTemplate(it->second) ? expandDateTemplates(it->second, date) : it->second;
        }
        const int len = int(utf8CodePoints(whole));
        if (value) {
            out.text += *value;
            done.push_back({cp, cp + len, int(utf8CodePoints(*value))});
        } else {
            out.text += whole;
        }
        cp += len;
        i = close + 1;
    }
    auto move = [&](int p) {
        int shift = 0;
        for (const auto& r : done) {
            if (p <= r.from) break;
            if (p < r.to) return r.from + shift + r.value;
            shift += r.value - (r.to - r.from);
        }
        return p + shift;
    };
    for (const auto& s : styles) {
        font::StyleSpan m = s;
        m.from = move(s.from), m.to = move(s.to);
        if (m.to > m.from) out.styles.push_back(m);
    }
    return out;
}

std::string formatLabel(const std::string& format) {
    if (format.rfind("ANSI-", 0) == 0) return format;
    return replaceAll(replaceAll(format, "A", "\xD0\x90"), "x", "\xC3\x97");
}

void appendFrame(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet, const ModelProvider& models,
                 SheetGraphics& g) {
    const auto size = sheetSize(drawing, sheet);
    if (!size) return;
    const bool first = drawing.sheets().empty() || drawing.sheets().front().id() == sheet.id();
    auto values = titleBlockValues(d, drawing, sheet, models);
    switch (drawingKind(drawing)) {
        case DrawingKind::Iso:
            appendIsoTitleFrame(size->width, size->height, projectionMethod(drawing), values, g, first, true,
                                first ? drawing.changes() : std::vector<doc::DocumentChange>{});
            if (drawing.zones()) appendIsoZones(size->width, size->height, sheet.format() == "A4", g);
            return;
        case DrawingKind::Ansi: {
            const FrameMargins fm = frameMargins(drawing, sheet, size->width, size->height);
            appendAnsiTitleFrame(size->width, size->height, fm, projectionMethod(drawing), values, g, first, drawing.changes());
            if (drawing.zones()) appendAnsiZones(size->width, size->height, fm, sheet.format(), g);
            return;
        }
        case DrawingKind::Gb:
            appendGbTitleFrame(size->width, size->height, frameMargins(drawing, sheet, size->width, size->height), projectionMethod(drawing),
                               values, g, drawing.changes());
            return;
        case DrawingKind::Gost: break;
    }
    appendTitleFrame(size->width, size->height, first ? TitleForm::Form1 : TitleForm::Form2a, values, true, g, drawing.changes());
    appendZones(drawing, sheet, g);
}

namespace {

struct ZoneGrid {
    double sx = 0, sy = 0;
    int n = 0, m = 0;
};
ZoneGrid zoneGrid(double W, double H) {
    ZoneGrid z;
    const bool landscape = W > H;
    z.sx = landscape ? 297 : 210;
    z.sy = landscape ? 210 : 297;
    z.n = int(std::ceil((W - 25) / z.sx - 1e-9));
    z.m = int(std::ceil((H - 10) / z.sy - 1e-9));
    return z;
}

}

void appendZones(const doc::Element& drawing, const doc::Sheet& sheet, SheetGraphics& g) {
    if (!drawing.zones() || drawingKind(drawing) != DrawingKind::Gost || sheet.format() == "A4") return;
    const auto size = sheetSize(drawing, sheet);
    if (!size) return;
    int p = 0;
    for (const auto& sh : drawing.sheets()) {
        if (sh.id() == sheet.id()) break;
        if (sh.format() == "A4") continue;
        if (const auto s = sheetSize(drawing, sh)) p += zoneGrid(s->width, s->height).n;
    }
    const double W = size->width, H = size->height, Xf = W - 5, Yf = H - 5, B = ZONE_BAND_MM;
    const ZoneGrid z = zoneGrid(W, H);
    auto line = [&](const Point2& a, const Point2& b) { g.primitives.push_back(makeLine(a, b, LineType::Solid, T, "frame")); };
    auto text = [&](const Point2& at, const std::string& s) { addFittedText(g, at, s, ZONE_TEXT_MM, CM, 0, 0, "frame"); };
    line(Point2(20 - B, 0), Point2(20 - B, H));
    for (int k = 1; k < z.n; ++k) {
        const double x = Xf - k * z.sx;
        line(Point2(x, Yf), Point2(x, H));
        line(Point2(x, 0), Point2(x, 5));
    }
    for (int k = 1; k < z.m; ++k) {
        const double y = 5 + k * z.sy;
        line(Point2(Xf, y), Point2(W, y));
        line(Point2(20 - B, y), Point2(20, y));
    }
    for (int i = 1; i <= z.n; ++i) {
        const double x = (Xf - (i - 1) * z.sx + std::max(20.0, Xf - i * z.sx)) / 2;
        text(Point2(x, Yf + B / 2), std::to_string(p + i));
        text(Point2(x, B / 2), std::to_string(p + i));
    }
    for (int j = 1; j <= z.m; ++j) {
        const double y = (5 + (j - 1) * z.sy + std::min(Yf, 5 + j * z.sy)) / 2;
        const std::string letter(1, char('A' + (j - 1) % 26));
        text(Point2(Xf + B / 2, y), letter);
        text(Point2(20 - B / 2, y), letter);
    }
}

std::optional<std::string> sheetZoneAt(const doc::Element& drawing, const doc::Sheet& sheet, const Point2& pt) {
    if (!drawing.zones()) return std::nullopt;
    const auto size = sheetSize(drawing, sheet);
    if (!size) return std::nullopt;
    if (drawingKind(drawing) == DrawingKind::Iso) return isoZoneAt(size->width, size->height, pt);
    if (drawingKind(drawing) == DrawingKind::Ansi)
        return ansiZoneAt(size->width, size->height, frameMargins(drawing, sheet, size->width, size->height), sheet.format(), pt);
    if (drawingKind(drawing) != DrawingKind::Gost || sheet.format() == "A4") return std::nullopt;
    const double Xf = size->width - 5, Yf = size->height - 5;
    if (pt.x() < 20 || pt.x() > Xf || pt.y() < 5 || pt.y() > Yf) return std::nullopt;
    int p = 0;
    for (const auto& sh : drawing.sheets()) {
        if (sh.id() == sheet.id()) break;
        if (sh.format() == "A4") continue;
        if (const auto s = sheetSize(drawing, sh)) p += zoneGrid(s->width, s->height).n;
    }
    const ZoneGrid z = zoneGrid(size->width, size->height);
    const int i = std::clamp(int(std::floor((Xf - pt.x()) / z.sx)) + 1, 1, z.n);
    const int j = std::clamp(int(std::floor((pt.y() - 5) / z.sy)) + 1, 1, z.m);
    return std::to_string(p + i) + std::string(1, char('A' + (j - 1) % 26));
}

namespace {

void appendChangeTable(TitleForm form, const Point2& o, const std::vector<doc::DocumentChange>& changes, SheetGraphics& g) {
    if (changes.empty()) return;
    const double header = form == TitleForm::Form1 ? 30 : form == TitleForm::Form2 ? 25 : 0;
    const double top = form == TitleForm::Form1 ? 55 : form == TitleForm::Form2 ? 40 : 15;
    const bool zone = std::any_of(changes.begin(), changes.end(), [](const doc::DocumentChange& c) { return !c.zone.empty(); });
    const double rowsTop = header + CHANGE_ROW_H * (1 + double(changes.size()));
    if (rowsTop > top + 1e-9) {
        for (double u : {0.0, 7.0, 17.0, 40.0, 55.0, 65.0}) addLine(g, o + Point2(u, top), o + Point2(u, rowsTop), K);
        for (double v = top + CHANGE_ROW_H; v <= rowsTop + 1e-9; v += CHANGE_ROW_H)
            addLine(g, o + Point2(0, v), o + Point2(65, v), v >= rowsTop - 1e-9 ? K : T);
    }
    if (zone) {
        const double l = -CHANGE_ZONE_W, b = header, t = std::max(rowsTop, top);
        addLine(g, o + Point2(l, b), o + Point2(l, t), K);
        addLine(g, o + Point2(l, b), o + Point2(0, b), K);
        addLine(g, o + Point2(l, t), o + Point2(0, t), K);
        addLine(g, o + Point2(l, b + CHANGE_ROW_H), o + Point2(0, b + CHANGE_ROW_H), K);
        for (double v = b + 2 * CHANGE_ROW_H; v < t - 1e-9; v += CHANGE_ROW_H) addLine(g, o + Point2(l, v), o + Point2(0, v), T);
        addText(g, o + Point2(l / 2, header + CHANGE_ROW_H / 2), "Зона", LABEL_H, CM, 0, 0);
    }
    for (size_t i = 0; i < changes.size(); ++i) {
        const auto& c = changes[i];
        const double v = header + CHANGE_ROW_H * (1.5 + double(i));
        addText(g, o + Point2(3.5, v), c.number, LABEL_H, CM, 0, 6);
        addText(g, o + Point2(12, v), c.sheet.empty() ? std::string("\xE2\x80\x94") : c.sheet, LABEL_H, CM, 0, 9);
        addText(g, o + Point2(28.5, v), c.document, LABEL_H, CM, 0, 22);
        addText(g, o + Point2(60, v), c.date, LABEL_H, CM, 0, 9);
        if (zone) addText(g, o + Point2(-CHANGE_ZONE_W / 2, v), c.zone, LABEL_H, CM, 0, CHANGE_ZONE_W - 1);
    }
}

}

void appendTitleFrame(double W, double H, TitleForm form, const std::map<std::string, std::string>& valuesIn, bool graph26,
                      SheetGraphics& g, const std::vector<doc::DocumentChange>& changes) {
    const bool first = form != TitleForm::Form2a;
    std::map<std::string, std::string> values = valuesIn;
    {
        const CalendarDate now = today();
        for (auto& [k, v] : values)
            if (hasDateTemplate(v)) v = expandDateTemplates(v, now);
    }
    {
        Primitive f;
        f.kind = PrimitiveKind::Polyline;
        f.points = {Point2(FIELD_LEFT, FIELD), Point2(W - FIELD, FIELD), Point2(W - FIELD, H - FIELD), Point2(FIELD_LEFT, H - FIELD)};
        f.closed = true;
        f.weight = Weight::Thick;
        f.role = "frame";
        g.primitives.push_back(std::move(f));
    }
    const Point2 o(W - FIELD - BLOCK_W, FIELD);
    const auto lines = form == TitleForm::Form1   ? std::span<const LineRow>(FORM1_LINES)
                       : form == TitleForm::Form2 ? std::span<const LineRow>(FORM2_LINES)
                                                  : std::span<const LineRow>(FORM2A_LINES);
    for (const auto& l : lines) addLine(g, o + Point2(l.u0, l.v0), o + Point2(l.u1, l.v1), l.w);
    const StripRow stripLow[] = {{"Инв. № подл.", "inventoryOriginal", 5, 30},
                                 {"Подп. и дата", nullptr, 30, 65},
                                 {"Взам. инв. №", "replacedInventory", 65, 90},
                                 {"Инв. № дубл.", "duplicateInventory", 90, 115},
                                 {"Подп. и дата", nullptr, 115, 150}};
    const StripRow stripHigh[] = {{"Справ. №", "referenceNumber", H - 125, H - 65}, {"Перв. примен.", "firstUse", H - 65, H - 5}};
    const bool high = first && H - 125 >= 150;
    addLine(g, Point2(8, 5), Point2(8, 150), K);
    addLine(g, Point2(13, 5), Point2(13, 150), K);
    for (double y : {5.0, 30.0, 65.0, 90.0, 115.0, 150.0}) addLine(g, Point2(8, y), Point2(20, y), K);
    if (high) {
        addLine(g, Point2(8, H - 125), Point2(8, H - 5), K);
        addLine(g, Point2(13, H - 125), Point2(13, H - 5), K);
        for (double y : {H - 125, H - 65, H - 5}) addLine(g, Point2(8, y), Point2(20, y), K);
    }
    const bool graph26Side = W < H && !(W == 210 && H == 297);
    if (graph26 && graph26Side) {
        addLine(g, Point2(W - 19, H - 75), Point2(W - 19, H - 5), K);
        addLine(g, Point2(W - 19, H - 75), Point2(W - 5, H - 75), K);
    } else if (graph26) {
        addLine(g, Point2(20, H - 19), Point2(90, H - 19), K);
        addLine(g, Point2(90, H - 19), Point2(90, H - 5), K);
    }
    auto corner = [&](double a, double b) { return graph26Side ? Point2(W - 5 - b, H - 5 - a) : Point2(20 + a, H - 5 - b); };
    auto has = [&](const char* k) { return !values[k].empty(); };
    const bool g34 = graph26 && has("patents"), g27 = graph26 && has("customerSign");
    const bool g2829 = graph26 && (has("letterDecision") || has("customerDecision"));
    if (g34) addLine(g, corner(0, 7), corner(70, 7), K);
    if (g27 || g2829) {
        addLine(g, corner(70, 14), corner(84, 14), K);
        addLine(g, corner(84, 0), corner(84, 14), K);
    }
    if (g2829) {
        addLine(g, corner(84, 7), corner(137, 7), K);
        addLine(g, corner(84, 14), corner(137, 14), K);
        addLine(g, corner(137, 0), corner(137, 14), K);
    }
    const bool form1 = form == TitleForm::Form1;
    const bool g30 = form1 && has("customerIndex"), g35 = form1 && has("version");
    if (g30) {
        addLine(g, o + Point2(65, 55), o + Point2(65, 63), K);
        addLine(g, o + Point2(65, 63), o + Point2(185, 63), K);
    }
    if (g35) {
        addLine(g, o + Point2(175, 40), o + Point2(175, 55), K);
        addLine(g, o + Point2(175, 50), o + Point2(185, 50), K);
    }
    const bool form2 = form == TitleForm::Form2;
    const bool g2729f2 = form2 && (has("customerSign") || has("letterDecision") || has("customerDecision"));
    const bool g30f2 = form2 && (has("customerIndex") || g2729f2), g35f2 = form2 && has("version");
    if (g30f2) {
        addLine(g, o + Point2(65, 40), o + Point2(65, 48), K);
        addLine(g, o + Point2(65, 48), o + Point2(185, 48), K);
    }
    if (g2729f2) {
        for (double u : {65.0, 79.0, 132.0, 175.0}) addLine(g, o + Point2(u, 48), o + Point2(u, 62), K);
        addLine(g, o + Point2(65, 62), o + Point2(175, 62), K);
    }
    if (g35f2) {
        addLine(g, o + Point2(175, 25), o + Point2(175, 40), K);
        addLine(g, o + Point2(175, 35), o + Point2(185, 35), K);
    }
    const bool g35a = form == TitleForm::Form2a && has("version");
    if (g35a) {
        addLine(g, o + Point2(165, 0), o + Point2(165, 15), K);
        addLine(g, o + Point2(165, 10), o + Point2(175, 10), K);
    }
    const auto rows = form == TitleForm::Form1   ? std::span<const TextRow>(FORM1_TEXTS)
                      : form == TitleForm::Form2 ? std::span<const TextRow>(FORM2_TEXTS)
                                                 : std::span<const TextRow>(FORM2A_TEXTS);
    for (const auto& t : rows) {
        if (!t.label && std::string_view(t.key) == "name")
            if (const auto two = twoLineName(values[t.key], t.h, t.fit)) {
                addText(g, o + Point2(t.u, t.v + NAME_TWO_LINE_OFFSET), two->first, NAME_TWO_LINE_H, t.align, 0, t.fit);
                addText(g, o + Point2(t.u, t.v - NAME_TWO_LINE_OFFSET), two->second, NAME_TWO_LINE_H, t.align, 0, t.fit);
                continue;
            }
        if (!t.label && std::string_view(t.key) == "designation" && (g35 || g35a || g35f2)) {
            addText(g, o + Point2(t.u - 5, t.v), values[t.key], t.h, t.align, 0, t.fit - 10);
            continue;
        }
        addText(g, o + Point2(t.u, t.v), t.label ? std::string(t.label) : values[t.key], t.h, t.align, 0, t.fit);
    }
    auto strip = [&](std::span<const StripRow> rs) {
        for (const auto& r : rs) {
            const double ym = (r.y0 + r.y1) / 2;
            addText(g, Point2(10.5, ym), r.label, LABEL_H, CM, PI / 2, 0);
            if (r.key) addText(g, Point2(16.5, ym), values[r.key], 3.5, CM, PI / 2, r.y1 - r.y0 - 2);
        }
    };
    strip(stripLow);
    if (high) strip(stripHigh);
    const double angle26 = graph26Side ? PI / 2 : PI;
    if (graph26) addText(g, corner(35, g34 ? 3.5 : 7), values["designation"], 5, CM, angle26, 68);
    if (g34) addText(g, corner(35, 10.5), values["patents"], 3.5, CM, angle26, 68);
    if (g27) addText(g, corner(77, 7), values["customerSign"], 3.5, CM, angle26, 12);
    if (g2829) {
        addText(g, corner(110.5, 3.5), values["letterDecision"], 3.5, CM, angle26, 51);
        addText(g, corner(110.5, 10.5), values["customerDecision"], 3.5, CM, angle26, 51);
    }
    if (g30) addText(g, o + Point2(125, 59), values["customerIndex"], 3.5, CM, 0, 118);
    if (g35) {
        addText(g, o + Point2(180, 52.5), "Вер.", LABEL_H, CM, 0, 0);
        addText(g, o + Point2(180, 45), values["version"], 3.5, CM, 0, 8);
    }
    if (g30f2) addText(g, o + Point2(125, 44), values["customerIndex"], 3.5, CM, 0, 118);
    if (g2729f2) {
        addText(g, o + Point2(72, 55), values["customerSign"], 3.5, CM, 0, 12);
        addText(g, o + Point2(105.5, 55), values["letterDecision"], 3.5, CM, 0, 51);
        addText(g, o + Point2(153.5, 55), values["customerDecision"], 3.5, CM, 0, 41);
    }
    if (g35f2) {
        addText(g, o + Point2(180, 37.5), "Вер.", LABEL_H, CM, 0, 0);
        addText(g, o + Point2(180, 30), values["version"], 3.5, CM, 0, 8);
    }
    if (g35a) {
        addText(g, o + Point2(170, 12.5), "Вер.", LABEL_H, CM, 0, 0);
        addText(g, o + Point2(170, 5), values["version"], 3.5, CM, 0, 8);
    }
    addText(g, o + Point2(100, -2.5), "Копировал", LABEL_H, CM, 0, 0);
    addText(g, o + Point2(160, -2.5), "Формат " + values["format"], LABEL_H, CM, 0, 0);
    appendChangeTable(form, o, changes, g);
}

}
