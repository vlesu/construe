// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "doc/model.h"
#include "fcstd/constants.h"
#include "fcstd/fcstd.h"
#include "io_mesh/exchange_report.h"
#include "kernel/kernel_fwd.h"

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace construe::fcstd {

using ReportKind = exchange::ReportKind;
using ReportEntry = exchange::ReportEntry;
using exchange::reportKindName;

struct ImportResult {
    doc::Document document;
    std::vector<ReportEntry> report;
    std::map<std::string, std::string> elementOf;
};

struct LinkedElement {
    std::string file;
    std::string element;
    bool solid = false;
    Placement placement;
};
struct ImportOptions {
    std::function<std::optional<LinkedElement>(const std::string& file, const std::string& object)> resolveLink;
    std::function<std::optional<std::pair<const FcDocument*, const doc::Document*>>(const std::string& file)> linkedSource;
};

std::vector<std::string> linkedFiles(const FcDocument& fc);

Result<ImportResult> importDocument(const FcDocument& fc, const kernel::Kernel& k, const ImportOptions& options = {});

Result<ImportResult> importFcstd(const std::string& bytes, const kernel::Kernel& k);

}
