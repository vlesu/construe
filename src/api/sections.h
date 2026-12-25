// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/api_export.h"

#include "base_json/json.h"
#include "doc/types.h"
#include "io_mesh/atomic_file.h"
#include "io_mesh/body_mesh.h"
#include "io_mesh/mesh_files.h"
#include "kernel/kernel_fwd.h"
#include "kernel/shape.h"
#include "kernel/tessellation.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "regen/assembly_model.h"
#include "base_geom/approx.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "kernel/operation_params.h"
#include "kernel/projection.h"
#include "regen/names.h"
#include "kernel/history.h"
#include "sheet/sheet_fwd.h"
#include "sketch/projection.h"
#include "sketch/result.h"
#include "regen/part_model.h"
#include "regen/section_cuts.h"

#include <optional>
#include <vector>

namespace construe::api {

using Json = construe::Json;

inline constexpr double SECTION_MATCH_TOL = 1e-6;

using SectionFrame = regen::SectionFrame;
using regen::sectionFrame;

CONSTRUE_API_API Result<kernel::Shape> sectionTool(const kernel::Kernel& k, const regen::PartState& st, const doc::Document& d,
                                  const doc::Section& s, const SectionFrame& fr);

CONSTRUE_API_API Result<Plane> sectionPlane(const kernel::Kernel& k, const regen::PartState& st, const doc::Document& d, const doc::Section& s);

CONSTRUE_API_API Result<Plane> assemblySectionPlane(const kernel::Kernel& k, const regen::AssemblyState& st, const doc::Document& d, const doc::Section& s,
                                   const regen::PartState* v = nullptr);
CONSTRUE_API_API SectionFrame assemblySectionFrame(const kernel::Kernel& k, const regen::AssemblyState& st);
CONSTRUE_API_API Result<kernel::Shape> assemblySectionTool(const kernel::Kernel& k, const regen::AssemblyState& st, const doc::Document& d,
                                          const doc::Section& s, const SectionFrame& fr, const regen::PartState* v = nullptr);

CONSTRUE_API_API Result<exchange::BodyMesh> sectionedBodyMesh(const kernel::Kernel& k, const regen::PartState& st, int bodyIndex,
                                       const std::vector<kernel::Shape>& tools, const kernel::TessParams& params,
                                       std::vector<int>* failed = nullptr);

}
