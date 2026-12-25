// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_library/api_library_export.h"

#include "api/session_types.h"
#include "doc/types.h"
#include "library/catalog.h"
#include "regen/assembly_model.h"

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace construe::api {

class Session;

}

namespace construe::solutions {
struct Catalog;
}

namespace construe::api_library {

using namespace construe::api;

class CONSTRUE_API_LIBRARY_API Catalogs {
public:
    explicit Catalogs(Session& s);

    void setLibraryDirectories(std::vector<std::string> dirs);
    std::vector<std::string> libraryDirectories() const;
    static std::vector<std::string> defaultLibraryDirectories();
    void refreshLibrary();
    std::shared_ptr<const library::Catalog> libraryCatalog() const;
    std::shared_ptr<const solutions::Catalog> solutionCatalog() const;
    bool syncLibraryCuts(doc::Document& pd, const doc::Element& A, const regen::AssemblyState& st, const std::string& partFile,
                         const std::string& ownerFile, const std::function<bool(const Json&)>& ownedHere) const;
    void setLibraryLanguage(const std::string& language);
    const std::string& libraryLanguage() const;
    const std::string& libraryText(const std::string& text) const;
    std::string libraryStandardText(const std::string& code) const;
    void fillLibraryTitles(doc::LibraryPart& lp) const;
    static std::vector<std::string> librarySectionWithKey(std::vector<std::string> section);
    static const Json& holeTables();
    static const Json& threadTables();
    static const Json& splineTables();
    static std::vector<int> splineTeeth(double D, double m);
    static bool splineSizeInTable(double D, double m, int z);
    static const Json& materialLibrary();
    static Json documentMaterial(const Json& record);
    Json materialList(const std::string& query = {}, size_t offset = 0, size_t limit = 0) const;
    Status setPartMaterial(const std::string& element, const std::string& materialId);
    static const Json& sheetStock();
    static Json sheetBendDefaults(const std::string& materialId, double thickness);
    Result<Json> partStockInfo(const std::string& element) const;

private:
    Session* s_;
};

CONSTRUE_API_LIBRARY_API Catalogs of(Session& s);
CONSTRUE_API_LIBRARY_API const Catalogs of(const Session& s);

}
