// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api/catalogs_api.h"

#include "api/session_state.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/unknown_fields.h"
#include "regen/sheet_part.h"
#include "base_json/json.h"
#include "regen/tables.h"

#include <utility>

namespace construe::api {

void CatalogsApi::setLibraryDirectories(std::vector<std::string> dirs) {
    return s_.setLibraryDirectories(std::move(dirs));
}

std::vector<std::string> CatalogsApi::libraryDirectories() const {
    return std::as_const(s_).libraryDirectories();
}

std::vector<std::string> CatalogsApi::defaultLibraryDirectories() {
    return SessionState::defaultLibraryDirectories();
}

void CatalogsApi::refreshLibrary() {
    return s_.refreshLibrary();
}

std::shared_ptr<const library::Catalog> CatalogsApi::libraryCatalog() const {
    return std::as_const(s_).libraryCatalog();
}

bool CatalogsApi::syncLibraryCuts(doc::Document& pd, const doc::Element& A, const regen::AssemblyState& st,
                                  const std::string& partFile, const std::string& ownerFile,
                                  const std::function<bool(const Json&)>& ownedHere) const {
    return std::as_const(s_).syncLibraryCuts(pd, A, st, partFile, ownerFile, ownedHere);
}

void CatalogsApi::setLibraryLanguage(const std::string& language) {
    return s_.setLibraryLanguage(language);
}

const std::string& CatalogsApi::libraryLanguage() const {
    return std::as_const(s_).libraryLanguage();
}

const std::string& CatalogsApi::libraryText(const std::string& text) const {
    return std::as_const(s_).libraryText(text);
}

std::string CatalogsApi::libraryStandardText(const std::string& code) const {
    return std::as_const(s_).libraryStandardText(code);
}

std::shared_ptr<const solutions::Catalog> CatalogsApi::solutionCatalog() const {
    return std::as_const(s_).solutionCatalog();
}

const Json& CatalogsApi::holeTables() {
    return SessionState::holeTables();
}

bool CatalogsApi::isToolFeature(doc::FeatureType t) {
    return SessionState::isToolFeature(std::move(t));
}

bool CatalogsApi::isPatternSource(doc::FeatureType t) {
    return SessionState::isPatternSource(std::move(t));
}

const Json& CatalogsApi::threadTables() {
    return SessionState::threadTables();
}

const Json& CatalogsApi::splineTables() {
    return regen::splineTables();
}

std::vector<int> CatalogsApi::splineTeeth(double D, double m) {
    return regen::splineTeeth(D, m);
}

bool CatalogsApi::splineSizeInTable(double D, double m, int z) {
    return regen::splineSizeInTable(D, m, z);
}

std::vector<std::string> CatalogsApi::librarySectionWithKey(std::vector<std::string> section) {
    return library::migrateSection(std::move(section));
}

const Json& CatalogsApi::materialLibrary() {
    return SessionState::materialLibrary();
}

Json CatalogsApi::documentMaterial(const Json& record) {
    return SessionState::documentMaterial(record);
}

const Json& CatalogsApi::sheetStock() { return regen::sheetStockTable(); }

Json CatalogsApi::sheetBendDefaults(const std::string& materialId, double thickness) {
    const auto d = regen::sheetBendDefaults(materialId, thickness);
    return Json{{"radius", d.radius}, {"kFactor", d.kFactor}};
}

Result<Json> CatalogsApi::partStockInfo(const std::string& element) const {
    const auto d = s_.document().document;
    const int i = d->elementIndex(element);
    if (i < 0 || d->elements()[size_t(i)].kind() != "part") return Error("API_NOT_FOUND").with("id", element);
    const doc::Element& el = d->elements()[size_t(i)];
    Json out{{"designation", ""}, {"inStock", false}};
    auto st = s_.viewModelStateNow("", element, false);
    const auto t = st && *st ? regen::sheetThicknessOf(**st) : std::nullopt;
    if (!t) return out;
    const double T = *t;
    out["thickness"] = T;
    const Json stock = el.sheetStock() ? *el.sheetStock() : Json();
    out["inStock"] = regen::sheetStockThickness(stock, T);
    out["designation"] = regen::sheetStockDesignation(stock, T, el.material() ? *el.material() : Json());
    return out;
}

}
