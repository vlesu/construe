// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_library/catalogs.h"

#include "api/theme_host.h"
#include "api_catalog/client.h"
#include "doc/model.h"
#include "library/catalog.h"
#include "library/texts.h"
#include "regen/sheet_part.h"
#include "regen/results.h"
#include "regen/tables.h"

#include <utility>

namespace construe::api_library {

Catalogs::Catalogs(Session& s) : s_(&s) {}

Catalogs of(Session& s) {
    return Catalogs(s);
}

const Catalogs of(const Session& s) {
    return Catalogs(const_cast<Session&>(s));
}

void Catalogs::setLibraryDirectories(std::vector<std::string> dirs) {
    api::ThemeHost(*s_).setLibraryDirectories(std::move(dirs));
}

std::vector<std::string> Catalogs::libraryDirectories() const {
    return api::ThemeHost(*s_).libraryDirectories();
}

std::vector<std::string> Catalogs::defaultLibraryDirectories() {
    return library::defaultLibraryDirectories();
}

void Catalogs::refreshLibrary() {
    api::ThemeHost(*s_).refreshLibrary();
}

std::shared_ptr<const library::Catalog> Catalogs::libraryCatalog() const {
    return api::ThemeHost(*s_).libraryCatalog();
}

std::shared_ptr<const solutions::Catalog> Catalogs::solutionCatalog() const {
    return api::ThemeHost(*s_).solutionCatalog();
}

bool Catalogs::syncLibraryCuts(doc::Document& pd, const doc::Element& A, const regen::AssemblyState& st, const std::string& partFile,
                               const std::string& ownerFile, const std::function<bool(const Json&)>& ownedHere) const {
    return api::ThemeHost(*s_).syncLibraryCuts(pd, A, st, partFile, ownerFile, ownedHere);
}

void Catalogs::setLibraryLanguage(const std::string& language) {
    api::ThemeHost(*s_).setLibraryLanguage(language);
}

const std::string& Catalogs::libraryLanguage() const {
    return api::ThemeHost(*s_).libraryLanguage();
}

const std::string& Catalogs::libraryText(const std::string& text) const {
    return api::ThemeHost(*s_).libraryText(text);
}

std::string Catalogs::libraryStandardText(const std::string& code) const {
    return library::standardText(code, libraryLanguage());
}

void Catalogs::fillLibraryTitles(doc::LibraryPart& lp) const {
    api::ThemeHost(*s_).fillLibraryTitles(lp);
}

std::vector<std::string> Catalogs::librarySectionWithKey(std::vector<std::string> section) {
    return library::migrateSection(std::move(section));
}

const Json& Catalogs::holeTables() {
    return regen::holeTables();
}

const Json& Catalogs::threadTables() {
    return regen::threadTables();
}

const Json& Catalogs::splineTables() {
    return regen::splineTables();
}

std::vector<int> Catalogs::splineTeeth(double D, double m) {
    return regen::splineTeeth(D, m);
}

bool Catalogs::splineSizeInTable(double D, double m, int z) {
    return regen::splineSizeInTable(D, m, z);
}

const Json& Catalogs::materialLibrary() {
    return regen::materialLibrary();
}

Json Catalogs::documentMaterial(const Json& record) {
    Json m = record;
    m.erase("standard");
    m.erase("analogs");
    m.erase("approximate");
    return m;
}

Json Catalogs::materialList(const std::string& query, size_t offset, size_t limit) const {
    if (limit == 0 || limit > library::AGENT_LIST_LIMIT) limit = library::AGENT_LIST_LIMIT;
    const std::string q = library::normalizeSearch(query);
    Json items = Json::array();
    size_t total = 0;
    for (const auto& m : materialLibrary()["materials"]) {
        const std::string name = m.value("name", std::string()), standard = m.value("standard", std::string());
        if (!q.empty() && library::normalizeSearch(name).find(q) == std::string::npos && library::normalizeSearch(standard).find(q) == std::string::npos)
            continue;
        if (total++ < offset || items.size() >= limit) continue;
        items.push_back({{"id", m["id"]},
                         {"name", name},
                         {"standard", standard},
                         {"density", m["density"]},
                         {"youngModulus", m["youngModulus"]},
                         {"poisson", m["poisson"]},
                         {"yieldStrength", m.value("yieldStrength", Json())},
                         {"tensileStrength", m["tensileStrength"]},
                         {"hatch", m.value("hatch", std::string("metal"))}});
        if (m.contains("shrinkage")) items.back()["shrinkage"] = m["shrinkage"];
    }
    return {{"total", total},
            {"offset", offset},
            {"units", {{"density", "kg/m3"}, {"youngModulus", "MPa"}, {"yieldStrength", "MPa"}, {"tensileStrength", "MPa"}}},
            {"items", items}};
}

Status Catalogs::setPartMaterial(const std::string& element, const std::string& materialId) {
    const Json* record = nullptr;
    for (const auto& m : materialLibrary()["materials"])
        if (m.value("id", std::string()) == materialId) record = &m;
    if (!record) return Error("API_NOT_FOUND").with("id", materialId);
    const Json answer = api_catalog::call(*s_, "elements.setElementProperties", {{"id", element}, {"props", {{"material", documentMaterial(*record)}}}});
    if (answer.contains("error")) {
        if (auto e = api_catalog::errorFromJson(answer["error"])) return *e;
        return Error("API_INVALID_ARGUMENT").with("name", "material");
    }
    return okStatus();
}

const Json& Catalogs::sheetStock() {
    return regen::sheetStockTable();
}

Json Catalogs::sheetBendDefaults(const std::string& materialId, double thickness) {
    const auto d = regen::sheetBendDefaults(materialId, thickness);
    return Json{{"radius", d.radius}, {"kFactor", d.kFactor}};
}

Result<Json> Catalogs::partStockInfo(const std::string& element) const {
    const auto d = api::ThemeHost(*s_).document();
    const int i = d->elementIndex(element);
    if (i < 0 || d->elements()[size_t(i)].kind() != "part") return Error("API_NOT_FOUND").with("id", element);
    const doc::Element& el = d->elements()[size_t(i)];
    Json out{{"designation", ""}, {"inStock", false}};
    api::ThemeHost h(*s_);
    std::optional<double> t;
    if (auto snapshot = h.exportDocument(element))
        if (auto r = h.elementResult(*snapshot); r && *r && (*r)->final) t = regen::sheetThicknessOf(*(*r)->final);
    if (!t) return out;
    const double T = *t;
    out["thickness"] = T;
    const Json stock = el.sheetStock() ? *el.sheetStock() : Json();
    out["inStock"] = regen::sheetStockThickness(stock, T);
    out["designation"] = regen::sheetStockDesignation(stock, T, el.material() ? *el.material() : Json());
    return out;
}

}
