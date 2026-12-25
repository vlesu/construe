// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/cancel.h"
#include "base_error/error.h"
#include "doc/types.h"
#include "fcstd/import.h"
#include "kernel/kernel_fwd.h"
#include "regen/assembly_model.h"

#include <array>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace construe::fcstd {

struct ExportOptions {
    std::string element;
    const regen::LinkMap* links = nullptr;
    std::string selfPath;
    std::function<std::optional<std::pair<std::string, std::string>>(const std::string& refFile, const std::string& element)> externalObject;
    const Cancel* cancel = nullptr;
};

struct ExportedSketch {
    std::string feature;
    std::string object;
    int dof = -1;
    std::map<std::string, int> constraints;
};

struct ExportedLink {
    std::string object;
    std::array<double, 7> placement;
    bool fixed = false;
    bool determined = false;
};
struct ExportedAssembly {
    std::string element, object;
    std::vector<ExportedLink> links;
};

struct ExportResult {
    std::string bytes;
    std::vector<ReportEntry> report;
    std::vector<ExportedSketch> sketches;
    std::map<std::string, std::pair<double, double>> bodies;
    std::vector<ExportedAssembly> assemblies;
    std::map<std::string, std::string> objectOfElement;
};

Result<ExportResult> exportDocument(const doc::Document& d, const kernel::Kernel& k, const ExportOptions& options = {});

}
