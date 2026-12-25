// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "doc/doc_export.h"
#include "doc/types.h"

#include <string>

namespace construe::doc {

CONSTRUE_DOC_API std::string libraryRowIso(const LibraryPart& lp, const std::string& row);
CONSTRUE_DOC_API bool libraryStandardFits(const LibraryPart& lp, const std::string& standard, const std::string& row);
CONSTRUE_DOC_API std::string libraryInstanceRow(const LibraryPart& lp, const Instance& in);
CONSTRUE_DOC_API const std::string& libraryInstanceRule(const LibraryPart& lp, const Instance& in);

}
