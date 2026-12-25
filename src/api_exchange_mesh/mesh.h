// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_exchange_mesh/api_exchange_mesh_export.h"

#include "api/session_types.h"
#include "base_error/cancel.h"
#include "base_error/error.h"
#include "io_mesh/exchange_report.h"
#include "io_mesh/mesh_files.h"
#include "kernel/tessellation.h"
#include "library/standards.h"
#include "printprep/prepare.h"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace construe::api {
class Session;
}

namespace construe::api_exchange_mesh {

using namespace construe::api;

struct MeshImportReport {
    struct Body {
        std::string element;
        bool fitted = false;
        int faces = 0;
        int triangles = 0;
        int meshFaces = 0;
        std::string reason;
    };
    std::vector<Body> bodies;
    std::string assembly;
};
struct MeshImportPrepared {
    struct Body {
        std::string name, brep;
        MeshImportReport::Body report;
    };
    std::vector<Body> bodies;
    struct Placement {
        int body = 0;
        std::array<double, 3> position{0, 0, 0};
        std::array<double, 4> rotation{1, 0, 0, 0};
        std::string package, row;
    };
    std::vector<Placement> instances;
    std::string stem;
    std::string source;
    uint64_t revision = 0;
};

struct MeshExportOptions {
    exchange::MeshFileFormat fileFormat = exchange::MeshFileFormat::Stl;
    exchange::StlFormat stlFormat = exchange::StlFormat::Binary;
    std::optional<double> chordalDeviation, angularDeviation;
    std::string element;
    std::vector<std::string> items;
    bool perPart = false;
    std::optional<printprep::Options> print;
    std::string csys;
    std::vector<std::string> faces;
    bool assembly = false;
    bool instances = true, fasteners = true, frames = true;
};

struct PrintReport {
    std::string name;
    std::vector<printprep::Change> changes;
    std::vector<Error> warnings;
};

class CONSTRUE_API_EXCHANGE_MESH_API Meshes {
public:
    explicit Meshes(Session& s);

    Result<ExportId> exportStl(const std::string& path, const exchange::StlOptions& options);
    Result<ExportId> exportMeshes(const std::string& path, const MeshExportOptions& options);
    Result<ExportId> exportMeshesAsShown(const std::string& path, const MeshExportOptions& options);
    Result<std::vector<exchange::MeshCheck>> meshReport(const MeshExportOptions& options);
    Result<std::vector<PrintReport>> printReport(const MeshExportOptions& options);
    kernel::TessParams stlDefaultTolerances() const;
    Result<MeshImportReport> importMesh(const std::string& path, const library::StandardFilter& libraryStandards = {});
    Result<MeshImportPrepared> prepareImportMesh(const std::string& path, const Cancel* cancel = nullptr,
                                                 double timeLimit = 0, const library::StandardFilter& libraryStandards = {}) const;
    Result<MeshImportReport> applyImportMesh(MeshImportPrepared prepared);

    Status cancelExport(const ExportId& id);
    std::optional<exchange::Report> exportReport(const ExportId& id) const;
    std::string exportFileName(const std::string& element, const std::string& sheet = {}) const;
    void syncBeforeExport();
    void setExportHoldForTest(bool hold);
    void setExportAfterRunHookForTest(std::function<void(const ExportId&)> hook);

private:
    Session* s_;
};

CONSTRUE_API_EXCHANGE_MESH_API Meshes of(Session& s);
CONSTRUE_API_EXCHANGE_MESH_API const Meshes of(const Session& s);

}
