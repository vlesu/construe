// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api/sections.h"

#include "api/body_mesh.h"
#include "kernel/algorithms.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_tessellation.h"
#include "kernel/kernel_topology.h"

#include <algorithm>
#include <map>
#include <optional>

namespace construe::api {

Result<Plane> sectionPlane(const kernel::Kernel& k, const regen::PartState& st, const doc::Document& d, const doc::Section& s) {
    return regen::sectionPlaneFromRef(k, regen::SectionModel::ofPart(st), d, s);
}

Result<kernel::Shape> sectionTool(const kernel::Kernel& k, const regen::PartState& st, const doc::Document& d,
                                  const doc::Section& s, const SectionFrame& fr) {
    return regen::sectionRegion(k, regen::SectionModel::ofPart(st), d, s, fr);
}

SectionFrame assemblySectionFrame(const kernel::Kernel& k, const regen::AssemblyState& st) { return regen::sectionFrame(k, st); }

Result<Plane> assemblySectionPlane(const kernel::Kernel& k, const regen::AssemblyState& st, const doc::Document& d, const doc::Section& s,
                                   const regen::PartState* v) {
    return regen::sectionPlaneFromRef(k, regen::SectionModel::ofAssembly(st, v), d, s);
}

Result<kernel::Shape> assemblySectionTool(const kernel::Kernel& k, const regen::AssemblyState& st, const doc::Document& d,
                                          const doc::Section& s, const SectionFrame& fr, const regen::PartState* v) {
    return regen::sectionRegion(k, regen::SectionModel::ofAssembly(st, v), d, s, fr);
}

Result<exchange::BodyMesh> sectionedBodyMesh(const kernel::Kernel& k, const regen::PartState& st, int bodyIndex,
                                       const std::vector<kernel::Shape>& tools, const kernel::TessParams& params,
                                       std::vector<int>* failed) {
    const regen::Body& b = st.bodies.at(bodyIndex);
    regen::TracedCut tc = regen::traceCutFaces(k, b.shape, tools);
    if (failed) failed->insert(failed->end(), tc.failed.begin(), tc.failed.end());
    const kernel::Shape cur = tc.shape;
    const std::vector<int> origin = std::move(tc.origin);
    if (kernel::topology(k).counts(cur).faces == 0) {
        exchange::BodyMesh m;
        m.bodyId = b.id;
        m.chordTol = params.chordTol;
        return m;
    }
    auto t = kernel::tessellation(k).tessellate(cur, params);
    if (!t) return t.error();
    std::map<int, std::string> origFaceName, origEdgeName, origVertexName;
    for (const auto& f : st.names.faces)
        if (f.body == bodyIndex) origFaceName[f.face] = f.full;
    for (const auto& e : st.names.edges)
        if (e.body == bodyIndex) origEdgeName[e.logical] = e.full;
    for (const auto& v : st.names.vertices)
        if (v.body == bodyIndex) origVertexName[v.vertex] = v.full;
    auto faceName = [&](int f) -> std::string {
        if (f < 0 || size_t(f) >= origin.size() || origin[size_t(f)] < 0) return {};
        auto it = origFaceName.find(origin[size_t(f)]);
        return it != origFaceName.end() ? it->second : std::string();
    };
    const auto topoNew = kernel::canonicalTopology(k, cur);
    const auto topoOld = kernel::canonicalTopology(k, b.shape);
    auto edgeName = [&](int le) -> std::string {
        const auto& e = topoNew.logicalEdges.at(size_t(le));
        const int fa = e.faces.first < 0 || size_t(e.faces.first) >= origin.size() ? -1 : origin[size_t(e.faces.first)];
        const int fb = e.faces.second < 0 || size_t(e.faces.second) >= origin.size() ? -1 : origin[size_t(e.faces.second)];
        if (fa < 0 || fb < 0 || e.edges.empty()) return {};
        const Point3 c = kernel::measure(k).edgeCentroid(cur, e.edges.front());
        double best = SECTION_MATCH_TOL;
        int hit = -1;
        for (size_t j = 0; j < topoOld.logicalEdges.size(); ++j) {
            const auto& o = topoOld.logicalEdges[j];
            if (!((o.faces.first == fa && o.faces.second == fb) || (o.faces.first == fb && o.faces.second == fa))) continue;
            for (int re : o.edges) {
                const double dd = kernel::geometry(k).distanceToEdge(b.shape, re, c);
                if (dd <= best) best = dd, hit = int(j);
            }
        }
        if (hit < 0) return {};
        auto it = origEdgeName.find(hit);
        return it != origEdgeName.end() ? it->second : std::string();
    };
    auto vertexName = [&](int vertex) -> std::optional<std::string> {
        const Point3 p = kernel::measure(k).vertexPoint(cur, vertex);
        for (const auto& [vi, name] : origVertexName)
            if ((kernel::measure(k).vertexPoint(b.shape, vi) - p).norm() <= SECTION_MATCH_TOL) return name;
        return std::nullopt;
    };
    return assembleBodyMesh(b.id, params.chordTol, *t, MeshNames{faceName, edgeName, vertexName});
}

}
