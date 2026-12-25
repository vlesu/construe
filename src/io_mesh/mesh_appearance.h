// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "appearance/look.h"
#include "io_mesh/mesh_export.h"

#include <string>
#include <vector>

namespace construe::exchange::detail {

std::vector<const appearance::Appearance*> triangleAppearances(const ExportMesh& e);
bool anyTextured(const std::vector<const appearance::Appearance*>& perTriangle);
bool anyBeyondColor(const std::vector<const appearance::Appearance*>& perTriangle);

struct UvMesh {
    std::vector<uint32_t> source;
    std::vector<double> uv;
    std::vector<uint32_t> triangles;
};
UvMesh uvMesh(const ExportMesh& e, const std::vector<const appearance::Appearance*>& perTriangle);

std::string picturePng(const appearance::Looks& looks, const std::string& ref);
std::string metallicRoughnessPng(const appearance::Looks& looks, const std::string& ref);

}

namespace construe::io {
namespace detail = construe::exchange::detail;
}
