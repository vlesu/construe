// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "library/catalog.h"
#include "library/package.h"
#include "library/standards.h"
#include "library/texts.h"

#include <string>
#include <utility>
#include <vector>

namespace construe::library {

struct DefaultSection {
    const char* key;
    std::vector<const char*> names;
};
const std::vector<DefaultSection>& defaultSections();

inline constexpr const char* LIB_TITLE_PLACEHOLDER = "title";
std::string standardRowName(const std::string& row, const std::string& standard);
std::string designationRule(const Package& p);

RowMatch resolveSize(const CatalogItem& item, const std::string& size, const std::string& standard);

}
