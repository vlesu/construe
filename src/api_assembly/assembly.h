// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/assembly_state_types.h"
#include "api/geometry_types.h"
#include "api/session_types.h"
#include "api_assembly/assembly_session.h"
#include "api_assembly/assembly_types.h"
#include "drawing_cut/cutting.h"
#include "io_mesh/body_mesh.h"
#include "kernel/queries.h"
#include "kernel/tessellation.h"
#include "regen/assembly_model.h"
#include "regen_assembly/assembly_solve.h"

namespace construe::api {

class Session;

class AssemblyApi {
public:
    explicit AssemblyApi(Session& s) : s_(s) {}

    Result<std::string> insertInstance(const Json& ref, const std::optional<std::array<double, 3>>& position = std::nullopt);
    Result<Json> copyElement(const std::string& id, const std::vector<std::string>& others = {}) const;
    Result<std::string> pasteElement(const Json& data, const std::string& mode, bool withFiles = false);
    Result<std::string> localizeInstance(const std::string& id, bool withFiles = false);
    Result<std::string> localizeView(const std::string& id);
    Result<Json> packElements(const std::vector<std::string>& roots, const std::string& path);
    Status replaceInstance(const std::string& id, const Json& ref);
    bool insertWouldCycle(const std::string& element) const;
    Status replaceView(const std::string& id, const Json& ref);
    Status moveInstance(const std::string& id, const std::array<double, 3>& position, const std::array<double, 4>& rotation);
    Status setInstanceFlags(const std::string& id, const Json& flags);
    Status setInstanceColor(const std::string& id, const std::optional<std::string>& color);
    Status renameInstance(const std::string& id, const std::string& name);
    Status deleteInstance(const std::string& id);
    Result<std::vector<std::string>> reorderedInstances(const std::string& id, const std::string& beforeId) const;
    Status reorderInstance(const std::string& id, const std::string& beforeId);
    Result<std::string> extractSubassembly(const std::vector<std::string>& ids, const std::string& name = {});
    Status dissolveSubassembly(const std::string& id);
    static std::optional<std::string> partConstructionName(const std::string& ref);
    static regen::AssemblyRef parseAssemblyRef(const regen::AssemblyState& st, const std::string& ref);
    static std::string refTopInstance(const std::string& ref);
    static size_t mateRefCount(const std::string& type);
    static std::array<std::string, 2> mateSidePair(const std::string& type, const std::vector<std::string>& refs);
    Result<std::string> addMate(const Json& def, const std::optional<std::string>& name = std::nullopt);
    bool mateHasSide(const std::string& type, const std::array<std::string, 2>& refs,
                     const std::optional<regen::MateRefModes>& modes = std::nullopt, const regen::MateOptions& o = {}) const;
    regen::MateOptionsOffered mateOptionsOffered(const std::string& type, const std::array<std::string, 2>& refs,
                                                 const std::optional<regen::MateRefModes>& modes = std::nullopt) const;
    std::optional<double> mateCurrentValue(const std::string& type, const std::array<std::string, 2>& refs) const;
    std::optional<int> mateRefTeeth(const std::string& ref) const;
    bool mateCoincidenceImpossible(const std::array<std::string, 2>& refs) const;
    MateTurnKind mateTurnKind(const std::string& type, const std::array<std::string, 2>& refs,
                              const std::optional<regen::MateRefModes>& modes = std::nullopt, const regen::MateOptions& o = {}) const;
    regen::MateRefModes mateDefaultRefModes(const std::string& type, const std::array<std::string, 2>& refs) const;
    std::optional<regen::MatePrimitive> matePrimitive(const std::string& ref) const;
    std::vector<DerivedRef> faceDerivedRefs(const std::string& faceRef) const;
    std::vector<FaceAxis> faceAxes(const std::string& path) const;
    Status deleteMate(const std::string& id);
    Status renameMate(const std::string& id, const std::string& name);
    Status setMateSuppressed(const std::string& id, bool suppressed);
    Status setExploded(bool active, bool reset = false);
    Result<std::string> addExplodedView(const std::optional<std::string>& name = std::nullopt);
    Status setExplodedView(const std::string& id);
    Status renameExplodedView(const std::string& id, const std::string& name);
    Status deleteExplodedView(const std::string& id);
    Status setExplodeLines(const std::string& id, bool show);
    Status setExplodeLinePoints(const std::string& id, const std::string& instance, const std::vector<std::array<double, 3>>& points);
    std::vector<std::vector<std::array<double, 3>>> explodeLines() const;
    Result<std::string> addInstancePattern(const Json& def, const std::optional<std::string>& name = std::nullopt);
    Status updateInstancePattern(const std::string& id, const Json& def);
    Status deleteInstancePattern(const std::string& id);
    Status renameInstancePattern(const std::string& id, const std::string& name);
    Status setInstancePatternSuppressed(const std::string& id, bool suppressed);
    Result<std::string> addDrive(const Json& def);
    Status updateDrive(const std::string& id, const Json& def);
    Status deleteDrive(const std::string& id, bool wheels = false);
    Result<PreviewId> previewDrive(const Json& def, const std::optional<std::string>& editing = std::nullopt);
    Result<Json> driveInfo(const std::string& id);
    Result<std::string> createDriveFromShafts(const std::vector<DriveShaft>& wheels, const Json& def);
    Status updateDriveFromShafts(const std::string& id, const std::vector<DriveShaft>& wheels, const Json& def);
    Result<std::string> extractFrameMember(const std::string& path);
    Status moveInstances(const std::map<std::string, Placement>& positions);
    Result<std::map<std::string, Placement>> previewInstanceDrag(const std::string& id, const Placement& to,
                                                                 const std::map<std::string, Placement>* from = nullptr);
    Result<std::map<std::string, Placement>> previewInstancePull(const std::string& id, const Vec3& grab, const Vec3& target,
                                                                 const std::map<std::string, Placement>* from = nullptr);
    static std::string mateUnitOf(const regen::AssemblyState& st, const std::string& path);
    Result<MatePreview> previewMate(const Json& def, const std::optional<std::string>& editing = std::nullopt);
    Result<std::vector<Interference>> interferences() const;
    Result<std::vector<Clearance>> clearances(double gap) const;
    std::vector<std::string> interferenceMembers() const;
    Result<int> tabSlotZones(const std::string& a, const std::string& b) const;
    Result<drawing::CutList> cutList() const;
    Result<std::vector<drawing::NestPlan>> cutNesting(double stock, double kerf) const;
    Result<FrameProfilePreview> frameProfilePreview(const std::string& library, const std::string& size) const;
    std::optional<kernel::SurfaceInfo::Kind> assemblyFaceKind(const std::string& ref) const;
    std::optional<kernel::SurfaceInfo> assemblyFaceSurface(const std::string& ref) const;
    Result<std::string> seatLibraryPart(const std::string& packageId, const std::string& size, const std::string& journal,
                                        const std::optional<std::string>& shoulder = std::nullopt);
    Result<std::string> attachLibraryPart(const std::string& packageId, const std::string& size,
                                          const std::map<std::string, std::string>& targets, const std::string& standard = {},
                                          const std::map<std::string, std::string>& options = {});
    Status replaceLibraryPart(const std::string& instance, const std::string& packageId, const std::string& size,
                              const std::map<std::string, std::string>& targets = {});
    Status replaceLibraryParts(const std::vector<std::string>& instances, const std::string& packageId, const std::string& size,
                               const std::map<std::string, std::string>& targets = {});
    std::map<std::string, std::string> libraryAttachmentPlaces(const std::string& instance) const;
    Result<std::vector<std::string>> holeAxisFaces(const std::string& ref, const std::string& preferFace = {}, bool sameHoles = false) const;
    Result<std::string> planeFace(const std::string& ref) const;
    Result<exchange::BodyMesh> instanceTessellation(const std::string& path, const std::string& bodyId, const kernel::TessParams& params,
                                              double acceptChordTol = 0);
    Result<Json> insertPartInContext();
    Status setPartContext(const std::string& part, const Json& context);
    Status freezeContext(const std::string& part, bool frozen);
    Status breakContext(const std::string& part);
    Result<std::optional<ContextInfo>> contextInfo(const std::string& part) const;
    Result<std::vector<exchange::BodyMesh>> contextTessellation(const kernel::TessParams& params, double acceptChordTol = 0);
    Result<exchange::BodyMesh> instanceSectionTessellation(const std::string& path, const std::string& bodyId, const kernel::TessParams& params,
                                                     const std::vector<Json>& defs, double acceptChordTol = 0);
    Result<InstanceSectionMesh> requestInstanceSectionTessellation(const std::string& path, const std::string& bodyId,
                                                                               const kernel::TessParams& params,
                                                                               const std::vector<Json>& defs, double acceptChordTol = 0);
    Result<AssemblyMass> assemblyMassProperties() const;
    Result<MoldAssembly> assembleMold(const std::string& part, const Json& options = Json::object());
    Status setMoldPosition(double open, double eject);
    Result<MoldCheck> checkMold() const;

private:
    Result<doc::Document> withInstancePattern(const doc::Document& base, const Json& pattern) const;
    Result<ResolvedRef> resolveRef(const Json& ref, bool checkCycle) const;
    bool reachesActive(const doc::Document& D, const std::string& file, const std::string& el, const std::string& target,
                       int depth) const;
    Status setDriveWheelVariables(const std::string& instance, const std::map<std::string, std::string>& variables, const char* step);
    Result<std::string> driveWheelOf(const std::string& instance, const std::string& package) const;
    Result<std::string> attachLibraryPartImpl(const std::string& packageId, const std::string& size,
                                              const std::map<std::string, std::string>& targets, bool seat,
                                              const std::string& replace = {}, const std::string& standard = {},
                                              const std::map<std::string, std::string>& options = {});
    std::map<std::string, std::pair<std::string, std::string>> attachmentMates(const std::string& instance) const;
    AssemblySession self() const { return AssemblySession(s_); }

    Session& s_;
};

}
