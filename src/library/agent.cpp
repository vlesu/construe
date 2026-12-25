// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "library/library.h"

#include "doc/model.h"

#include <algorithm>
#include <cctype>
#include <map>

namespace construe::library {

namespace {

const char* const SECTION_SEP = " / ";

bool effective(const CatalogItem& it) { return it.shadowedBy.empty(); }

std::vector<std::string> sectionOf(const Description& d, const Translations* tr) {
    std::vector<std::string> out;
    for (const auto& s : d.section) out.push_back(tr ? translate(*tr, s) : s);
    return out;
}

std::string joinPath(const std::vector<std::string>& parts, size_t n) {
    std::string out;
    for (size_t i = 0; i < n && i < parts.size(); ++i) out += (i ? SECTION_SEP : "") + parts[i];
    return out;
}

std::vector<std::string> splitPath(const std::string& path) {
    std::vector<std::string> out;
    size_t p = 0;
    while (!path.empty()) {
        const size_t q = path.find(SECTION_SEP, p);
        out.push_back(path.substr(p, q == std::string::npos ? std::string::npos : q - p));
        if (q == std::string::npos) break;
        p = q + std::string(SECTION_SEP).size();
    }
    return out;
}

bool inSection(const std::vector<std::string>& item, const std::vector<std::string>& section) {
    if (item.size() < section.size()) return false;
    for (size_t i = 0; i < section.size(); ++i)
        if (normalizeSearch(item[i]) != normalizeSearch(section[i])) return false;
    return true;
}

size_t clampLimit(size_t limit) { return limit == 0 || limit > AGENT_LIST_LIMIT ? AGENT_LIST_LIMIT : limit; }

std::string mainStandard(const Description& d) { return d.standards.empty() ? std::string() : d.standards.front().full(); }

Json record(const CatalogItem& it, const std::string& query, const Translations* tr) {
    const Description& d = it.package.description;
    Json r{{"id", d.id},
                {"title", tr ? translate(*tr, d.title) : d.title},
                {"standard", mainStandard(d)},
                {"section", joinPath(sectionOf(d, tr), d.section.size())},
                {"kind", d.kind},
                {"rowsCount", it.package.sizes.rows.size()}};
    if (!query.empty())
        if (auto row = searchRow(it, query)) r["matchedRow"] = *row;
    return r;
}

std::pair<std::string, int> codeYear(const std::string& s) {
    std::string code = s;
    int year = 0;
    const size_t dash = s.find_last_of('-');
    if (dash != std::string::npos) {
        const std::string tail = s.substr(dash + 1);
        const bool digits = !tail.empty() && std::all_of(tail.begin(), tail.end(), [](char c) { return c >= '0' && c <= '9'; });
        if (digits && (tail.size() == 2 || tail.size() == 4)) {
            year = std::stoi(tail);
            if (tail.size() == 2) year += 1900;
            code = s.substr(0, dash);
        }
    }
    return {normalizeSearch(code), year};
}

bool sameStandard(const std::string& asked, const std::string& known) {
    const auto [ac, ay] = codeYear(asked);
    const auto [kc, ky] = codeYear(known);
    return !ac.empty() && ac == kc && ay == ky;
}

size_t commonPrefix(const std::string& a, const std::string& b) {
    size_t n = 0;
    while (n < a.size() && n < b.size() && a[n] == b[n]) ++n;
    return n;
}

std::vector<std::string> nearestNames(const std::vector<std::string>& names, const std::string& want) {
    std::vector<std::pair<size_t, size_t>> rank;
    for (size_t i = 0; i < names.size(); ++i) {
        const std::string n = normalizeSearch(names[i]);
        const bool contains = !want.empty() && n.find(want) != std::string::npos;
        rank.push_back({contains ? 0 : 1000000 - commonPrefix(n, want), i});
    }
    std::stable_sort(rank.begin(), rank.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<std::string> out;
    for (size_t k = 0; k < rank.size() && out.size() < AGENT_LIST_LIMIT; ++k) out.push_back(names[rank[k].second]);
    return out;
}

}

std::string sectionPath(const Description& d) { return joinPath(d.section, d.section.size()); }

RowMatch resolveSize(const CatalogItem& item, const std::string& size, const std::string& standard) {
    const Package& p = item.package;
    const Package::StandardTable* t = standardTable(p, standard);
    const auto& rows = t ? t->sizes.rows : p.sizes.rows;
    RowMatch out;
    for (const auto& r : rows)
        if (r.name == size) {
            out.row = r.name;
            return out;
        }
    const std::string want = normalizeSearch(size);
    const int iso = p.sizes.column(LIB_ISO_COLUMN);
    std::vector<std::string> names;
    for (size_t i = 0; i < rows.size(); ++i) {
        std::vector<std::string> texts{normalizeSearch(rows[i].name)};
        if (!t) {
            if (iso >= 0) texts.push_back(normalizeSearch(rows[i].values[size_t(iso)]));
            if (i < item.designations.size()) texts.push_back(normalizeSearch(item.designations[i]));
        }
        if (!want.empty() && std::find(texts.begin(), texts.end(), want) != texts.end()) out.ambiguous.push_back(rows[i].name);
        names.push_back(rows[i].name);
    }
    if (out.ambiguous.size() == 1) {
        out.row = out.ambiguous.front();
        out.ambiguous.clear();
        return out;
    }
    if (!out.ambiguous.empty()) return out;
    out.nearest = nearestNames(names, want);
    return out;
}

RowMatch resolveRowName(const std::vector<std::string>& names, const std::string& size) {
    RowMatch out;
    if (std::find(names.begin(), names.end(), size) != names.end()) {
        out.row = size;
        return out;
    }
    const std::string want = normalizeSearch(size);
    for (const auto& n : names)
        if (!want.empty() && normalizeSearch(n) == want) out.ambiguous.push_back(n);
    if (out.ambiguous.size() == 1) {
        out.row = out.ambiguous.front();
        out.ambiguous.clear();
    } else if (out.ambiguous.empty()) {
        out.nearest = nearestNames(names, want);
    }
    return out;
}

Error rowMatchError(const RowMatch& m, const std::string& size) {
    if (!m.ambiguous.empty()) return Error("API_AMBIGUOUS").with("name", std::string("size")).with("rows", m.ambiguous);
    return Error("API_NOT_FOUND").with("id", size).with("nearest", m.nearest);
}

Result<std::string> copyRowFor(const CatalogItem& item, const std::string& size, const std::string& standard) {
    const RowMatch m = resolveSize(item, size, standard);
    if (!m.row) return rowMatchError(m, size);
    auto row = copyRowOf(item.package, *m.row, standard);
    if (!row) return Error("API_NOT_FOUND").with("id", size);
    return *row;
}

StandardMatch resolveStandard(const doc::LibraryPart& copy, const std::string& standard) {
    StandardMatch out;
    if (!copy.standard.empty()) out.allowed.push_back(copy.standard);
    for (const auto& d : copy.designations) out.allowed.push_back(d.standard);
    if (standard.empty() || (!copy.standard.empty() && sameStandard(standard, copy.standard))) {
        out.value = std::string();
        return out;
    }
    for (const auto& d : copy.designations)
        if (d.standard == standard || sameStandard(standard, d.standard)) {
            out.value = d.standard;
            return out;
        }
    return out;
}

Result<Json> agentSections(const Catalog& catalog, const std::string& section, size_t offset, size_t limit, const Translations* tr) {
    const std::vector<std::string> at = splitPath(section);
    struct Node {
        std::string name, path;
        size_t count = 0;
        std::vector<std::string> children;
    };
    std::vector<Node> nodes;
    bool exists = at.empty();
    for (const auto& it : catalog.items) {
        if (!effective(it)) continue;
        const auto s = sectionOf(it.package.description, tr);
        if (!inSection(s, at)) continue;
        exists = true;
        if (s.size() <= at.size()) continue;
        const std::string name = s[at.size()];
        auto n = std::find_if(nodes.begin(), nodes.end(), [&](const Node& x) { return normalizeSearch(x.name) == normalizeSearch(name); });
        if (n == nodes.end()) {
            nodes.push_back({name, joinPath(s, at.size() + 1), 0, {}});
            n = nodes.end() - 1;
        }
        ++n->count;
        if (s.size() > at.size() + 1) {
            const std::string child = normalizeSearch(s[at.size() + 1]);
            if (std::find(n->children.begin(), n->children.end(), child) == n->children.end()) n->children.push_back(child);
        }
    }
    if (!exists) return Error("API_NOT_FOUND").with("id", section);
    Json list = Json::array();
    const size_t lim = clampLimit(limit);
    for (size_t i = offset; i < nodes.size() && i < offset + lim; ++i)
        list.push_back({{"name", nodes[i].name}, {"path", nodes[i].path}, {"count", nodes[i].count}, {"sections", nodes[i].children.size()}});
    return Json{{"total", nodes.size()}, {"offset", offset}, {"sections", list}};
}

Json agentSearch(const Catalog& catalog, const std::string& query, const std::string& section, size_t offset, size_t limit,
                      const Translations* tr) {
    const std::vector<std::string> at = splitPath(section);
    std::vector<size_t> found;
    for (size_t i : search(catalog, query, tr)) {
        const CatalogItem& it = catalog.items[i];
        if (effective(it) && inSection(sectionOf(it.package.description, tr), at)) found.push_back(i);
    }
    if (found.size() > AGENT_LIST_LIMIT) {
        std::vector<std::pair<std::string, size_t>> cats;
        for (size_t i : found) {
            const auto s = sectionOf(catalog.items[i].package.description, tr);
            const std::string path = joinPath(s, std::min(s.size(), at.size() + 1));
            auto c = std::find_if(cats.begin(), cats.end(), [&](const auto& x) { return x.first == path; });
            if (c == cats.end()) cats.push_back({path, 1});
            else ++c->second;
        }
        if (cats.size() > 1) {
            Json list = Json::array();
            for (const auto& [path, n] : cats) {
                const auto parts = splitPath(path);
                list.push_back({{"name", parts.empty() ? std::string() : parts.back()}, {"path", path}, {"count", n}});
            }
            return Json{{"total", found.size()}, {"categories", list}};
        }
    }
    Json items = Json::array();
    const size_t lim = clampLimit(limit);
    for (size_t k = offset; k < found.size() && k < offset + lim; ++k) items.push_back(record(catalog.items[found[k]], query, tr));
    return Json{{"total", found.size()}, {"offset", offset}, {"items", items}};
}

Result<Json> agentElement(const Catalog& catalog, const std::string& id, size_t offset, size_t limit, const Translations* tr) {
    const CatalogItem* it = catalog.find(id);
    if (!it) return Error("API_NOT_FOUND").with("id", id);
    const Package& p = it->package;
    const Description& d = p.description;
    Json out = record(*it, {}, tr);
    Json source = Json::array();
    for (const auto& s : d.source) source.push_back({{"standard", s.standard}, {"table", s.table}, {"note", s.note}});
    out["description"] = source;
    Json params = Json::array();
    for (const auto& v : p.templateDoc->variables()) {
        Json x{{"name", v.name}};
        if (v.comment && !v.comment->empty()) x["help"] = *v.comment;
        if (p.sizes.column(v.name) >= 0) x["column"] = true;
        params.push_back(x);
    }
    out["parameters"] = params;
    out["columns"] = p.sizes.columns;
    Json options = Json::array();
    for (const auto& o : d.options) {
        Json values = Json::array();
        for (const auto& v : o.values) values.push_back({{"value", v.value}, {"label", v.label}});
        options.push_back({{"variable", o.variable}, {"title", o.title}, {"values", values}});
    }
    out["options"] = options;
    Json attachments = Json::array();
    for (const auto& a : d.attachments) attachments.push_back(a.name);
    out["attachments"] = attachments;
    Json standards = Json::array();
    for (const auto& s : d.standards) standards.push_back(s.full());
    out["designations"] = standards;
    Json rows = Json::array();
    const size_t lim = clampLimit(limit);
    for (size_t r = offset; r < p.sizes.rows.size() && r < offset + lim; ++r) {
        const SizeRow& row = p.sizes.rows[r];
        Json x{{"name", row.name}, {"designation", r < it->designations.size() ? it->designations[r] : std::string()}, {"values", row.values}};
        Json unavailable = Json::object();
        for (const auto& o : d.options)
            for (const auto& v : o.values)
                if (!optionAvailable(p, row.name, v)) unavailable[o.variable].push_back(v.value);
        if (!unavailable.empty()) x["unavailable"] = unavailable;
        rows.push_back(x);
    }
    out["offset"] = offset;
    out["rows"] = rows;
    return out;
}

}
