// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/cancel.h"
#include "base_error/error.h"
#include "doc/model.h"
#include "fcstd/fcstd_export.h"
#include "fcstd/file.h"
#include "io_mesh/exchange_report.h"
#include "kernel/kernel_fwd.h"
#include "regen/assembly_model.h"

#include <array>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace construe::fcstd {

inline constexpr const char* FREECAD_DEFAULT_MATERIAL_UUID = "7f9fd73b-50c9-41d8-b7b2-575a030c1eeb";

struct ResolvedLink {
    std::string file;
    std::string element;
    bool solid = false;
    FcPlacement placement;
};
using LinkResolver = std::function<std::optional<ResolvedLink>(const std::string& file, const std::string& object)>;

struct ImportParams {
    LinkResolver resolveLink;
};

struct ImportedDocument {
    doc::Document document;
    exchange::Report report;
    std::map<std::string, std::string> elementOf;
};

CONSTRUE_FCSTD_API Result<ImportedDocument> importFile(const FcstdFile& file, const kernel::Kernel& kernel,
                                                       const ImportParams& params = {});
struct LinkedSource {
    const FcstdFile* file = nullptr;
    const doc::Document* document = nullptr;
};
using LinkSourceResolver = std::function<std::optional<LinkedSource>(const std::string& file)>;
CONSTRUE_FCSTD_API Result<ImportedDocument> importFileLinked(const FcstdFile& file, const kernel::Kernel& kernel,
                                                             const ImportParams& params, const LinkSourceResolver& sources);
CONSTRUE_FCSTD_API Result<ImportedDocument> importBytes(const std::string& bytes, const kernel::Kernel& kernel);

using ExternalObject =
    std::function<std::optional<std::pair<std::string, std::string>>(const std::string& refFile, const std::string& element)>;

struct ExportParams {
    std::string element;
    const regen::LinkMap* links = nullptr;
    std::string selfPath;
    ExternalObject externalObject;
    const Cancel* cancel = nullptr;
};

struct ExportedSketchInfo {
    std::string feature;
    std::string object;
    int dof = -1;
    std::map<std::string, int> constraints;
};

struct ExportedLinkInfo {
    std::string object;
    std::array<double, 7> placement{};
    bool fixed = false;
    bool determined = false;
};

struct ExportedAssemblyInfo {
    std::string element;
    std::string object;
    std::vector<ExportedLinkInfo> links;
};

struct ExportedDocument {
    std::string bytes;
    exchange::Report report;
    std::vector<ExportedSketchInfo> sketches;
    std::map<std::string, std::pair<double, double>> bodies;
    std::vector<ExportedAssemblyInfo> assemblies;
    std::map<std::string, std::string> objectOfElement;
};

CONSTRUE_FCSTD_API Result<ExportedDocument> exportFile(const doc::Document& document, const kernel::Kernel& kernel,
                                                       const ExportParams& params = {});

}
