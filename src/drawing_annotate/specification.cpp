// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_annotate/specification.h"
#include "drawing_annotate/tables.h"

#include "base_json/json.h"
#include "doc/library_standard.h"
#include "regen/sheet_part.h"
#include "drawing_annotate/designation.h"
#include "drawing_cut/frame_cut_list.h"
#include "drawing_views/primitive_builders.h"

#include "drawing_views/render.h"
#include "base_util/files.h"
#include "base_util/number_format.h"
#include "drawing_annotate/title_block.h"
#include "drawing_annotate/parts_list_std.h"
#include "drawing_views/standard.h"
#include "drawing_views/standards.h"
#include "regen_assembly/assembly_solve.h"
#include "regen/rebuild.h"
#include "regen/part_queries.h"
#include "regen/connections.h"
#include "base_geom/constants.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_mass.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <tuple>

namespace construe::drawing {

namespace {

std::optional<double> libraryMass(const doc::LibraryPart& lp, const expr::VariableTable& table) {
    if (!lp.document) return std::nullopt;
    const doc::VariantTable* sizes = lp.document->variantTable(lp.sizesTable);
    const doc::Variable* v = nullptr;
    for (const auto& x : lp.document->variables())
        if (x.name == doc::LIBRARY_MASS_VARIABLE) v = &x;
    if (!sizes || !v || std::find(sizes->columns.begin(), sizes->columns.end(), v->id) == sizes->columns.end()) return std::nullopt;
    const expr::VariableEntry* e = table.find(doc::LIBRARY_MASS_VARIABLE);
    if (!e || !e->value.ok() || !(e->value->value > 0)) return std::nullopt;
    return e->value->value;
}

}

namespace {

constexpr double TABLE_LEFT = 20, TABLE_TOP = 292;
constexpr double SHEET_W = 210, SHEET_H = 297;
constexpr double BOTTOM_FIRST = 45, BOTTOM_NEXT = 20;
constexpr const char* ROLE = "specification";
constexpr const char* CM = "center middle";
constexpr const char* LM = "left middle";

struct Column {
    double width;
    const char* header;
    bool vertical;
    double headerFit;
};
constexpr Column COLUMNS[] = {
    {6, "Формат", true, 13},     {6, "Зона", true, 13},           {8, "Поз.", true, 13},  {70, "Обозначение", false, 68},
    {63, "Наименование", false, 61}, {10, "Кол.", true, 13}, {22, "Примечание", false, 20},
};
enum Col { C_FORMAT, C_ZONE, C_POS, C_DESIGNATION, C_NAME, C_QTY, C_NOTE, C_COUNT };

double colLeft(int c) {
    double x = TABLE_LEFT;
    for (int i = 0; i < c; ++i) x += COLUMNS[i].width;
    return x;
}
double colCenter(int c) { return colLeft(c) + COLUMNS[c].width / 2; }

struct SectionRow {
    const char* id;
    const char* title;
    bool numbered;
    bool byDesignation;
};
constexpr SectionRow SECTIONS[] = {
    {"documentation", "Документация", false, true},  {"complexes", "Комплексы", true, true},
    {"assemblies", "Сборочные единицы", true, true}, {"parts", "Детали", true, true},
    {"software", "Программные изделия и базы данных", true, true},
    {"standard", "Стандартные изделия", true, false}, {"other", "Прочие изделия", true, false},
    {"materials", "Материалы", true, false},          {"kits", "Комплекты", true, true},
};
int sectionRank(const std::string& s) {
    for (int i = 0; i < int(std::size(SECTIONS)); ++i)
        if (s == SECTIONS[i].id) return i;
    return int(std::size(SECTIONS));
}

const char* const TITLE_KEYS[] = {
    "designation",   "name",          "letter1",         "letter2",           "letter3",        "sheet",
    "sheets",        "organization",  "developer",       "checker",           "extraName",      "normControl",
    "approver",      "extraRole",     "developerDate",   "checkerDate",       "extraDate",      "normControlDate",
    "approverDate",  "inventoryOriginal", "replacedInventory", "duplicateInventory", "firstUse", "referenceNumber",
    "format",
    "customerSign", "letterDecision", "customerDecision", "customerIndex", "version",
};

std::string str(const Json& j, const char* key) {
    const auto it = j.find(key);
    return it != j.end() && it->is_string() ? it->get<std::string>() : std::string();
}
bool has(const Json& j, const char* key) { return j.find(key) != j.end(); }
constexpr long long SPEC_POSITION_MAX = 999999999;

std::optional<long long> positionValue(const Json& v) {
    constexpr long long MAX = SPEC_POSITION_MAX;
    if (isIntegral(v)) {
        if (v.is_number_unsigned()) {
            const auto u = v.get<unsigned long long>();
            return u >= 1 && u <= static_cast<unsigned long long>(MAX) ? std::optional<long long>(static_cast<long long>(u)) : std::nullopt;
        }
        const auto n = v.get<long long>();
        return n >= 1 && n <= MAX ? std::optional<long long>(n) : std::nullopt;
    }
    if (v.is_number_float()) {
        const double d = v.get<double>();
        if (!std::isfinite(d) || d < 1 || d > double(MAX) || std::floor(d) != d) return std::nullopt;
        return static_cast<long long>(d);
    }
    if (v.is_string()) {
        const auto& t = v.get_ref<const std::string&>();
        if (t.empty() || t.size() > 18) return std::nullopt;
        long long n = 0;
        for (const char ch : t) {
            if (ch < '0' || ch > '9') return std::nullopt;
            n = n * 10 + (ch - '0');
        }
        return n >= 1 && n <= MAX ? std::optional<long long>(n) : std::nullopt;
    }
    return std::nullopt;
}
void readPosition(const Json& j, SpecItem& it, Error where, std::vector<Error>& errors) {
    const auto f = j.find("position");
    if (f == j.end()) return;
    if (const auto p = positionValue(*f)) {
        it.position = std::to_string(*p);
        it.positionSet = true;
        return;
    }
    errors.push_back(std::move(where.with("value", f->is_string() ? f->get<std::string>() : f->dump())));
}

bool emptyLastLess(const std::string& a, const std::string& b) {
    if (a.empty() != b.empty()) return b.empty();
    return naturalLess(a, b);
}

std::vector<std::string> wrap(const std::string& text, double avail) {
    if (text.empty()) return {std::string()};
    if (!textWidth(text, SPEC_TEXT_H)) return {text};
    std::vector<std::string> words;
    for (size_t i = 0; i < text.size();) {
        const size_t j = text.find(' ', i);
        const size_t e = j == std::string::npos ? text.size() : j;
        if (e > i) words.push_back(text.substr(i, e - i));
        i = e + 1;
    }
    if (words.empty()) return {text};
    std::vector<std::string> lines;
    std::string cur;
    for (const auto& w : words) {
        const std::string cand = cur.empty() ? w : cur + " " + w;
        const auto cw = textWidth(cand, SPEC_TEXT_H);
        if (cur.empty() || (cw && *cw <= avail)) {
            cur = cand;
        } else {
            lines.push_back(cur);
            cur = w;
        }
    }
    lines.push_back(cur);
    return lines;
}

void addLine(SheetGraphics& g, const Point2& a, const Point2& b, Weight w) {
    g.primitives.push_back(makeLine(a, b, LineType::Solid, w, ROLE));
}

void addText(SheetGraphics& g, const Point2& pos, const std::string& text, double h, const char* align, double angle, double fit) {
    addFittedText(g, pos, text, h, align, angle, fit, ROLE);
}

}

static std::pair<std::string, std::string> drawingFormatCells(const doc::Element& D) {
    std::vector<std::string> formats;
    for (const auto& sh : D.sheets())
        if (std::find(formats.begin(), formats.end(), sh.format()) == formats.end()) formats.push_back(sh.format());
    if (formats.empty()) return {};
    const auto& table = sheetFormats();
    const auto rank = [&](const std::string& f) {
        const auto sz = sheetSize(f, "portrait").value_or(SheetSize{});
        return std::make_pair(sz.width * sz.height, int(std::find(table.begin(), table.end(), f) - table.begin()));
    };
    std::sort(formats.begin(), formats.end(), [&](const std::string& a, const std::string& b) { return rank(a) < rank(b); });
    if (formats.size() == 1 && formats.front().find('x') == std::string::npos) return {formatLabel(formats.front()), {}};
    std::string note = "*) ";
    for (size_t i = 0; i < formats.size(); ++i) note += (i ? ", " : "") + formatLabel(formats[i]);
    return {"*)", note};
}

const std::vector<std::string>& contract::specSections() {
    static const std::vector<std::string> v = [] {
        std::vector<std::string> out;
        for (const auto& s : SECTIONS) out.emplace_back(s.id);
        return out;
    }();
    return v;
}

std::string contract::specSectionTitle(const std::string& section) {
    for (const auto& s : SECTIONS)
        if (section == s.id) return s.title;
    return {};
}

std::string contract::specificationCsv(const std::vector<SpecItem>& items) {
    std::vector<std::vector<std::string>> rows{
        {"Раздел", "Поз.", "Обозначение", "Наименование", "Кол.", "Примечание", "Масса, кг", "Формат", "Зона"}};
    for (const auto& it : items)
        rows.push_back({specSectionTitle(it.section), it.position, it.designation, it.name, it.quantity, it.note,
                        it.mass ? fixedTrimmed(*it.mass, SPEC_CSV_MASS_DECIMALS) : std::string(), it.format, it.zone});
    return csvText(rows);
}

bool contract::naturalLess(const std::string& a, const std::string& b) {
    auto digit = [](char c) { return c >= '0' && c <= '9'; };
    size_t i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
        const bool da = digit(a[i]), db = digit(b[j]);
        size_t ie = i, je = j;
        while (ie < a.size() && digit(a[ie]) == da) ++ie;
        while (je < b.size() && digit(b[je]) == db) ++je;
        const std::string ca = a.substr(i, ie - i), cb = b.substr(j, je - j);
        if (da && db) {
            const auto na = ca.find_first_not_of('0'), nb = cb.find_first_not_of('0');
            const std::string va = na == std::string::npos ? std::string() : ca.substr(na);
            const std::string vb = nb == std::string::npos ? std::string() : cb.substr(nb);
            if (va.size() != vb.size()) return va.size() < vb.size();
            if (va != vb) return va < vb;
            if (ca.size() != cb.size()) return ca.size() < cb.size();
        } else if (ca != cb) {
            return ca < cb;
        }
        i = ie;
        j = je;
    }
    return (a.size() - i) < (b.size() - j);
}

SpecVolumes contract::instanceVolumes(const kernel::Kernel& k, regen::StatePtr assemblyState) {
    return [&k, assemblyState](const std::string& instance) -> std::optional<double> {
        if (!assemblyState) return std::nullopt;
        for (const auto& part : assemblyState->assemblyParts)
            if (part.path == instance && part.local) {
                double v = 0;
                for (const auto& b : part.local->bodies) v += kernel::mass(k).volume(b.shape);
                return v;
            }
        return std::nullopt;
    };
}

SpecVolumes contract::instanceSheetThickness(regen::StatePtr assemblyState) {
    return [assemblyState](const std::string& instance) -> std::optional<double> {
        if (!assemblyState) return std::nullopt;
        for (const auto& part : assemblyState->assemblyParts)
            if (part.path == instance && part.local) return regen::sheetThicknessOf(*part.local);
        return std::nullopt;
    };
}

namespace {
std::string partMassNote(const doc::Element& E, std::optional<double> volume, const std::string& language) {
    if ((E.kind() != "part" && E.kind() != "body") || !E.material() || !E.material()->contains("density") || !volume || !(*volume > 0)) return {};
    const auto& dj = (*E.material())["density"];
    if (!dj.is_number()) return {};
    const ScopedDecimalSeparator separatorScope(',');
    const std::string m = formatMass(dj.get<double>() * *volume * 1e-9);
    return m.empty() ? std::string() : m + (language == "ru" ? " кг" : " kg");
}
bool samePath(const std::string& a, const std::string& b) {
    if (a.empty() || b.empty()) return false;
    return u8path(a).lexically_normal() == u8path(b).lexically_normal();
}
}

SpecContent contract::specificationContent(const doc::Document& d, const doc::Element& spec, const LinkedDocs& linked, const SpecConnections* connections,
                                 const CutList* frames, const SpecVolumes* volumes, const SpecDrawingFiles* drawings,
                                 const SpecVolumes* thicknesses) {
    return specificationContentWithDrives(d, spec, linked, connections, frames, volumes, drawings, thicknesses, nullptr);
}

SpecContent contract::specificationContentWithDrives(const doc::Document& d, const doc::Element& spec, const LinkedDocs& linked, const SpecConnections* connections,
                                 const CutList* frames, const SpecVolumes* volumes, const SpecDrawingFiles* drawings,
                                 const SpecVolumes* thicknesses, const SpecDrives* drives) {
    SpecContent out;
    out.firstRows = int(std::floor((TABLE_TOP - SPEC_HEADER_H - specFirstBottom(spec)) / SPEC_ROW_H + 1e-9));
    const std::string language = spec.specLanguage().empty() ? std::string("ru") : spec.specLanguage();
    std::vector<SpecItem> autos;
    const int ai = d.elementIndex(spec.specAssembly());
    if (ai < 0) {
        out.errors.push_back(Error("SPEC_ASSEMBLY_NOT_FOUND").with("element", spec.specAssembly()));
    } else if (!d.elements()[size_t(ai)].isAssembly()) {
        out.errors.push_back(Error("SPEC_NOT_ASSEMBLY").with("element", spec.specAssembly()));
    } else {
        const doc::Element& A = d.elements()[size_t(ai)];
        for (const auto& D : d.elements()) {
            if (!D.isDrawing() || drawingModelId(D) != A.id()) continue;
            SpecItem it;
            it.section = "documentation";
            it.key = D.id();
            std::tie(it.format, it.note) = drawingFormatCells(D);
            if (auto des = documentDesignation(d, D, &A, " СБ")) it.designation = *des;
            it.name = "Сборочный чертёж";
            autos.push_back(std::move(it));
        }
        if (drawings)
            for (const auto& [name, F] : drawings->files)
                for (const auto& D : F->elements()) {
                    if (!D.isDrawing()) continue;
                    const DrawingModelRef r = drawingModelRef(D);
                    if (r.element != A.id() || !samePath(r.file, drawings->self)) continue;
                    SpecItem it;
                    it.section = "documentation";
                    it.key = name + "#" + D.id();
                    std::tie(it.format, it.note) = drawingFormatCells(D);
                    if (auto des = documentDesignation(*F, D, &A, " СБ", &d)) it.designation = *des;
                    it.name = "Сборочный чертёж";
                    autos.push_back(std::move(it));
                }
        std::map<std::string, size_t> group;
        std::map<std::string, int> count;
        std::set<std::string> failed;
        regen::LinkMap libLinks;
        for (const auto& lp : d.libraryParts()) {
            libLinks[doc::libraryRef(lp.id)] = {lp.document, lp.document.get(), std::nullopt};
            if (lp.document)
                for (const auto& x : lp.document->libraryParts())
                    libLinks[regen::libraryLinkKey(doc::libraryRef(lp.id), doc::libraryRef(x.id))] = {x.document, x.document.get(), std::nullopt};
        }
        std::optional<expr::VariableTable> docVars;
        std::map<std::string, std::string> quals;
        std::map<std::string, int> children;
        std::map<std::string, int> mirroredChildren;
        if (!A.patterns().empty()) {
            const expr::VariableTable vars = regen::documentVariables(d, &libLinks, {});
            auto lookup = [&](const std::string& path) -> std::pair<const doc::Document*, const doc::Element*> {
                const doc::Document* D = &d;
                const doc::Element* E = &A;
                size_t from = 0;
                while (true) {
                    const size_t slash = path.find('/', from);
                    const std::string seg = path.substr(from, slash == std::string::npos ? std::string::npos : slash - from);
                    const auto it = std::find_if(E->instances().begin(), E->instances().end(), [&](const doc::Instance& x) { return x.id() == seg; });
                    if (it == E->instances().end()) return {nullptr, nullptr};
                    if (doc::isLibraryRef(it->refFile())) {
                        const doc::LibraryPart* lp = d.libraryPart(it->refFile().substr(std::char_traits<char>::length(doc::LIBRARY_REF_PREFIX)));
                        D = lp ? lp->document.get() : nullptr;
                    } else if (!it->refFile().empty()) {
                        D = D == &d && linked ? linked(it->refFile()) : nullptr;
                    }
                    if (!D) return {nullptr, nullptr};
                    const int ei = D->elementIndex(it->refElement());
                    if (ei < 0) return {nullptr, nullptr};
                    E = &D->elements()[size_t(ei)];
                    if (slash == std::string::npos) return {D, E};
                    from = slash + 1;
                }
            };
            for (const auto& p : A.patterns())
                (p.mode() == "mirror" && p.def().value("part", std::string()) == "mirrored" ? mirroredChildren : children)[regen::patternRootSource(A, p.source())] +=
                    regen::patternChildCount(A, p, vars, regen::documentUnits(d), lookup);
        }
        for (const auto& in : A.instances()) {
            if (in.suppressed()) continue;
            const int mirroredCount = mirroredChildren.count(in.id()) ? mirroredChildren.at(in.id()) : 0;
            int weight = 1 + (children.count(in.id()) ? children.at(in.id()) : 0);
            if (doc::isLibraryRef(in.refFile())) {
                weight += mirroredCount;
                const doc::LibraryPart* lp = d.libraryPart(in.refFile().substr(std::char_traits<char>::length(doc::LIBRARY_REF_PREFIX)));
                if (!lp) continue;
                if (!docVars) docVars = regen::documentVariables(d, &libLinks, {}), quals = regen::instanceQualifiers(d);
                const auto table = regen::instanceVariableTable(*docVars, quals.at(in.id()), *lp->document, false);
                const std::string rule = doc::expandLibraryTitle(doc::libraryInstanceRule(*lp, in), lp->titleIn(language));
                const std::string name = expr::substitute(rule, table, regen::documentUnits(*lp->document));
                const std::string key = in.refFile() + "#" + name;
                auto addNested = [&] {
                    const doc::Document& C = *lp->document;
                    const int ce = C.elementIndex(in.refElement());
                    if (lp->kit || ce < 0 || !C.elements()[size_t(ce)].isAssembly() || C.libraryParts().empty()) return;
                    const doc::Element& E = C.elements()[size_t(ce)];
                    const std::string q = quals.at(in.id());
                    const expr::VariableTable ev = regen::instanceVariableTable(*docVars, q, C, false);
                    const auto cq = regen::instanceQualifiers(C);
                    std::map<std::string, int> nestedChildren;
                    auto none = [](const std::string&) { return std::pair<const doc::Document*, const doc::Element*>{nullptr, nullptr}; };
                    for (const auto& p : E.patterns())
                        if (!p.suppressed()) nestedChildren[regen::patternRootSource(E, p.source())] += regen::patternChildCount(E, p, ev, regen::documentUnits(C), none);
                    for (const auto& nin : E.instances()) {
                        if (nin.suppressed() || !doc::isLibraryRef(nin.refFile())) continue;
                        const doc::LibraryPart* nlp = C.libraryPart(nin.refFile().substr(std::char_traits<char>::length(doc::LIBRARY_REF_PREFIX)));
                        if (!nlp) continue;
                        const auto nt = regen::instanceVariableTable(*docVars, q + "." + cq.at(nin.id()), *nlp->document, false);
                        const std::string nrule = doc::expandLibraryTitle(doc::libraryInstanceRule(*nlp, nin), nlp->titleIn(language));
                        const std::string nname = expr::substitute(nrule, nt, regen::documentUnits(*nlp->document));
                        const std::string nkey = nin.refFile() + "#" + nname;
                        const std::string path = in.id() + "/" + nin.id();
                        const int nweight = weight * (1 + (nestedChildren.count(nin.id()) ? nestedChildren.at(nin.id()) : 0));
                        if (group.count(nkey)) {
                            count[nkey] += nweight;
                            autos[group[nkey]].instances.push_back(path);
                            continue;
                        }
                        SpecItem ni;
                        ni.key = nkey;
                        ni.section = "standard";
                        ni.name = nname;
                        ni.mass = libraryMass(*nlp, nt);
                        ni.instances.push_back(path);
                        group[nkey] = autos.size();
                        count[nkey] = nweight;
                        autos.push_back(std::move(ni));
                    }
                };
                if (group.count(key)) {
                    count[key] += weight;
                    autos[group[key]].instances.push_back(in.id());
                    addNested();
                    continue;
                }
                SpecItem it;
                it.key = key;
                it.section = "standard";
                it.name = name;
                it.mass = libraryMass(*lp, table);
                it.instances.push_back(in.id());
                group[key] = autos.size();
                count[key] = weight;
                autos.push_back(std::move(it));
                addNested();
                continue;
            }
            const std::string base = in.refFile().empty() ? in.refElement() : in.refFile() + "#" + in.refElement();
            if (failed.count(base)) continue;
            const doc::Document* X = in.refFile().empty() ? &d : (linked ? linked(in.refFile()) : nullptr);
            const int ei = X ? X->elementIndex(in.refElement()) : -1;
            if (ei < 0) {
                Error e("SPEC_ITEM_NOT_FOUND");
                e.with("instance", in.id()).with("element", in.refElement());
                if (!in.refFile().empty()) e.with("file", in.refFile());
                out.errors.push_back(std::move(e));
                failed.insert(base);
                continue;
            }
            const doc::Element& E = X->elements()[size_t(ei)];
            std::optional<std::string> des = effectiveDesignation(*X, E);
            std::string key = base;
            if (des && E.designation()->find('{') != std::string::npos) {
                if (!docVars) docVars = regen::documentVariables(d, &libLinks, {}), quals = regen::instanceQualifiers(d);
                const auto table = regen::instanceVariableTable(*docVars, quals.at(in.id()), *X, X == &d);
                if (auto own = effectiveDesignation(*X, E, &table); own && *own != *des) key = base + "#" + *own, des = own;
            }
            if (E.isAssembly()) weight += mirroredCount;
            const doc::Element* V = nullptr;
            for (const auto& v : d.elements())
                if (v.mirrorOf() && v.mirrorOf()->value("element", std::string()) == in.refElement() &&
                    v.mirrorOf()->value("file", std::string()) == in.refFile()) {
                    V = &v;
                    break;
                }
            auto addMirrored = [&](const SpecItem& partRow) {
                if (E.isAssembly() || mirroredCount == 0) return;
                const std::string mk = V ? V->id() + "#mirrorOf" : key + "#mirrored";
                if (group.count(mk)) {
                    count[mk] += mirroredCount;
                    autos[group[mk]].instances.push_back(in.id());
                    return;
                }
                SpecItem mirrored = partRow;
                mirrored.key = mk;
                mirrored.designation.clear();
                mirrored.name = E.name() + (language == "ru" ? " (зеркальная)" : " (mirrored)");
                if (V) {
                    if (auto vd = effectiveDesignation(d, *V)) mirrored.designation = *vd;
                    mirrored.name = V->name();
                }
                mirrored.instances = {in.id()};
                const size_t at = group[key] + 1;
                for (auto& [k2, g] : group)
                    if (g >= at) ++g;
                group[mk] = at;
                count[mk] = mirroredCount;
                autos.insert(autos.begin() + std::ptrdiff_t(at), std::move(mirrored));
            };
            if (group.count(key)) {
                count[key] += weight;
                autos[group[key]].instances.push_back(in.id());
                addMirrored(autos[group[key]]);
                continue;
            }
            SpecItem it;
            it.key = key;
            it.section = E.isAssembly() ? "assemblies" : "parts";
            if (des) it.designation = *des;
            it.name = E.name();
            if (E.isAssembly()) {
                for (const auto& S : X->elements())
                    if (S.isSpecification() && S.specAssembly() == E.id()) {
                        it.format = formatLabel("A4");
                        break;
                    }
            } else {
                it.format = "БЧ";
                for (const auto& D : X->elements())
                    if (D.isDrawing() && drawingModelId(D) == E.id()) {
                        std::tie(it.format, it.note) = drawingFormatCells(D);
                        break;
                    }
                if (it.format == "БЧ" && X != &d)
                    for (const auto& D : d.elements())
                        if (const DrawingModelRef r = D.isDrawing() ? drawingModelRef(D) : DrawingModelRef{};
                            r.file == in.refFile() && r.element == E.id()) {
                            std::tie(it.format, it.note) = drawingFormatCells(D);
                            break;
                        }
                if (it.format == "БЧ" && drawings) {
                    const std::string& own = in.refFile().empty() ? drawings->self : in.refFile();
                    for (const auto& [name, F] : drawings->files) {
                        if (it.format != "БЧ") continue;
                        for (const auto& D : F->elements())
                            if (const DrawingModelRef r = D.isDrawing() ? drawingModelRef(D) : DrawingModelRef{};
                                r.element == E.id() && samePath(r.file, own)) {
                                std::tie(it.format, it.note) = drawingFormatCells(D);
                                break;
                            }
                    }
                }
                if (it.format == "БЧ" && volumes) it.note = partMassNote(E, (*volumes)(in.id()), language);
                if (it.format == "БЧ" && thicknesses && E.sheetStock())
                    if (const auto T = (*thicknesses)(in.id()))
                        if (const std::string stock = regen::sheetStockDesignation(*E.sheetStock(), *T, E.material() ? *E.material() : Json());
                            !stock.empty())
                            it.name = E.name() + " " + stock;
            }
            it.instances.push_back(in.id());
            group[key] = autos.size();
            count[key] = weight;
            autos.push_back(std::move(it));
            addMirrored(autos.back());
        }
        if (connections)
            for (const auto& f : A.features()) {
                const auto rep = connections->find(f->id());
                if (rep == connections->end() || !rep->second.is_object()) continue;
                const auto parts = rep->second.find("parts");
                if (parts == rep->second.end() || !parts->is_array()) continue;
                for (const auto& p : *parts) {
                    const std::string lib = str(p, "library"), name = str(p, "designation");
                    if (lib.empty()) continue;
                    const std::string key = doc::libraryRef(lib) + "#" + name;
                    const std::string path = f->id() + "/" + str(p, "output");
                    if (group.count(key)) {
                        count[key] += 1;
                        autos[group[key]].instances.push_back(path);
                        continue;
                    }
                    SpecItem it;
                    it.key = key;
                    it.section = "standard";
                    it.name = name;
                    it.instances.push_back(path);
                    group[key] = autos.size();
                    count[key] = 1;
                    autos.push_back(std::move(it));
                }
            }
        if (frames)
            for (const auto& r : frames->rows) {
                if (r.members.empty()) continue;
                SpecItem it;
                it.key = "frame:" + r.members.front();
                it.section = "parts";
                it.format = "БЧ";
                it.name = cutRowName(r);
                it.mass = r.massOne;
                it.instances = r.members;
                group[it.key] = autos.size();
                count[it.key] = r.quantity;
                autos.push_back(std::move(it));
            }
        if (drives)
            for (const auto& f : A.features()) {
                if (f->type() != doc::FeatureType::Drive) continue;
                const auto de = drives->find(f->id());
                if (de == drives->end()) continue;
                const bool ru = language == "ru";
                SpecItem it;
                it.key = "drive:" + f->id();
                it.section = "standard";
                const std::string gost = ru ? "ГОСТ " : "GOST ";
                auto starts = [](const std::string& s, const char* p) { return s.rfind(p, 0) == 0; };
                if (de->second.kind == "chain") {
                    const std::string& code = de->second.standard;
                    const char* std_ = starts(code, "ПЗ") ? "13552-81" : starts(code, "М") ? "588-81" : starts(code, "G") ? "191-82" : "13568-2017";
                    it.name = (ru ? "Цепь " : "Chain ") + (code.empty() ? std::string() : code + " ") + gost + std_;
                    it.note = std::to_string(de->second.links) + (ru ? " зв." : " links");
                } else if (de->second.kind == "rope") {
                    const std::string& code = de->second.standard;
                    const std::string word = ru ? "Канат" : "Rope";
                    it.name = code.empty() ? word : starts(code, "Канат") || starts(code, "Rope") ? code : word + " " + code;
                    it.note = "L = " + std::to_string(std::llround(de->second.length));
                } else {
                    const long long L = std::llround(de->second.length);
                    const std::string& sec = de->second.section;
                    const char* std_ = sec.empty() || starts(sec, "SP") ? nullptr : starts(sec, "СВ") ? "26379-84" : "1284.1-89";
                    if (!sec.empty())
                        it.name = (ru ? "Ремень " : "Belt ") + sec + "-" + std::to_string(L) + (std_ ? " " + gost + std_ : std::string());
                    else
                        it.name = (ru ? "Ремень" : "Belt"), it.note = "L = " + std::to_string(L);
                }
                it.instances.push_back(f->id());
                group[it.key] = autos.size();
                count[it.key] = 1;
                autos.push_back(std::move(it));
            }
        for (const auto& [key, idx] : group) autos[idx].quantity = std::to_string(count[key]);
    }
    for (auto& it : autos) {
        const auto r = std::find_if(spec.specRows().begin(), spec.specRows().end(), [&](const Json& j) { return str(j, "key") == it.key; });
        if (r == spec.specRows().end()) continue;
        if (has(*r, "section")) it.section = str(*r, "section");
        readPosition(*r, it, Error("SPEC_POSITION_INVALID").with("key", it.key), out.errors);
        if (has(*r, "note")) it.note = str(*r, "note");
        if (has(*r, "format")) it.format = str(*r, "format");
        if (has(*r, "zone")) it.zone = str(*r, "zone");
    }
    std::vector<SpecItem> all = std::move(autos);
    for (size_t i = 0; i < spec.specExtraRows().size(); ++i) {
        const Json& j = spec.specExtraRows()[i];
        SpecItem it;
        it.section = str(j, "section");
        it.extra = int(i);
        it.format = str(j, "format");
        it.zone = str(j, "zone");
        readPosition(j, it, Error("SPEC_POSITION_INVALID").with("extraRow", double(i)), out.errors);
        it.designation = str(j, "designation");
        it.name = str(j, "name");
        it.quantity = str(j, "quantity");
        it.note = str(j, "note");
        all.push_back(std::move(it));
    }
    std::stable_sort(all.begin(), all.end(), [](const SpecItem& a, const SpecItem& b) {
        const int ra = sectionRank(a.section), rb = sectionRank(b.section);
        if (ra != rb) return ra < rb;
        const bool byDes = ra < int(std::size(SECTIONS)) ? SECTIONS[ra].byDesignation : true;
        if (byDes) {
            if (a.designation != b.designation) return emptyLastLess(a.designation, b.designation);
            return naturalLess(a.name, b.name);
        }
        if (a.name != b.name) return naturalLess(a.name, b.name);
        return emptyLastLess(a.designation, b.designation);
    });
    long long next = 1;
    for (auto& it : all) {
        const int r = sectionRank(it.section);
        if (r >= int(std::size(SECTIONS)) || !SECTIONS[r].numbered) continue;
        if (it.positionSet) {
            next = std::stoll(it.position) + 1;
        } else {
            it.position = std::to_string(next++);
        }
    }
    out.items = std::move(all);
    if (spec.specChangeLog())
        out.changeLogPages = std::max(1, (int(spec.changes().size()) + CHANGE_LOG_ROWS - 1) / CHANGE_LOG_ROWS);
    return out;
}

namespace {
struct Block {
    std::vector<SpecLine> lines;
    bool heading = false;
};
std::vector<Block> specBlocks(const SpecContent& c) {
    std::vector<Block> blocks;
    auto blank = [&] { blocks.push_back({{SpecLine{}}, false}); };
    blank();
    for (const auto& s : SECTIONS) {
        std::vector<int> idx;
        for (int i = 0; i < int(c.items.size()); ++i)
            if (c.items[size_t(i)].section == s.id) idx.push_back(i);
        if (idx.empty()) continue;
        SpecLine h;
        h.kind = SpecLine::Kind::Heading;
        h.section = s.id;
        blocks.push_back({{h}, true});
        blank();
        for (int i : idx) {
            const SpecItem& it = c.items[size_t(i)];
            const auto names = wrap(it.name, COLUMNS[C_NAME].width - 2);
            const auto notes = wrap(it.note, COLUMNS[C_NOTE].width - 2);
            Block b;
            const size_t n = std::max(names.size(), notes.size());
            for (size_t k = 0; k < n; ++k) {
                SpecLine l;
                l.kind = SpecLine::Kind::Item;
                l.item = i;
                l.first = k == 0;
                if (k < names.size()) l.name = names[k];
                if (k < notes.size()) l.note = notes[k];
                b.lines.push_back(std::move(l));
            }
            blocks.push_back(std::move(b));
        }
        for (int k = 0; k < SPEC_RESERVE_ROWS; ++k) blank();
    }
    return blocks;
}
}

SpecPages contract::specificationPages(const SpecContent& c) {
    const std::vector<Block> blocks = specBlocks(c);
    SpecPages pages(1);
    auto cap = [&](size_t p) { return p == 0 ? c.firstRows : SPEC_ROWS_NEXT; };
    for (const auto& b : blocks) {
        auto rem = [&] { return cap(pages.size() - 1) - int(pages.back().size()); };
        const bool isBlank = b.lines.size() == 1 && b.lines[0].kind == SpecLine::Kind::Blank;
        if (isBlank && pages.size() > 1 && pages.back().empty()) continue;
        if (b.heading && rem() < 3) pages.emplace_back();
        const int n = int(b.lines.size());
        if (!isBlank && n > rem() && !pages.back().empty() && n <= SPEC_ROWS_NEXT) pages.emplace_back();
        if (isBlank && rem() <= 0) {
            pages.emplace_back();
            continue;
        }
        for (const auto& l : b.lines) {
            if (rem() <= 0) pages.emplace_back();
            pages.back().push_back(l);
        }
    }
    while (pages.size() > 1 && pages.back().empty()) pages.pop_back();
    for (int k = 0; k < c.changeLogPages; ++k) pages.emplace_back();
    return pages;
}

namespace {

constexpr double ISO_SPEC_TOP = 287, ISO_SPEC_LEFT = 20;
constexpr double ISO_SPEC_BOTTOM_FIRST = 46, ISO_SPEC_BOTTOM_NEXT = 19;
int isoSpecRows(bool first) {
    return int(std::floor((ISO_SPEC_TOP - STD_PARTS_HEADER_H - (first ? ISO_SPEC_BOTTOM_FIRST : ISO_SPEC_BOTTOM_NEXT)) / STD_PARTS_ROW_H + 1e-9));
}
bool isoSpecification(const doc::Element& spec) { return drawingKind(spec) == DrawingKind::Iso; }

}

SpecPages contract::specificationPagesOf(const SpecContent& c, const doc::Element& spec) {
    if (!isoSpecification(spec)) return specificationPages(c);
    SpecPages pages(1);
    for (int i = 0; i < int(c.items.size()); ++i) {
        if (c.items[size_t(i)].section == "documentation") continue;
        if (int(pages.back().size()) >= isoSpecRows(pages.size() == 1)) pages.emplace_back();
        SpecLine l;
        l.kind = SpecLine::Kind::Item;
        l.item = i;
        l.first = true;
        pages.back().push_back(std::move(l));
    }
    return pages;
}

double specFirstBottom(const doc::Element& spec) {
    auto has = [&](const char* k) {
        const auto it = spec.specTitleBlock().find(k);
        return it != spec.specTitleBlock().end() && !it->second.empty();
    };
    if (has("customerSign") || has("letterDecision") || has("customerDecision")) return BOTTOM_FIRST + 22;
    if (has("customerIndex")) return BOTTOM_FIRST + 8;
    return BOTTOM_FIRST;
}

const std::vector<std::string>& specificationTitleKeys() {
    static const std::vector<std::string> v(std::begin(TITLE_KEYS), std::end(TITLE_KEYS));
    return v;
}

std::map<std::string, std::string> contract::specificationTitleDefaults(const doc::Document& d, const doc::Element& spec, int page, int pages) {
    std::map<std::string, std::string> out;
    for (const char* k : TITLE_KEYS) out[k] = {};
    const int ai = d.elementIndex(spec.specAssembly());
    const doc::Element* A = ai >= 0 ? &d.elements()[size_t(ai)] : nullptr;
    if (auto des = documentDesignation(d, spec, A)) out["designation"] = *des;
    if (A) out["name"] = A->name();
    out["sheet"] = pages > 1 ? std::to_string(page + 1) : std::string();
    out["sheets"] = std::to_string(pages);
    out["format"] = formatLabel("A4");
    return out;
}

namespace {

void appendChangeLog(SheetGraphics& g, const std::vector<doc::DocumentChange>& changes, int k) {
    struct Col {
        double width;
        std::vector<std::string> header;
    };
    static const Col cols[] = {{10, {"Изм."}},
                               {20, {"изме-", "нённых"}},
                               {20, {"заме-", "нённых"}},
                               {20, {"новых"}},
                               {20, {"аннули-", "рованных"}},
                               {25, {"Всего", "листов", "(страниц)", "в докум."}},
                               {25, {"№", "докум."}},
                               {25, {"Входящий №", "сопроводит.", "докум. и дата"}},
                               {10, {"Подп."}},
                               {10, {"Дата"}}};
    constexpr double top = 282, sheetsLine = 274, headBottom = 257, bottom = BOTTOM_NEXT, step = 3.5;
    addText(g, Point2(112.5, 287), "Лист регистрации изменений", 5, CM, 0, 185 - 2);
    std::vector<double> left{TABLE_LEFT};
    for (const auto& col : cols) left.push_back(left.back() + col.width);
    for (size_t i = 1; i + 1 < left.size(); ++i) addLine(g, Point2(left[i], top), Point2(left[i], bottom), Weight::Thick);
    addLine(g, Point2(TABLE_LEFT, top), Point2(left.back(), top), Weight::Thick);
    addLine(g, Point2(left[1], sheetsLine), Point2(left[5], sheetsLine), Weight::Thin);
    addLine(g, Point2(TABLE_LEFT, headBottom), Point2(left.back(), headBottom), Weight::Thick);
    for (int r = 1;; ++r) {
        const double y = headBottom - SPEC_ROW_H * r;
        if (!(y > bottom + 0.5)) break;
        addLine(g, Point2(TABLE_LEFT, y), Point2(left.back(), y), Weight::Thin);
    }
    auto header = [&](size_t i, double y0, double y1) {
        const auto& h = cols[i].header;
        const double yc = (y0 + y1) / 2, cx = (left[i] + left[i + 1]) / 2;
        for (size_t l = 0; l < h.size(); ++l)
            addText(g, Point2(cx, yc + step * ((double(h.size()) - 1) / 2 - double(l))), h[l], 2.5, CM, 0, cols[i].width - 1);
    };
    addText(g, Point2((left[1] + left[5]) / 2, (top + sheetsLine) / 2), "Номера листов (страниц)", 2.5, CM, 0, left[5] - left[1] - 1);
    for (size_t i = 0; i < std::size(cols); ++i) header(i, headBottom, i >= 1 && i <= 4 ? sheetsLine : top);
    const auto dash = [](const std::string& s) { return s.empty() ? std::string("—") : s; };
    for (int r = 0; r < CHANGE_LOG_ROWS; ++r) {
        const size_t ci = size_t(k * CHANGE_LOG_ROWS + r);
        if (ci >= changes.size()) break;
        const doc::DocumentChange& ch = changes[ci];
        const bool none = ch.changed.empty() && ch.replaced.empty() && ch.added.empty() && ch.cancelled.empty();
        const bool word = ch.sheet == "Зам." || ch.sheet == "Нов." || ch.sheet == "Все";
        const std::string changed = none && !word ? ch.sheet : ch.changed;
        const std::string replaced = none && ch.sheet == "Все" ? ch.sheet : ch.replaced;
        const std::string total = ch.added.empty() && ch.cancelled.empty() ? std::string() : ch.total;
        const std::string values[] = {ch.number, dash(changed), dash(replaced), dash(ch.added), dash(ch.cancelled),
                                      dash(total), dash(ch.document), dash(ch.incoming), std::string(), dash(ch.date)};
        const double yc = headBottom - SPEC_ROW_H * r - SPEC_ROW_H / 2;
        for (size_t i = 0; i < std::size(cols); ++i)
            if (!values[i].empty()) addText(g, Point2((left[i] + left[i + 1]) / 2, yc), values[i], SPEC_TEXT_H, CM, 0, cols[i].width - 1);
    }
}

}

namespace {

SheetGraphics composeIsoSpecificationPage(const doc::Document& d, const doc::Element& spec, const SpecContent& c, const SpecPages& pages,
                                          int page) {
    const ScopedDecimalSeparator separatorScope(drawingDecimalSeparator(spec));
    const DrawingFontScope fontScope(drawingFont(spec));
    SheetGraphics g;
    g.width = SHEET_W;
    g.height = SHEET_H;
    for (const auto& e : c.errors) g.errors.push_back({std::string(), e});
    Primitive trim;
    trim.kind = PrimitiveKind::Polyline;
    trim.points = {Point2(0, 0), Point2(SHEET_W, 0), Point2(SHEET_W, SHEET_H), Point2(0, SHEET_H)};
    trim.closed = true;
    trim.role = "trim";
    g.primitives.push_back(std::move(trim));
    const auto defaults = specificationTitleDefaults(d, spec, page, int(pages.size()));
    std::map<std::string, std::string> values = {{"designation", defaults.at("designation")}, {"name", defaults.at("name")},
                                                 {"sheet", std::to_string(page + 1) + "/" + std::to_string(pages.size())}};
    for (const auto& [k, v] : spec.specTitleBlock()) values[k] = v;
    appendIsoTitleFrame(SHEET_W, SHEET_H, ProjectionMethod::First, values, g, page == 0, false);
    if (page < 0 || page >= int(pages.size())) {
        applyDrawingFont(g.primitives, drawingFont(spec));
        return g;
    }
    SpecContent rows;
    for (const auto& l : pages[size_t(page)])
        if (l.kind == SpecLine::Kind::Item) rows.items.push_back(c.items[size_t(l.item)]);
    appendStdPartsListTable(rows, PartsListStyle::Iso7573, Point2(ISO_SPEC_LEFT, ISO_SPEC_TOP), ROLE, g, true);
    applyDrawingFont(g.primitives, drawingFont(spec));
    return g;
}

}

SheetGraphics contract::composeSpecificationPage(const doc::Document& d, const doc::Element& spec, const SpecContent& c, const SpecPages& pages,
                                       int page) {
    if (isoSpecification(spec)) return composeIsoSpecificationPage(d, spec, c, pages, page);
    const ScopedDecimalSeparator separatorScope(',');
    SheetGraphics g;
    g.width = SHEET_W;
    g.height = SHEET_H;
    for (const auto& e : c.errors) g.errors.push_back({std::string(), e});
    Primitive trim;
    trim.kind = PrimitiveKind::Polyline;
    trim.points = {Point2(0, 0), Point2(SHEET_W, 0), Point2(SHEET_W, SHEET_H), Point2(0, SHEET_H)};
    trim.closed = true;
    trim.role = "trim";
    g.primitives.push_back(std::move(trim));
    auto values = specificationTitleDefaults(d, spec, page, int(pages.size()));
    for (const auto& [k, v] : spec.specTitleBlock())
        if (values.count(k)) values[k] = v;
    appendTitleFrame(SHEET_W, SHEET_H, page == 0 ? TitleForm::Form2 : TitleForm::Form2a, values, false, g, spec.changes());
    if (const int first = int(pages.size()) - c.changeLogPages; c.changeLogPages > 0 && page >= first) {
        appendChangeLog(g, spec.changes(), page - first);
        return g;
    }
    const double bottom = page == 0 ? specFirstBottom(spec) : BOTTOM_NEXT;
    const double headerBottom = TABLE_TOP - SPEC_HEADER_H;
    for (int col = 1; col < C_COUNT; ++col) addLine(g, Point2(colLeft(col), TABLE_TOP), Point2(colLeft(col), bottom), Weight::Thick);
    const double right = colLeft(C_COUNT);
    addLine(g, Point2(TABLE_LEFT, headerBottom), Point2(right, headerBottom), Weight::Thick);
    for (int k = 1;; ++k) {
        const double y = headerBottom - SPEC_ROW_H * k;
        if (!(y > bottom + 0.5)) break;
        addLine(g, Point2(TABLE_LEFT, y), Point2(right, y), Weight::Thin);
    }
    const double hy = TABLE_TOP - SPEC_HEADER_H / 2;
    for (int col = 0; col < C_COUNT; ++col) {
        const Column& cc = COLUMNS[col];
        addText(g, Point2(colCenter(col), hy), cc.header, cc.vertical ? 2.5 : 3.5, CM, cc.vertical ? PI / 2 : 0, cc.headerFit);
    }
    if (page < 0 || page >= int(pages.size())) return g;
    const auto& lines = pages[size_t(page)];
    for (size_t li = 0; li < lines.size(); ++li) {
        const SpecLine& l = lines[li];
        const double yc = headerBottom - SPEC_ROW_H * double(li) - SPEC_ROW_H / 2;
        if (l.kind == SpecLine::Kind::Heading) {
            const std::string title = specSectionTitle(l.section);
            const double cx = colCenter(C_NAME);
            addText(g, Point2(cx, yc), title, SPEC_TEXT_H, CM, 0, COLUMNS[C_NAME].width - 2);
            if (auto w = textWidth(title, SPEC_TEXT_H)) {
                const double ww = std::min(*w, COLUMNS[C_NAME].width - 2);
                const double y = yc - SPEC_TEXT_H / 2 - SPEC_UNDERLINE_GAP;
                addLine(g, Point2(cx - ww / 2, y), Point2(cx + ww / 2, y), Weight::Thin);
            }
            continue;
        }
        if (l.kind != SpecLine::Kind::Item) continue;
        const SpecItem& it = c.items[size_t(l.item)];
        auto left = [&](int col, const std::string& s) { addText(g, Point2(colLeft(col) + 1, yc), s, SPEC_TEXT_H, LM, 0, COLUMNS[col].width - 2); };
        auto center = [&](int col, const std::string& s) { addText(g, Point2(colCenter(col), yc), s, SPEC_TEXT_H, CM, 0, COLUMNS[col].width - 2); };
        if (l.first) {
            center(C_FORMAT, it.format);
            center(C_ZONE, it.zone);
            center(C_POS, it.position);
            left(C_DESIGNATION, it.designation);
        }
        left(C_NAME, l.name);
        if (l.first) center(C_QTY, it.quantity);
        left(C_NOTE, l.note);
    }
    return g;
}

namespace {
constexpr int PARTS_COLUMNS[] = {C_FORMAT, C_ZONE, C_POS, C_DESIGNATION, C_NAME, C_QTY, C_NOTE};
constexpr size_t P_FORMAT = 0, P_ZONE = 1, P_POS = 2, P_DESIGNATION = 3, P_NAME = 4, P_QTY = 5, P_NOTE = 6;
}

std::vector<SpecLine> partsListLines(const SpecContent& c) {
    std::vector<SpecLine> out;
    for (const auto& b : specBlocks(c))
        for (const auto& l : b.lines) out.push_back(l);
    if (!out.empty() && out.front().kind == SpecLine::Kind::Blank) out.erase(out.begin());
    while (!out.empty() && out.back().kind == SpecLine::Kind::Blank) out.pop_back();
    return out;
}

SheetSize partsListSize(const SpecContent& c) {
    double w = 0;
    for (int col : PARTS_COLUMNS) w += COLUMNS[col].width;
    return {w, SPEC_HEADER_H + SPEC_ROW_H * double(partsListLines(c).size())};
}

void appendPartsListTable(const SpecContent& c, const Point2& topLeft, const std::string& role, SheetGraphics& g) {
    const size_t first = g.primitives.size();
    const auto lines = partsListLines(c);
    const SheetSize sz = partsListSize(c);
    const double x0 = topLeft.x(), top = topLeft.y(), bottom = top - sz.height, headerBottom = top - SPEC_HEADER_H;
    std::vector<double> lefts;
    double x = x0;
    for (int col : PARTS_COLUMNS) {
        lefts.push_back(x);
        x += COLUMNS[col].width;
    }
    const double right = x;
    addLine(g, Point2(x0, top), Point2(right, top), Weight::Thick);
    addLine(g, Point2(x0, bottom), Point2(right, bottom), Weight::Thick);
    addLine(g, Point2(x0, top), Point2(x0, bottom), Weight::Thick);
    addLine(g, Point2(right, top), Point2(right, bottom), Weight::Thick);
    for (size_t k = 1; k < lefts.size(); ++k) addLine(g, Point2(lefts[k], top), Point2(lefts[k], bottom), Weight::Thick);
    addLine(g, Point2(x0, headerBottom), Point2(right, headerBottom), Weight::Thick);
    for (size_t k = 1; k < lines.size(); ++k) {
        const double y = headerBottom - SPEC_ROW_H * double(k);
        addLine(g, Point2(x0, y), Point2(right, y), Weight::Thin);
    }
    auto cx = [&](size_t k) { return lefts[k] + COLUMNS[PARTS_COLUMNS[k]].width / 2; };
    const double hy = top - SPEC_HEADER_H / 2;
    for (size_t k = 0; k < lefts.size(); ++k) {
        const Column& cc = COLUMNS[PARTS_COLUMNS[k]];
        addText(g, Point2(cx(k), hy), cc.header, cc.vertical ? 2.5 : 3.5, CM, cc.vertical ? PI / 2 : 0, cc.headerFit);
    }
    for (size_t li = 0; li < lines.size(); ++li) {
        const SpecLine& l = lines[li];
        const double yc = headerBottom - SPEC_ROW_H * double(li) - SPEC_ROW_H / 2;
        if (l.kind == SpecLine::Kind::Heading) {
            const std::string title = specSectionTitle(l.section);
            const double w = COLUMNS[C_NAME].width - 2;
            addText(g, Point2(cx(P_NAME), yc), title, SPEC_TEXT_H, CM, 0, w);
            if (auto tw = textWidth(title, SPEC_TEXT_H)) {
                const double ww = std::min(*tw, w);
                const double y = yc - SPEC_TEXT_H / 2 - SPEC_UNDERLINE_GAP;
                addLine(g, Point2(cx(P_NAME) - ww / 2, y), Point2(cx(P_NAME) + ww / 2, y), Weight::Thin);
            }
            continue;
        }
        if (l.kind != SpecLine::Kind::Item) continue;
        const SpecItem& it = c.items[size_t(l.item)];
        auto left = [&](size_t k, const std::string& t) {
            addText(g, Point2(lefts[k] + 1, yc), t, SPEC_TEXT_H, LM, 0, COLUMNS[PARTS_COLUMNS[k]].width - 2);
        };
        auto center = [&](size_t k, const std::string& t) { addText(g, Point2(cx(k), yc), t, SPEC_TEXT_H, CM, 0, COLUMNS[PARTS_COLUMNS[k]].width - 2); };
        if (l.first) {
            center(P_FORMAT, it.format);
            center(P_ZONE, it.zone);
            center(P_POS, it.position);
            left(P_DESIGNATION, it.designation);
        }
        left(P_NAME, l.name);
        if (l.first) center(P_QTY, it.quantity);
        left(P_NOTE, l.note);
    }
    for (size_t i = first; i < g.primitives.size(); ++i) g.primitives[i].role = role;
}

std::string contract::specPageId(int page) { return "page" + std::to_string(page + 1); }

int contract::specPageIndex(const std::string& id) {
    if (id.rfind("page", 0) != 0 || id.size() < 5 || id.size() > 12 || id[4] == '0') return -1;
    int n = 0;
    for (size_t i = 4; i < id.size(); ++i) {
        if (id[i] < '0' || id[i] > '9') return -1;
        n = n * 10 + (id[i] - '0');
    }
    return n - 1;
}

}
