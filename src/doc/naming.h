// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_json/json.h"
#include "doc/doc_export.h"
#include "doc/types.h"

#include <functional>
#include <map>
#include <set>
#include <string>

namespace construe::doc {

CONSTRUE_DOC_API std::string allocate(Document& doc, IdKind kind);
CONSTRUE_DOC_API std::string defaultFeatureName(const Element& element, FeatureType t);
CONSTRUE_DOC_API std::string defaultFeatureName(const Element& element, FeatureType t, const std::string& operation, const std::string& exclude = {});
CONSTRUE_DOC_API std::string defaultFeatureBaseKey(FeatureType t, const std::string& operation = {});
CONSTRUE_DOC_API std::string cutBaseKey(FeatureType t);
CONSTRUE_DOC_API std::string definitionNameOperation(const Json& definition);
CONSTRUE_DOC_API std::string defaultElementName(const Document& doc, const std::string& kind = "part");
CONSTRUE_DOC_API void setNameBases(std::map<std::string, std::string> table);
CONSTRUE_DOC_API std::string nameBase(const std::string& key);
CONSTRUE_DOC_API const std::map<std::string, std::string>& builtinNameBases();
CONSTRUE_DOC_API std::string nameBaseWithNumber(const std::string& key, int n);
enum class UniqueStyle { Space, Underscore, Paren };
CONSTRUE_DOC_API std::string uniqueName(const std::string& base, const std::function<bool(const std::string&)>& taken, UniqueStyle style = UniqueStyle::Space);
CONSTRUE_DOC_API std::string uniqueElementName(const Document& d, const std::string& base);
CONSTRUE_DOC_API std::string firstFreeName(const std::string& base, const std::set<std::string>& taken);
CONSTRUE_DOC_API std::string defaultSheetName(const Element& drawing);
CONSTRUE_DOC_API std::string defaultTableName(const Document& doc);
CONSTRUE_DOC_API std::string defaultViewName(const Element& drawing);

}
