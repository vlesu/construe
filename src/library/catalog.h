// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "base_json/json.h"
#include "library/library_export.h"
#include "library/package.h"
#include "library/texts.h"

#include <optional>
#include <string>
#include <vector>

namespace construe::library {

CONSTRUE_LIBRARY_API std::vector<std::string> defaultLibraryDirectories();

struct CatalogItem {
    Package package;
    std::string folder;
    std::string shadowedBy;
    std::vector<std::string> designations;
};
struct CONSTRUE_LIBRARY_API Catalog {
    std::vector<CatalogItem> items;
    std::vector<Error> problems;
    const CatalogItem* find(const std::string& id) const;
};
CONSTRUE_LIBRARY_API Catalog scan(const std::vector<std::string>& folders);

CONSTRUE_LIBRARY_API std::string normalizeSearch(const std::string& s);
CONSTRUE_LIBRARY_API std::vector<size_t> search(const Catalog& catalog, const std::string& query,
                                                const Translations* tr = nullptr);
CONSTRUE_LIBRARY_API std::optional<std::string> searchRow(const CatalogItem& item, const std::string& query);
CONSTRUE_LIBRARY_API std::optional<StandardRef> searchEquivalent(const CatalogItem& item, const std::string& query);

struct RowMatch {
    std::optional<std::string> row;
    std::vector<std::string> ambiguous, nearest;
};
CONSTRUE_LIBRARY_API RowMatch resolveRowName(const std::vector<std::string>& names, const std::string& size);
CONSTRUE_LIBRARY_API Result<std::string> copyRowFor(const CatalogItem& item, const std::string& size,
                                                    const std::string& standard);
CONSTRUE_LIBRARY_API Error rowMatchError(const RowMatch& m, const std::string& size);
struct StandardMatch {
    std::optional<std::string> value;
    std::vector<std::string> allowed;
};
CONSTRUE_LIBRARY_API StandardMatch resolveStandard(const doc::LibraryPart& copy, const std::string& standard);

inline constexpr size_t AGENT_LIST_LIMIT = 20;
CONSTRUE_LIBRARY_API std::string sectionPath(const Description& d);
CONSTRUE_LIBRARY_API Result<Json> agentSections(const Catalog& catalog, const std::string& section, size_t offset,
                                                size_t limit, const Translations* tr);
CONSTRUE_LIBRARY_API Json agentSearch(const Catalog& catalog, const std::string& query, const std::string& section,
                                      size_t offset, size_t limit, const Translations* tr);
CONSTRUE_LIBRARY_API Result<Json> agentElement(const Catalog& catalog, const std::string& id, size_t offset,
                                               size_t limit, const Translations* tr);

}
