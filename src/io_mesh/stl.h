// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "io_mesh/atomic_file.h"
#include "io_mesh/body_mesh.h"
#include "io_mesh/mesh_files.h"

#include <string>

namespace construe::exchange {

inline constexpr double STL_MIN_CHORD = 0.001;
inline constexpr double STL_REL_CHORD = 1e-4;
inline constexpr double STL_ANGULAR = 0.1;
inline constexpr double STL_DEGENERATE_AREA = 1e-12;

bool collapsedTriangle(const float* a, const float* b, const float* c);

std::string formatStlNumber(float v);

}

namespace construe::io {
using construe::exchange::BodyMesh;
using construe::exchange::FaceRange;
using construe::exchange::EdgePolylines;
using construe::exchange::VertexPos;
using construe::exchange::StlFormat;
using construe::exchange::StlOptions;
using construe::exchange::validateOptions;
using construe::exchange::tessParams;
using construe::exchange::stlBytes;
using construe::exchange::writeStl;
using construe::exchange::writeFileAtomic;
using construe::exchange::collapsedTriangle;
using construe::exchange::formatStlNumber;
using construe::exchange::STL_MIN_CHORD;
using construe::exchange::STL_REL_CHORD;
using construe::exchange::STL_ANGULAR;
using construe::exchange::STL_DEGENERATE_AREA;
}
