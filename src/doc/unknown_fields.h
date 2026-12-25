// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_json/json.h"
#include "doc/doc_export.h"
#include "doc/model.h"

#include <cstddef>
#include <map>
#include <string>
#include <vector>

namespace construe::doc {

struct CONSTRUE_DOC_API UnknownFields {
    std::vector<UnknownField> own;
    std::map<std::string, UnknownFields> libraryDocuments;
    bool empty() const;
};

CONSTRUE_DOC_API bool keepsUnknownFields(const Json& documentTree);
CONSTRUE_DOC_API bool anyKeepsUnknownFields(const Json& documentTree);

CONSTRUE_DOC_API UnknownFields extractUnknownFields(Json& documentTree);

CONSTRUE_DOC_API void restoreUnknownFields(Json& tree, const std::vector<UnknownField>& fields);

}
