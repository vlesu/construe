// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_library/library_recognize.h"
#include "base_error/cancel.h"
#include "kernel/kernel_fwd.h"
#include "kernel/operation_params.h"
#include "kernel/shape.h"
#include "library/catalog.h"
#include "library/standards.h"
#include "meshfit/solid_fit.h"

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace construe::api_exchange_mesh {

inline constexpr double MESH_LIB_MASS_TOL = 0.02;
inline constexpr double MESH_LIB_DIST_ABS = 0.02;
inline constexpr double MESH_LIB_DIST_REL = 2e-3;
inline constexpr double MESH_LIB_ANGLE_STEP_DEG = 2;
inline constexpr int MESH_LIB_SAMPLE = 48;
inline constexpr int MESH_LIB_CHECK = 400;

struct MeshLibraryMatch {
    std::string package, row;
    kernel::Motion motion;
};

class MeshLibraryRecognizer {
public:
    MeshLibraryRecognizer(const kernel::Kernel& k, std::shared_ptr<const library::Catalog> catalog, library::StandardFilter standards = {});
    std::optional<MeshLibraryMatch> match(const meshfit::Mesh& shell, const Cancel* cancel = nullptr);

private:
    struct RowData;
    const RowData* rowData(const library::Package& p, const std::string& row, const Cancel* cancel);
    const kernel::Kernel& k_;
    api_library::LibraryCandidates candidates_;
    std::map<std::string, std::shared_ptr<RowData>> rows_;
};

}
