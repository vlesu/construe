// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "io_mesh/mesh_files.h"
#include "io_mesh/zip.h"

#include <string>

namespace construe::exchange {

enum class MeshFileKind { StlBinary, StlAscii, ThreeMf, Obj };

Result<MeshFileKind> detectMeshFile(const std::string& bytes);

}

namespace construe::io {
using construe::exchange::ImportedMesh;
using construe::exchange::MeshFileKind;
using construe::exchange::detectMeshFile;
using construe::exchange::parseMeshFile;
using construe::exchange::readMeshFile;
using construe::exchange::unzip;
using construe::exchange::inflateRaw;
}
