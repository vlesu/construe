// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "io_mesh/io_mesh_export.h"

#include <string>
#include <vector>

namespace construe::exchange {

enum class ReportKind { Transferred, Approximate, BaseBody, Skipped };

CONSTRUE_IO_MESH_API const char* reportKindName(ReportKind kind);

struct ReportEntry {
    std::string object;
    std::string label;
    std::string type;
    ReportKind kind = ReportKind::Transferred;
    std::vector<std::string> reasons;
    std::string feature;
};

using Report = std::vector<ReportEntry>;

}
