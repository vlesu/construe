// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_exchange_freecad/api_exchange_freecad_export.h"

#include "api/session_types.h"
#include "base_error/cancel.h"
#include "base_error/error.h"
#include "doc/model.h"
#include "fcstd/exchange.h"
#include "io_mesh/exchange_report.h"

#include <array>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace construe::api {
class Session;
}

namespace construe::api_exchange_freecad {

using namespace construe::api;

struct FcstdReport {
    exchange::Report entries;
};
struct FcstdInsert {
    std::string element, instance;
    exchange::Report entries;
};
struct FcstdPrepared {
    fcstd::ImportedDocument import;
    std::vector<std::pair<std::string, doc::Document>> writes;
    std::string mainPath;
};
struct FcstdExportPrepared {
    std::vector<std::pair<std::string, std::string>> files;
    exchange::Report report;
};
struct FcstdOpenOptions {
    bool linked = false;
};
struct FcstdLinkedFile {
    std::string file;
    std::string path;
    bool exists = false;
};

class CONSTRUE_API_EXCHANGE_FREECAD_API Freecad {
public:
    explicit Freecad(Session& s);

    Result<FcstdReport> openFcstd(const std::string& path, const FcstdOpenOptions& options = {});
    Result<FcstdPrepared> prepareOpenFcstd(const std::string& path, const Cancel* cancel = nullptr,
                                           const FcstdOpenOptions& options = {}) const;
    Result<FcstdReport> applyOpenFcstd(FcstdPrepared prepared);
    Result<std::vector<FcstdLinkedFile>> fcstdLinkedFiles(const std::string& path) const;
    Result<FcstdReport> exportFcstd(const std::string& path, const std::optional<std::string>& element = std::nullopt);
    Result<FcstdExportPrepared> prepareExportFcstd(const std::string& path,
                                                   const std::optional<std::string>& element = std::nullopt,
                                                   const Cancel* cancel = nullptr) const;
    Result<FcstdReport> applyExportFcstd(FcstdExportPrepared prepared);
    Result<std::vector<ElementSummary>> fcstdElements(const std::string& path) const;
    Result<FcstdInsert> insertFromFcstd(const std::string& path, const std::string& element,
                                        const std::optional<std::array<double, 3>>& position = std::nullopt);

private:
    Session* s_;
};

CONSTRUE_API_EXCHANGE_FREECAD_API Freecad of(Session& s);
CONSTRUE_API_EXCHANGE_FREECAD_API const Freecad of(const Session& s);

}
