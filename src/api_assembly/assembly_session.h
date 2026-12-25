// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/assembly_state_types.h"
#include "api/core.h"
#include "api/geometry_types.h"
#include "api/session_types.h"
#include "api/theme_host.h"
#include "doc/model.h"
#include "io_mesh/body_mesh.h"
#include "kernel/queries.h"
#include "kernel/shape.h"
#include "library/catalog.h"
#include "regen/assembly_model.h"
#include "regen/part_model.h"

#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace construe::expr {
struct DocumentUnits;
}

namespace construe::api {

struct AssemblyThemeData : ThemeData {
    std::mutex mu;
    std::pair<regen::AssemblyPtr, std::map<std::string, std::vector<FaceAxis>>> faceAxes;
};

class SessionMeshCache {
public:
    struct Key {
        regen::StatePtr state;
        std::string body;
        double chord = 0, angle = 0;
    };
    explicit SessionMeshCache(Session& s) : s_(&s) {}
    std::optional<exchange::BodyMesh> get(const Key& k, double acceptChord = 0) const;
    void put(const Key& k, exchange::BodyMesh mesh);
    void counted();

private:
    Session* s_;
};

class SessionRunner {
public:
    explicit SessionRunner(Session& s) : s_(&s) {}
    bool waitIdle(int timeoutMs);

private:
    Session* s_;
};

class AssemblySession {
public:
    explicit AssemblySession(Session& s);

    Session& session;
    const kernel::Kernel& k_;
    const regen::LinkMap& links_;
    std::optional<std::string> path_;
    std::optional<std::string> ctx_;
    std::mutex& mu_;
    std::pair<regen::AssemblyPtr, std::map<std::string, std::vector<FaceAxis>>>& faceAxesCache_;
    SessionMeshCache tessCache_;
    SessionRunner runner_;

    const doc::Document& doc() const;
    doc::DocumentPtr docPtr() const;
    DocumentInfo document() const;
    PartResultPtr regenResult() const;
    std::string selfPath() const;
    expr::DocumentUnits units() const;
    Status commit(doc::Document nd, const std::string& labelKey, std::vector<std::string> touchedSketches = {},
                  const std::string& subject = {}, bool changed = false, const std::string& labelName = {});
    Status checkNoDrag() const;
    Status requireAssembly() const;
    Status requireDrawing() const;
    regen::AssemblyPtr assembly() const;
    regen::AssemblyPtr currentAssembly();
    regen::StatePtr assemblyVirtual() const;
    regen::AssemblyPtr mateAssembly() const;
    void syncAssemblyPositions();
    void placeNewInstance(const doc::Element& el, doc::Instance& in, const std::string& base,
                          const std::optional<std::array<double, 3>>& position) const;
    std::shared_ptr<const library::Catalog> libraryCatalog() const;
    std::string libraryText(const std::string& text) const;
    void fillLibraryTitles(doc::LibraryPart& lp) const;
    std::vector<std::pair<const doc::Element*, kernel::MassProperties>> weldMasses(const regen::AssemblyState& a) const;
    Status updateWeld(const std::string& id, const Json& def);
    const doc::Element* elementOfEntry(const regen::InstanceEntry& e) const;
    const Json* entryMaterial(const regen::AssemblyState& a, const regen::InstanceEntry& e) const;
    struct EntryMass {
        const regen::InstanceEntry* entry = nullptr;
        const Json* material = nullptr;
        double density = 1;
        kernel::MassProperties mp;
    };
    std::vector<EntryMass> entryMasses(const regen::AssemblyState& a) const;
    const doc::LibraryPart* instanceLibraryPart(const std::string& id) const;
    Status deleteFeature(const std::string& id);
    static regen::Motion3 motionOf(const Placement& p);
    std::optional<exchange::BodyMesh> sectionCached(const std::string& key, double chordTol, double acceptChordTol) const;
    void sectionPut(const std::string& key, double chordTol, const exchange::BodyMesh& m);
    std::optional<kernel::Shape> assemblyCutAway(const regen::AssemblyState& a, const std::vector<Json>& defs,
                                                 const std::string& path) const;

    Status checkMateDefinition(const Json& def) const;
    Status fillMate(doc::Mate& m, const Json& def);
    Status turnForMate(doc::Document& nd, doc::Mate& m);
    static void turnedMate(doc::Mate& m);
    static void keepMateSettings(const doc::Mate& before, doc::Mate& m);
    Status checkMateBodies(const Json& def) const;
    Status updateMate(const std::string& id, const Json& def);
    Result<InstanceInfo> instanceInfo(const std::string& path) const;

private:
    ThemeHost host() const { return ThemeHost(session); }
};

Result<Json> mergedMateDefinition(const doc::Mate& m, const Json& def);

}
