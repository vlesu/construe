// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "io_mesh/mesh_files.h"
#include "io_mesh/stl.h"
#include "io_mesh/zip.h"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace construe::exchange {

std::pair<std::string, std::string> objBytes(const std::vector<ExportMesh>& meshes, const std::string& mtlName);
struct ObjFiles {
    std::string obj, mtl;
    std::vector<std::pair<std::string, std::string>> images;
};
ObjFiles objFiles(const std::vector<ExportMesh>& meshes, const std::string& mtlName);
std::string glbBytes(const std::vector<ExportMesh>& meshes);

uint32_t crc32(const std::string& bytes);
inline void put16(std::string& s, uint32_t v) {
    s.push_back(char(v & 0xFF));
    s.push_back(char((v >> 8) & 0xFF));
}
inline void put32(std::string& s, uint32_t v) {
    put16(s, v & 0xFFFF);
    put16(s, v >> 16);
}

}

namespace construe::io {
using construe::exchange::ExportMesh;
using construe::exchange::MeshFileFormat;
using construe::exchange::MeshFileOptions;
using construe::exchange::MeshCheck;
using construe::exchange::checkMeshes;
using construe::exchange::meshFileBytes;
using construe::exchange::writeMeshFile;
using construe::exchange::objBytes;
using construe::exchange::ObjFiles;
using construe::exchange::objFiles;
using construe::exchange::glbBytes;
using construe::exchange::zipStored;
using construe::exchange::crc32;
using construe::exchange::put16;
using construe::exchange::put32;
}
