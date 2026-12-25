// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "doc/doc_export.h"
#include "doc/variants.h"

#include <string>
#include <vector>

namespace construe::doc {

struct TableText {
    std::vector<std::string> header;
    std::vector<VariantRow> rows;
};
CONSTRUE_DOC_API std::string writeTableText(const TableText& t, char delimiter);
CONSTRUE_DOC_API Result<TableText> parseTableText(const std::string& text);

}
