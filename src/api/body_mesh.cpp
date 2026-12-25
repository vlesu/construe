// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api/body_mesh.h"
#include "kernel/tolerances.h"

#include <algorithm>

namespace construe::api {

exchange::BodyMesh assembleBodyMesh(const std::string& bodyId, double chordTol, const kernel::Tessellation& t, const MeshNames& names) {
    exchange::BodyMesh m;
    m.bodyId = bodyId;
    m.chordTol = chordTol;
    std::vector<std::pair<std::string, const kernel::FaceMesh*>> faces;
    for (const auto& fm : t.faces) faces.emplace_back(names.face(fm.face), &fm);
    std::stable_sort(faces.begin(), faces.end(), [](const auto& a, const auto& c) { return a.first < c.first; });
    for (const auto& [name, fm] : faces) {
        const uint32_t base = static_cast<uint32_t>(m.positions.size() / 3);
        exchange::FaceRange fr;
        fr.name = name;
        fr.firstTriangle = static_cast<uint32_t>(m.triangles.size() / 3);
        fr.count = static_cast<uint32_t>(fm->triangles.size() / 3);
        m.positions.insert(m.positions.end(), fm->positions.begin(), fm->positions.end());
        m.normals.insert(m.normals.end(), fm->normals.begin(), fm->normals.end());
        for (uint32_t i : fm->triangles) m.triangles.push_back(base + i);
        m.faceRanges.push_back(std::move(fr));
    }
    for (const auto& e : t.edges) m.edges.push_back({names.edge(e.edge), e.polylines});
    std::stable_sort(m.edges.begin(), m.edges.end(), [](const auto& a, const auto& c) { return a.name < c.name; });
    for (const auto& v : t.vertices)
        if (auto n = names.vertex(v.vertex)) m.vertices.push_back({std::move(*n), v.position});
    std::stable_sort(m.vertices.begin(), m.vertices.end(), [](const auto& a, const auto& c) { return a.name < c.name; });
    for (int fi : t.failedFaces) m.failedFaces.push_back(names.face(fi));
    std::sort(m.failedFaces.begin(), m.failedFaces.end());
    return m;
}

Status checkChordTol(double chordTol) {
    if (!(chordTol >= kernel::KERNEL_MIN_CHORD && chordTol <= kernel::KERNEL_MAX_CHORD))
        return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("chordTol")).with("actual", chordTol);
    return okStatus();
}

}
