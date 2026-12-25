// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/api_export.h"

#include "base_error/error.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/unknown_fields.h"

#include <string>
#include <vector>

namespace construe::api {

struct VariableRename {
    std::string from, to;
    bool operator==(const VariableRename&) const = default;
};

CONSTRUE_API_API std::vector<VariableRename> migrateReservedNames(doc::Document& d);

CONSTRUE_API_API doc::Document migrateLoaded(doc::Document d, std::vector<VariableRename>* renamed = nullptr);
CONSTRUE_API_API Result<doc::Document> readDocument(const std::string& path, std::vector<VariableRename>* renamed = nullptr);
CONSTRUE_API_API Result<doc::Document> readDocumentData(const Json& j, std::vector<VariableRename>* renamed = nullptr);

}
