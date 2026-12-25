// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_net/session_ops.h"

#include "api/theme_host.h"
#include "api_catalog/client.h"
#include "doc/model.h"
#include "regen/part_model.h"
#include "regen/part_queries.h"

#include <algorithm>
#include <map>
#include <mutex>

#include <utility>

namespace construe::api::net::session {

namespace {

void takeSketch(Session& s, Session& from) {
    const auto want = core(from).editContext().sketch;
    ThemeHost h(s);
    const auto open = h.editContext().sketch;
    if (open == want) return;
    if (open) (void)h.closeSketch();
    if (want) (void)h.openSketch(*want);
}

Status commitOf(Session& s, Session& from, const std::string& labelKey, const std::string& labelName) {
    const auto theirs = core(from).document().document;
    CommitOptions options;
    options.labelName = labelName;
    const Status st = ThemeHost(s).commit(doc::Document(*theirs), labelKey, options);
    if (!st) return st;
    takeSketch(s, from);
    return st;
}

}

SessionPtr copyOf(Session& s) { return core(s).mirror(); }

bool groupOpen(Session& s) { return ThemeHost(s).groupOpen(); }

void setLibraryLanguage(Session& s, const std::string& language) {
    (void)api_catalog::call(s, "catalogs.setLibraryLanguage", Json{{"language", language}});
}

std::string libraryLanguage(Session& s) { return ThemeHost(s).libraryLanguage(); }

bool dragging(Session& s) { return ThemeHost(s).dragging(); }

Status adoptStepOf(Session& s, Session& m, const std::string& labelKey, const std::string& labelName) {
    ThemeHost h(s);
    if (h.groupOpen()) return Error("API_GROUP_OPEN");
    if (auto st = h.checkNoDrag(); !st) return st;
    const auto theirs = core(m).document().document;
    if (theirs == core(s).document().document) {
        takeSketch(s, m);
        return okStatus();
    }
    if (core(m).undoDepth() == 0) {
        h.writeService(doc::Document(*theirs));
        takeSketch(s, m);
        return okStatus();
    }
    std::string key = labelKey, name = labelName;
    if (core(m).undoDepth() == 1)
        if (const auto label = core(m).undoLabel()) {
            key = label->key;
            const auto n = label->params.find("name");
            name = n != label->params.end() ? n->second : std::string();
        }
    return commitOf(s, m, key, name);
}

Status adoptDocumentOf(Session& s, Session& copy, const std::string& labelKey, const std::string& labelName) {
    ThemeHost h(s);
    if (h.groupOpen()) return Error("API_GROUP_OPEN");
    if (auto st = h.checkNoDrag(); !st) return st;
    return commitOf(s, copy, labelKey, labelName);
}

const kernel::Kernel& kernelOf(Session& s) { return ThemeHost(s).kernel(); }

regen::AssemblyPtr assembly(Session& s) {
    const ThemeHost h(s);
    const auto r = h.result();
    if (!r || !h.document()->active().isAssembly()) return nullptr;
    return r->assembly;
}

Result<regen::StatePtr> shownState(Session& s) {
    const ThemeHost h(s);
    if (!h.document()->active().isAssembly()) return h.state(StateRef::final());
    const regen::AssemblyPtr a = assembly(s);
    if (!a) return Error("API_STATE_UNAVAILABLE");
    static std::mutex mu;
    static std::pair<regen::AssemblyPtr, regen::StatePtr> last;
    std::lock_guard lk(mu);
    if (last.first == a && last.second) return last.second;
    auto st = std::make_shared<regen::PartState>();
    for (const auto& e : a->instances) {
        if (!e.state || e.hidden || e.suppressed || e.error) continue;
        regen::appendInstanceState(h.kernel(), *st, e.path, *e.state, e.world);
    }
    last = {a, st};
    return last.second;
}

Result<exchange::BodyMesh> bodyMesh(const kernel::Kernel& k, const regen::PartState& st, int bodyIndex, const kernel::TessParams& params) {
    const regen::Body& b = st.bodies.at(bodyIndex);
    auto t = kernel::tessellation(k).tessellate(b.shape, params, nullptr);
    if (!t) return t.error();
    std::map<int, std::string> faceName, edgeName, vertexName;
    for (const auto& f : st.names.faces)
        if (f.body == bodyIndex) faceName[f.face] = f.full;
    for (const auto& e : st.names.edges)
        if (e.body == bodyIndex) edgeName[e.logical] = e.full;
    for (const auto& v : st.names.vertices)
        if (v.body == bodyIndex) vertexName[v.vertex] = v.full;
    auto nameOf = [](const std::map<int, std::string>& m, int i) {
        auto it = m.find(i);
        return it != m.end() ? it->second : std::string("?") + std::to_string(i);
    };
    exchange::BodyMesh m;
    m.bodyId = b.id;
    m.chordTol = params.chordTol;
    std::vector<std::pair<std::string, const kernel::FaceMesh*>> faces;
    for (const auto& fm : t->faces) faces.emplace_back(nameOf(faceName, fm.face), &fm);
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
    for (const auto& e : t->edges) m.edges.push_back({nameOf(edgeName, e.edge), e.polylines});
    std::stable_sort(m.edges.begin(), m.edges.end(), [](const auto& a, const auto& c) { return a.name < c.name; });
    for (const auto& v : t->vertices) m.vertices.push_back({nameOf(vertexName, v.vertex), v.position});
    std::stable_sort(m.vertices.begin(), m.vertices.end(), [](const auto& a, const auto& c) { return a.name < c.name; });
    for (int fi : t->failedFaces) m.failedFaces.push_back(nameOf(faceName, fi));
    std::sort(m.failedFaces.begin(), m.failedFaces.end());
    return m;
}

std::optional<Status> exportStatus(Session& s, const std::string& exportId) { return ThemeHost(s).exportStatus(exportId); }

std::optional<exchange::Report> exportReport(Session& s, const std::string& exportId) { return ThemeHost(s).exportReport(exportId); }

}
