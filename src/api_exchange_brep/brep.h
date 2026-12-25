// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_exchange_brep/api_exchange_brep_export.h"

#include "api/session_types.h"
#include "base_error/cancel.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "kernel/exchange.h"
#include "kernel/operation_params.h"
#include "library/standards.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace construe::api {
class Session;
}

namespace construe::api_exchange_brep {

using namespace construe::api;

struct StepImportOptions {
    double healTolerance = 0;
    bool dedupe = false;
    bool nameByFile = false;
    bool singlePart = false;
    bool library = false;
    library::StandardFilter libraryStandards;
};
struct StepImportReport {
    struct Body {
        std::string element;
        double tolerance = 0;
        bool healed = false;
        double healedTolerance = 0;
    };
    std::vector<Body> bodies;
    int sewnBodies = 0;
    int openFaces = 0;
    int libraryInstances = 0;
    int surfaceBodies = 0;
};

struct LibraryMatch {
    std::string package, row;
    kernel::Motion motion;
};

struct StepImportPrepared {
    struct Body {
        std::string brep;
        std::optional<StepImportReport::Body> heal;
    };
    kernel::StepModel model;
    std::vector<std::optional<Body>> bodies;
    std::string source;
    uint64_t revision = 0;
    bool dedupe = false;
    bool nameByFile = false;
    int single = -1;
    std::vector<std::optional<LibraryMatch>> library;
};

struct IgesExportOptions {
    std::string element;
    std::vector<std::string> items;
    std::string csys;
    bool instances = true, fasteners = true, frames = true;
};

struct ModelDefect {
    std::string body;
    std::string kind;
    Point3 at = Point3::Zero();
    std::vector<std::string> faces;
    Error error;
};

struct HealImportResult {
    bool healed = false;
    double toleranceBefore = 0, toleranceAfter = 0;
};

CONSTRUE_API_EXCHANGE_BREP_API bool isIgesPath(const std::string& path);

class CONSTRUE_API_EXCHANGE_BREP_API Brep {
public:
    explicit Brep(Session& s);

    Result<ExportId> exportStep(const std::string& path, const std::optional<std::string>& element = std::nullopt,
                                const std::string& csys = {});
    Result<ExportId> exportIges(const std::string& path, const IgesExportOptions& options);
    Result<ExportId> exportStepAsShown(const std::string& path, const std::optional<std::string>& element = std::nullopt,
                                       const std::string& csys = {});
    Result<ExportId> exportIgesAsShown(const std::string& path, const IgesExportOptions& options);
    Result<std::vector<std::string>> importStep(const std::string& path, const StepImportOptions& options = {},
                                                StepImportReport* report = nullptr);
    Result<StepImportPrepared> prepareImportStep(const std::string& path, const StepImportOptions& options = {},
                                                 const Cancel* cancel = nullptr) const;
    Result<std::vector<std::string>> applyImportStep(StepImportPrepared prepared, StepImportReport* report = nullptr);
    Result<std::vector<ModelDefect>> checkModel();
    Result<HealImportResult> healImport(const std::string& feature);

private:
    Result<ExportId> exportExchange(const std::string& path, const std::string& element, const std::string& csys,
                                    const std::vector<std::string>& items, bool instances, bool fasteners, bool frames,
                                    bool iges);

    Session* s_;
};

CONSTRUE_API_EXCHANGE_BREP_API Brep of(Session& s);
CONSTRUE_API_EXCHANGE_BREP_API const Brep of(const Session& s);

}
