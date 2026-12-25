// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/api_export.h"

#include "base_error/cancel.h"
#include "base_error/error.h"
#include "io_mesh/atomic_file.h"
#include "io_mesh/body_mesh.h"
#include "io_mesh/mesh_files.h"
#include "kernel/tessellation.h"

#include <functional>
#include <optional>
#include <string>

namespace construe::kernel {
class Kernel;
}

namespace construe::regen {
struct PartState;
}

namespace construe::api {

struct MeshNames {
    std::function<std::string(int face)> face;
    std::function<std::string(int edge)> edge;
    std::function<std::optional<std::string>(int vertex)> vertex;
};

CONSTRUE_API_API exchange::BodyMesh assembleBodyMesh(const std::string& bodyId, double chordTol, const kernel::Tessellation& t, const MeshNames& names);

CONSTRUE_API_API Status checkChordTol(double chordTol);

CONSTRUE_API_API Result<exchange::BodyMesh> bodyMesh(const kernel::Kernel& k, const regen::PartState& st, int bodyIndex,
                              const kernel::TessParams& params, const Cancel* cancel = nullptr);

}
