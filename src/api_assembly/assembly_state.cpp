// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_assembly/assembly_state.h"

#include "api/core.h"
#include "api_assembly/assembly.h"
#include "api_assembly/assembly_session.h"
#include "api/theme_host.h"
#include "regen/rebuild.h"
#include "regen_assembly/assembly_solve.h"
#include "regen/part_queries.h"
#include "regen/public_constants.h"
#include "regen/connections.h"
#include "regen/frame_profile.h"
#include "doc/document_io.h"

#include <utility>

namespace construe::api_assembly {

namespace {

struct MateUpdateRegistration {
    MateUpdateRegistration() {
        regen::installAssemblySolver();
        registerMateUpdateHook([](Session& s, const std::string& id, const Json& def) {
            return AssemblySession(s).updateMate(id, def);
        });
    }
    ~MateUpdateRegistration() { registerMateUpdateHook({}); }
};

const MateUpdateRegistration mateUpdateRegistration;

}

AssemblyState::AssemblyState(Session& s) : s_(&s) {}

AssemblyState of(Session& s) {
    return AssemblyState(s);
}

const AssemblyState of(const Session& s) {
    return AssemblyState(const_cast<Session&>(s));
}

Status AssemblyState::updateMate(const std::string& id, const Json& def) {
    return AssemblySession(*s_).updateMate(id, def);
}

Status AssemblyState::updateWeld(const std::string& id, const Json& def) {
    return AssemblySession(*s_).updateWeld(id, def);
}

regen::Motion3 AssemblyState::motionOf(const Placement& p) {
    return AssemblySession::motionOf(p);
}

regen::AssemblyPtr AssemblyState::assembly() const {
    return AssemblySession(*s_).assembly();
}

regen::StatePtr AssemblyState::assemblyVirtual() const {
    return AssemblySession(*s_).assemblyVirtual();
}

const doc::LibraryPart* AssemblyState::instanceLibraryPart(const std::string& id) const {
    return AssemblySession(*s_).instanceLibraryPart(id);
}

Result<InstanceInfo> AssemblyState::instanceInfo(const std::string& path) const {
    return AssemblySession(*s_).instanceInfo(path);
}

Result<std::string> AssemblyState::insertInstance(const Json& ref, const std::optional<std::array<double, 3>>& position) {
    return AssemblyApi(*s_).insertInstance(ref, position);
}

Result<Json> AssemblyState::copyElement(const std::string& id, const std::vector<std::string>& others) const {
    return AssemblyApi(*s_).copyElement(id, others);
}

Result<std::string> AssemblyState::pasteElement(const Json& data, const std::string& mode, bool withFiles) {
    return AssemblyApi(*s_).pasteElement(data, mode, withFiles);
}

Result<std::string> AssemblyState::localizeInstance(const std::string& id, bool withFiles) {
    return AssemblyApi(*s_).localizeInstance(id, withFiles);
}

Result<std::string> AssemblyState::localizeView(const std::string& id) {
    return AssemblyApi(*s_).localizeView(id);
}

Result<Json> AssemblyState::packElements(const std::vector<std::string>& roots, const std::string& path) {
    return AssemblyApi(*s_).packElements(roots, path);
}

Status AssemblyState::replaceInstance(const std::string& id, const Json& ref) {
    return AssemblyApi(*s_).replaceInstance(id, ref);
}

bool AssemblyState::insertWouldCycle(const std::string& element) const {
    return AssemblyApi(*s_).insertWouldCycle(element);
}

Status AssemblyState::replaceView(const std::string& id, const Json& ref) {
    return AssemblyApi(*s_).replaceView(id, ref);
}

Status AssemblyState::moveInstance(const std::string& id, const std::array<double, 3>& position, const std::array<double, 4>& rotation) {
    return AssemblyApi(*s_).moveInstance(id, position, rotation);
}

Status AssemblyState::setInstanceFlags(const std::string& id, const Json& flags) {
    return AssemblyApi(*s_).setInstanceFlags(id, flags);
}

Status AssemblyState::setInstanceColor(const std::string& id, const std::optional<std::string>& color) {
    return AssemblyApi(*s_).setInstanceColor(id, color);
}

Status AssemblyState::renameInstance(const std::string& id, const std::string& name) {
    return AssemblyApi(*s_).renameInstance(id, name);
}

Status AssemblyState::deleteInstance(const std::string& id) {
    return AssemblyApi(*s_).deleteInstance(id);
}

Result<std::vector<std::string>> AssemblyState::reorderedInstances(const std::string& id, const std::string& beforeId) const {
    return AssemblyApi(*s_).reorderedInstances(id, beforeId);
}

Status AssemblyState::reorderInstance(const std::string& id, const std::string& beforeId) {
    return AssemblyApi(*s_).reorderInstance(id, beforeId);
}

Result<std::string> AssemblyState::extractSubassembly(const std::vector<std::string>& ids, const std::string& name) {
    return AssemblyApi(*s_).extractSubassembly(ids, name);
}

Status AssemblyState::dissolveSubassembly(const std::string& id) {
    return AssemblyApi(*s_).dissolveSubassembly(id);
}

std::optional<std::string> AssemblyState::partConstructionName(const std::string& ref) {
    return AssemblyApi::partConstructionName(ref);
}

regen::AssemblyRef AssemblyState::parseAssemblyRef(const regen::AssemblyState& st, const std::string& ref) {
    return AssemblyApi::parseAssemblyRef(st, ref);
}

std::string AssemblyState::refTopInstance(const std::string& ref) {
    return AssemblyApi::refTopInstance(ref);
}

size_t AssemblyState::mateRefCount(const std::string& type) {
    return AssemblyApi::mateRefCount(type);
}

std::array<std::string, 2> AssemblyState::mateSidePair(const std::string& type, const std::vector<std::string>& refs) {
    return AssemblyApi::mateSidePair(type, refs);
}

Result<std::string> AssemblyState::addMate(const Json& def, const std::optional<std::string>& name) {
    return AssemblyApi(*s_).addMate(def, name);
}

bool AssemblyState::mateHasSide(const std::string& type, const std::array<std::string, 2>& refs, const std::optional<regen::MateRefModes>& modes, const regen::MateOptions& o) const {
    return AssemblyApi(*s_).mateHasSide(type, refs, modes, o);
}

regen::MateOptionsOffered AssemblyState::mateOptionsOffered(const std::string& type, const std::array<std::string, 2>& refs, const std::optional<regen::MateRefModes>& modes) const {
    return AssemblyApi(*s_).mateOptionsOffered(type, refs, modes);
}

std::optional<double> AssemblyState::mateCurrentValue(const std::string& type, const std::array<std::string, 2>& refs) const {
    return AssemblyApi(*s_).mateCurrentValue(type, refs);
}

std::optional<int> AssemblyState::mateRefTeeth(const std::string& ref) const {
    return AssemblyApi(*s_).mateRefTeeth(ref);
}

bool AssemblyState::mateCoincidenceImpossible(const std::array<std::string, 2>& refs) const {
    return AssemblyApi(*s_).mateCoincidenceImpossible(refs);
}

MateTurnKind AssemblyState::mateTurnKind(const std::string& type, const std::array<std::string, 2>& refs, const std::optional<regen::MateRefModes>& modes, const regen::MateOptions& o) const {
    return AssemblyApi(*s_).mateTurnKind(type, refs, modes, o);
}

regen::MateRefModes AssemblyState::mateDefaultRefModes(const std::string& type, const std::array<std::string, 2>& refs) const {
    return AssemblyApi(*s_).mateDefaultRefModes(type, refs);
}

std::optional<regen::MatePrimitive> AssemblyState::matePrimitive(const std::string& ref) const {
    return AssemblyApi(*s_).matePrimitive(ref);
}

std::vector<DerivedRef> AssemblyState::faceDerivedRefs(const std::string& faceRef) const {
    return AssemblyApi(*s_).faceDerivedRefs(faceRef);
}

std::vector<FaceAxis> AssemblyState::faceAxes(const std::string& path) const {
    return AssemblyApi(*s_).faceAxes(path);
}

Status AssemblyState::deleteMate(const std::string& id) {
    return AssemblyApi(*s_).deleteMate(id);
}

Status AssemblyState::renameMate(const std::string& id, const std::string& name) {
    return AssemblyApi(*s_).renameMate(id, name);
}

Status AssemblyState::setMateSuppressed(const std::string& id, bool suppressed) {
    return AssemblyApi(*s_).setMateSuppressed(id, suppressed);
}

Status AssemblyState::setExploded(bool active, bool reset) {
    return AssemblyApi(*s_).setExploded(active, reset);
}

Result<std::string> AssemblyState::addExplodedView(const std::optional<std::string>& name) { return AssemblyApi(*s_).addExplodedView(name); }

Status AssemblyState::setExplodedView(const std::string& id) { return AssemblyApi(*s_).setExplodedView(id); }

Status AssemblyState::renameExplodedView(const std::string& id, const std::string& name) {
    return AssemblyApi(*s_).renameExplodedView(id, name);
}

Status AssemblyState::deleteExplodedView(const std::string& id) { return AssemblyApi(*s_).deleteExplodedView(id); }

Status AssemblyState::setExplodeLines(const std::string& id, bool show) { return AssemblyApi(*s_).setExplodeLines(id, show); }

std::vector<std::vector<std::array<double, 3>>> AssemblyState::explodeLines() const { return AssemblyApi(*s_).explodeLines(); }

Status AssemblyState::setExplodeLinePoints(const std::string& id, const std::string& instance,
                                           const std::vector<std::array<double, 3>>& points) {
    return AssemblyApi(*s_).setExplodeLinePoints(id, instance, points);
}

Result<std::string> AssemblyState::addInstancePattern(const Json& def, const std::optional<std::string>& name) {
    return AssemblyApi(*s_).addInstancePattern(def, name);
}

Status AssemblyState::updateInstancePattern(const std::string& id, const Json& def) {
    return AssemblyApi(*s_).updateInstancePattern(id, def);
}

Status AssemblyState::deleteInstancePattern(const std::string& id) {
    return AssemblyApi(*s_).deleteInstancePattern(id);
}

Status AssemblyState::renameInstancePattern(const std::string& id, const std::string& name) {
    return AssemblyApi(*s_).renameInstancePattern(id, name);
}

Status AssemblyState::setInstancePatternSuppressed(const std::string& id, bool suppressed) {
    return AssemblyApi(*s_).setInstancePatternSuppressed(id, suppressed);
}

Result<std::string> AssemblyState::addDrive(const Json& def) { return AssemblyApi(*s_).addDrive(def); }

Status AssemblyState::updateDrive(const std::string& id, const Json& def) { return AssemblyApi(*s_).updateDrive(id, def); }

Status AssemblyState::deleteDrive(const std::string& id, bool wheels) { return AssemblyApi(*s_).deleteDrive(id, wheels); }

Result<PreviewId> AssemblyState::previewDrive(const Json& def, const std::optional<std::string>& editing) {
    return AssemblyApi(*s_).previewDrive(def, editing);
}

Result<Json> AssemblyState::driveInfo(const std::string& id) { return AssemblyApi(*s_).driveInfo(id); }

Result<std::string> AssemblyState::createDriveFromShafts(const std::vector<DriveShaft>& wheels, const Json& def) {
    return AssemblyApi(*s_).createDriveFromShafts(wheels, def);
}

Status AssemblyState::updateDriveFromShafts(const std::string& id, const std::vector<DriveShaft>& wheels, const Json& def) {
    return AssemblyApi(*s_).updateDriveFromShafts(id, wheels, def);
}

Result<std::string> AssemblyState::extractFrameMember(const std::string& path) {
    return AssemblyApi(*s_).extractFrameMember(path);
}

Status AssemblyState::moveInstances(const std::map<std::string, Placement>& positions) {
    return AssemblyApi(*s_).moveInstances(positions);
}

Result<std::map<std::string, Placement>> AssemblyState::previewInstanceDrag(const std::string& id, const Placement& to, const std::map<std::string, Placement>* from) {
    return AssemblyApi(*s_).previewInstanceDrag(id, to, from);
}

Result<std::map<std::string, Placement>> AssemblyState::previewInstancePull(const std::string& id, const Vec3& grab, const Vec3& target, const std::map<std::string, Placement>* from) {
    return AssemblyApi(*s_).previewInstancePull(id, grab, target, from);
}

std::string AssemblyState::mateUnitOf(const regen::AssemblyState& st, const std::string& path) {
    return AssemblyApi::mateUnitOf(st, path);
}

Result<MatePreview> AssemblyState::previewMate(const Json& def, const std::optional<std::string>& editing) {
    return AssemblyApi(*s_).previewMate(def, editing);
}

Result<std::vector<Interference>> AssemblyState::interferences() const {
    return AssemblyApi(*s_).interferences();
}

Result<MoldAssembly> AssemblyState::assembleMold(const std::string& part, const Json& options) {
    return AssemblyApi(*s_).assembleMold(part, options);
}

Status AssemblyState::setMoldPosition(double open, double eject) {
    return AssemblyApi(*s_).setMoldPosition(open, eject);
}

Result<MoldCheck> AssemblyState::checkMold() const {
    return AssemblyApi(*s_).checkMold();
}

Result<std::vector<Clearance>> AssemblyState::clearances(double gap) const {
    return AssemblyApi(*s_).clearances(gap);
}

std::vector<std::string> AssemblyState::interferenceMembers() const {
    return AssemblyApi(*s_).interferenceMembers();
}

Result<int> AssemblyState::tabSlotZones(const std::string& a, const std::string& b) const {
    return AssemblyApi(*s_).tabSlotZones(a, b);
}

Result<drawing::CutList> AssemblyState::cutList() const {
    return AssemblyApi(*s_).cutList();
}

Result<std::vector<drawing::NestPlan>> AssemblyState::cutNesting(double stock, double kerf) const {
    return AssemblyApi(*s_).cutNesting(stock, kerf);
}

Result<FrameProfilePreview> AssemblyState::frameProfilePreview(const std::string& library, const std::string& size) const {
    return AssemblyApi(*s_).frameProfilePreview(library, size);
}

std::optional<kernel::SurfaceInfo::Kind> AssemblyState::assemblyFaceKind(const std::string& ref) const {
    return AssemblyApi(*s_).assemblyFaceKind(ref);
}

std::optional<kernel::SurfaceInfo> AssemblyState::assemblyFaceSurface(const std::string& ref) const {
    return AssemblyApi(*s_).assemblyFaceSurface(ref);
}

Result<std::string> AssemblyState::seatLibraryPart(const std::string& packageId, const std::string& size, const std::string& journal, const std::optional<std::string>& shoulder) {
    return AssemblyApi(*s_).seatLibraryPart(packageId, size, journal, shoulder);
}

Result<std::string> AssemblyState::attachLibraryPart(const std::string& packageId, const std::string& size, const std::map<std::string, std::string>& targets, const std::string& standard, const std::map<std::string, std::string>& options) {
    return AssemblyApi(*s_).attachLibraryPart(packageId, size, targets, standard, options);
}

Status AssemblyState::replaceLibraryPart(const std::string& instance, const std::string& packageId, const std::string& size, const std::map<std::string, std::string>& targets) {
    return AssemblyApi(*s_).replaceLibraryPart(instance, packageId, size, targets);
}

Status AssemblyState::replaceLibraryParts(const std::vector<std::string>& instances, const std::string& packageId, const std::string& size, const std::map<std::string, std::string>& targets) {
    return AssemblyApi(*s_).replaceLibraryParts(instances, packageId, size, targets);
}

std::map<std::string, std::string> AssemblyState::libraryAttachmentPlaces(const std::string& instance) const {
    return AssemblyApi(*s_).libraryAttachmentPlaces(instance);
}

Result<std::vector<std::string>> AssemblyState::holeAxisFaces(const std::string& ref, const std::string& preferFace, bool sameHoles) const {
    return AssemblyApi(*s_).holeAxisFaces(ref, preferFace, sameHoles);
}

Result<std::string> AssemblyState::planeFace(const std::string& ref) const {
    return AssemblyApi(*s_).planeFace(ref);
}

Result<exchange::BodyMesh> AssemblyState::instanceTessellation(const std::string& path, const std::string& bodyId, const kernel::TessParams& params, double acceptChordTol) {
    return AssemblyApi(*s_).instanceTessellation(path, bodyId, params, acceptChordTol);
}

Result<Json> AssemblyState::insertPartInContext() {
    return AssemblyApi(*s_).insertPartInContext();
}

Status AssemblyState::setPartContext(const std::string& part, const Json& context) {
    return AssemblyApi(*s_).setPartContext(part, context);
}

Status AssemblyState::freezeContext(const std::string& part, bool frozen) {
    return AssemblyApi(*s_).freezeContext(part, frozen);
}

Status AssemblyState::breakContext(const std::string& part) {
    return AssemblyApi(*s_).breakContext(part);
}

Result<std::optional<ContextInfo>> AssemblyState::contextInfo(const std::string& part) const {
    return AssemblyApi(*s_).contextInfo(part);
}

Result<std::vector<exchange::BodyMesh>> AssemblyState::contextTessellation(const kernel::TessParams& params, double acceptChordTol) {
    return AssemblyApi(*s_).contextTessellation(params, acceptChordTol);
}

Result<InstanceSectionMesh> requestInstanceSectionTessellation(Session& s, const std::string& path, const std::string& bodyId,
                                                                            const kernel::TessParams& params, const std::vector<Json>& defs,
                                                                            double acceptChordTol) {
    return AssemblyApi(s).requestInstanceSectionTessellation(path, bodyId, params, defs, acceptChordTol);
}

Result<exchange::BodyMesh> AssemblyState::instanceSectionTessellation(const std::string& path, const std::string& bodyId, const kernel::TessParams& params, const std::vector<Json>& defs, double acceptChordTol) {
    return AssemblyApi(*s_).instanceSectionTessellation(path, bodyId, params, defs, acceptChordTol);
}

Result<AssemblyMass> AssemblyState::assemblyMassProperties() const {
    return AssemblyApi(*s_).assemblyMassProperties();
}

}
