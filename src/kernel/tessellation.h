// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace construe::kernel {

struct TessParams {
    TessParams(double chord, double angle) : chordTol(chord), angleTol(angle) {}
    double chordTol;
    double angleTol;
};

struct FaceMesh {
    int face = 0;
    std::vector<float> positions;
    std::vector<float> normals;
    std::vector<uint32_t> triangles;
};

struct LogicalEdgeMesh {
    int edge = 0;
    std::vector<std::vector<float>> polylines;
};

struct VertexPoint {
    int vertex = 0;
    std::array<float, 3> position{};
};

struct Tessellation {
    std::vector<FaceMesh> faces;
    std::vector<LogicalEdgeMesh> edges;
    std::vector<VertexPoint> vertices;
    std::vector<int> failedFaces;
};

}
