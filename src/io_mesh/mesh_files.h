// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "appearance/look.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "io_mesh/body_mesh.h"
#include "io_mesh/io_mesh_export.h"
#include "kernel/tessellation.h"

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace construe::exchange {

enum class StlFormat { Binary, Ascii };

struct StlOptions {
    StlFormat format = StlFormat::Binary;
    std::optional<double> chordalDeviation;
    std::optional<double> angularDeviation;
    bool allBodies = true;
    std::vector<std::string> bodies;
};

CONSTRUE_IO_MESH_API Status validateOptions(const StlOptions& options);
CONSTRUE_IO_MESH_API kernel::TessParams tessParams(const StlOptions& options, const BBox3& bodiesBBox);
CONSTRUE_IO_MESH_API Result<std::string> stlBytes(const std::vector<BodyMesh>& meshes, StlFormat format);
CONSTRUE_IO_MESH_API Status writeStl(const std::string& path, const std::vector<BodyMesh>& meshes, StlFormat format);

struct ExportMesh {
    std::string name;
    BodyMesh mesh;
    std::array<double, 9> rotation{1, 0, 0, 0, 1, 0, 0, 0, 1};
    std::array<double, 3> translation{0, 0, 0};
    std::optional<std::string> color;
    std::map<std::string, std::string> faceColors;
    std::shared_ptr<const appearance::Looks> looks;
    int look = -1;
};

enum class MeshFileFormat { Stl, ThreeMf, Obj, Gltf };

struct MeshFileOptions {
    MeshFileFormat fileFormat = MeshFileFormat::Stl;
    StlFormat stlFormat = StlFormat::Binary;
    std::string mtlName = "model.mtl";
    bool assembly = false;
    std::string assemblyName = "assembly";
};

CONSTRUE_IO_MESH_API Result<std::string> meshFileBytes(const std::vector<ExportMesh>& meshes, const MeshFileOptions& options);
CONSTRUE_IO_MESH_API Status writeMeshFile(const std::string& path, const std::vector<ExportMesh>& meshes,
                                     const MeshFileOptions& options);

struct CONSTRUE_IO_MESH_API MeshCheck {
    std::string name;
    uint32_t triangles = 0;
    uint32_t openEdges = 0, flippedEdges = 0, nonManifoldEdges = 0, degenerate = 0;
    bool ok() const;
};

CONSTRUE_IO_MESH_API std::vector<MeshCheck> checkMeshes(const std::vector<ExportMesh>& meshes);

struct ImportedMesh {
    std::string name;
    std::vector<Point3> vertices;
    std::vector<std::array<uint32_t, 3>> triangles;
};

CONSTRUE_IO_MESH_API Result<std::vector<ImportedMesh>> parseMeshFile(const std::string& bytes);
CONSTRUE_IO_MESH_API Result<std::vector<ImportedMesh>> readMeshFile(const std::string& path);

}
