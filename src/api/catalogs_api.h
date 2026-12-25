// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/session_types.h"
#include "base_json/json.h"
#include "doc/types.h"
#include "library/catalog.h"
#include "library/package.h"
#include "library/standards.h"
#include "library/texts.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "regen/assembly_model.h"
#include "base_geom/approx.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "kernel/operation_params.h"
#include "kernel/projection.h"
#include "kernel/shape.h"
#include "regen/names.h"
#include "kernel/history.h"
#include "kernel/kernel_fwd.h"
#include "sheet/sheet_fwd.h"
#include "sketch/projection.h"
#include "sketch/result.h"
#include "regen/part_model.h"
#include "solutions/solutions.h"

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

class SessionState;

class CatalogsApi {
public:
    explicit CatalogsApi(SessionState& s) : s_(s) {}

    void setLibraryDirectories(std::vector<std::string> dirs);
    std::vector<std::string> libraryDirectories() const;
    static std::vector<std::string> defaultLibraryDirectories();
    void refreshLibrary();
    std::shared_ptr<const library::Catalog> libraryCatalog() const;
    bool syncLibraryCuts(doc::Document& pd, const doc::Element& A, const regen::AssemblyState& st, const std::string& partFile,
                         const std::string& ownerFile, const std::function<bool(const Json&)>& ownedHere) const;
    void setLibraryLanguage(const std::string& language);
    const std::string& libraryLanguage() const;
    const std::string& libraryText(const std::string& text) const;
    std::string libraryStandardText(const std::string& code) const;
    static std::vector<std::string> librarySectionWithKey(std::vector<std::string> section);
    std::shared_ptr<const solutions::Catalog> solutionCatalog() const;
    static const Json& holeTables();
    static bool isToolFeature(doc::FeatureType t);
    static bool isPatternSource(doc::FeatureType t);
    static const Json& threadTables();
    static const Json& splineTables();
    static std::vector<int> splineTeeth(double D, double m);
    static bool splineSizeInTable(double D, double m, int z);
    static const Json& materialLibrary();
    static Json documentMaterial(const Json& record);
    static const Json& sheetStock();
    static Json sheetBendDefaults(const std::string& materialId, double thickness);
    Result<Json> partStockInfo(const std::string& element) const;

private:
    SessionState& s_;
};

}
