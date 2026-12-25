// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "library/library_export.h"

#include <map>
#include <string>
#include <utility>
#include <vector>

namespace construe::library {

struct Catalog;

struct Translations {
    std::string language;
    std::map<std::string, std::string> texts;
};
CONSTRUE_LIBRARY_API std::vector<std::pair<std::string, std::string>> parseTranslations(const std::string& text);
CONSTRUE_LIBRARY_API Translations loadTranslations(const std::vector<std::string>& folders, const std::string& language,
                                                   const std::vector<std::string>& packageDirs = {});
CONSTRUE_LIBRARY_API std::vector<std::string> packageDirs(const Catalog& catalog);
CONSTRUE_LIBRARY_API const std::string& translate(const Translations& tr, const std::string& text);
CONSTRUE_LIBRARY_API std::string standardText(const std::string& code, const std::string& language);
CONSTRUE_LIBRARY_API std::vector<std::string> libraryLanguages(const std::vector<std::string>& folders,
                                                               const std::vector<std::string>& packageDirs = {});

inline constexpr const char* LIB_SECTION_USER_PARTS = "@user-parts";
inline constexpr const char* LIB_SECTION_USER_SOLUTIONS = "@user-solutions";
CONSTRUE_LIBRARY_API std::string defaultSectionKey(const std::string& text);
CONSTRUE_LIBRARY_API std::vector<std::string> defaultSectionNames(const std::string& key);
CONSTRUE_LIBRARY_API std::vector<std::string> migrateSection(std::vector<std::string> section);

}
