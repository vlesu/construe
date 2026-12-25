// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace construe::exchange {

struct FaceRange {
    std::string name;
    uint32_t firstTriangle = 0;
    uint32_t count = 0;
};
struct EdgePolylines {
    std::string name;
    std::vector<std::vector<float>> polylines;
};
struct VertexPos {
    std::string name;
    std::array<float, 3> position{};
};
struct BodyMesh {
    std::string bodyId;
    std::vector<float> positions;
    std::vector<float> normals;
    std::vector<uint32_t> triangles;
    std::vector<FaceRange> faceRanges;
    std::vector<EdgePolylines> edges;
    std::vector<VertexPos> vertices;
    std::vector<std::string> failedFaces;
    double chordTol = 0;
};

}
