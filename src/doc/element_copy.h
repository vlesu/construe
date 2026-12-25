// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "base_json/json.h"
#include "doc/doc_export.h"
#include "doc/model.h"

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace construe::doc {

struct CopyOptions {
    std::vector<std::string> roots;
    bool copyDependencies = true;
    bool sameDocument = false;
    std::string sourceLink;
    std::function<std::optional<std::string>(const std::string&)> rebase;
    bool dedupeRoots = false;
    std::vector<std::string> usedIds;
    std::function<std::optional<std::vector<FrozenInstance>>(const Document& source, const Element& part)> snapshot;
    std::function<void(std::string& text, ExprDim dim, const Document& from, const Document& to)> convertUnits;
};

struct CopyResult {
    Document document;
    std::vector<std::string> roots;
    std::map<std::string, std::string> ids;
    std::map<std::string, std::string> names;
};

CONSTRUE_DOC_API Result<CopyResult> copyElements(const Document& target, const Document& source, const CopyOptions& options);

CONSTRUE_DOC_API std::string rewriteReference(const std::string& s, const Document& source, const std::string& owner, const CopyResult& r);

CONSTRUE_DOC_API void rewritePrefixed(Json& j, const std::string& prefix, const std::function<std::string(const std::string&)>& fn);

CONSTRUE_DOC_API std::vector<std::string> elementDependencies(const Document& d, const std::string& elementId);

CONSTRUE_DOC_API std::vector<std::string> allDependencies(const Document& d, const std::string& elementId);

}
