// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_geometry/api_geometry_export.h"

#include "api/geometry_types.h"
#include "drive/belt.h"
#include "drive/design.h"
#include "drive/path.h"
#include "drive/sprocket.h"
#include "sheet/model.h"

#include <optional>
#include <string>
#include <vector>

namespace construe::api {

class Session;

}

namespace construe::api_geometry {

using namespace construe::api;

struct DriveDesignInput {
    std::string kind;
    drive::ChainDesignInput chain;
    std::vector<drive::ChainCandidate> candidates;
    drive::VBeltDesignInput vBelt;
    drive::FlatDesignInput flat;
    drive::RopeHoistInput rope;
    std::vector<drive::RopeCandidate> ropes;
    drive::TractionInput traction;
};
struct DriveDesign {
    std::string kind;
    std::optional<drive::ChainDesign> chain;
    std::optional<drive::VBeltDesign> vBelt;
    std::optional<drive::FlatDesign> flat;
    std::optional<drive::RopeHoist> rope;
    std::optional<drive::TractionDesign> traction;
};

class CONSTRUE_API_GEOMETRY_API Geometry {
public:
    explicit Geometry(Session& s);

    int tessellationCount() const;
    Result<std::vector<BodyInfo>> bodies(const StateRef& ref) const;
    Result<sheet::FlatPattern> flatPattern() const;
    Result<std::vector<exchange::BodyMesh>> sheetOverlaps(bool flat, const kernel::TessParams& params) const;
    static constexpr int PARAM_VIEW_CURVE_SAMPLES = 8;
    static constexpr int PARAM_VIEW_SURF_SAMPLES = 4;
    static constexpr int PARAM_VIEW_SURF_MAX = 200;
    Result<ReferenceGeometry> referenceGeometry(const StateRef& ref) const;
    static Result<PointTableFile> readPointTable(const std::string& path, bool grid, double unitMm);
    std::vector<regen::AssemblyDatum> nestedReferenceGeometry() const;
    Result<exchange::BodyMesh> tessellation(const std::string& bodyId, const StateRef& ref, const kernel::TessParams& params,
                                            double acceptChordTol = 0);
    Result<TopologyInfo> topologyInfo(const std::string& name, const StateRef& ref) const;
    static constexpr double TANGENT_CHAIN_ANGLE = 0.017453292519943295;
    Result<TangentChain> tangentChain(const std::string& edge, const StateRef& ref) const;
    Result<EdgeBlendFrame> edgeBlendFrame(const std::string& edge, const StateRef& ref) const;
    Result<std::vector<MeasureItem>> measure(const std::vector<std::string>& refs, const StateRef& ref) const;
    Result<SelectionResult> selectionCandidates(const std::string& input, const std::vector<std::string>& picks, const StateRef& ref,
                                                const SelectionFilter& filter = {}) const;
    static std::optional<Plane> datumPlane(const std::string& datumId);
    Result<MassInfo> massProperties(const StateRef& ref) const;
    Result<std::vector<regen::ThreadEntry>> threads(const StateRef& ref) const;
    Result<std::vector<regen::GearEntry>> gears(const StateRef& ref) const;
    static Result<gear::Geometry> gearGeometry(double module, int teeth, double shift, bool internal);
    static Result<gear::Geometry> gearGeometry(const gear::Params& p);
    static Result<gear::BevelGeometry> bevelGearGeometry(const gear::BevelParams& p);
    static Result<gear::WormGeometry> wormGearGeometry(const gear::WormParams& p);
    static Result<drive::SprocketGeometry> sprocketGeometry(double t, double d1, double b3, double h, double A, int rows, int z, bool plain);
    static Result<drive::Groove> pulleyGrooveGeometry(const std::string& section, double dp);
    static Result<drive::DrivePath> drivePath(const std::vector<drive::Wheel>& wheels);
    static Result<DriveDesign> driveDesign(const DriveDesignInput& in);

private:
    Session* s_;
};

CONSTRUE_API_GEOMETRY_API Geometry of(Session& s);
CONSTRUE_API_GEOMETRY_API const Geometry of(const Session& s);

}
