// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_assembly/api_assembly_export.h"

#include "api/assembly_state_types.h"
#include "base_error/error.h"
#include "base_json/json.h"
#include "dynamics/dynamics.h"
#include "regen_assembly/motion.h"

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace construe::api {
class Session;
}

namespace construe::api_assembly {

struct DynamicsMass {
    std::string instance, name, material;
    double mass = 0;
    Vec3 com = Vec3::Zero();
    std::array<double, 3> moments{0, 0, 0};
    bool manual = false;
};

struct DynamicsGlyph {
    enum class Kind { Spring, Torsion, Load };
    Kind kind = Kind::Spring;
    std::string bodyA, bodyB;
    Vec3 a = Vec3::Zero(), b = Vec3::Zero(), dir = Vec3::Zero();
    bool bodyFixed = false;
};

struct DynamicsResult {
    dynamics::Motion motion;
    std::vector<std::string> bodies, drives, springs;
    std::optional<Error> error;
    std::vector<DynamicsGlyph> glyphs;
    std::map<std::string, std::pair<std::string, Vec3>> matePoints;
};

class CONSTRUE_API_ASSEMBLY_API MotionApi {
public:
    explicit MotionApi(api::Session& s);

    Result<std::string> addMotion(const Json& def, const std::optional<std::string>& name = std::nullopt);
    Status updateMotion(const std::string& id, const Json& def);
    Status renameMotion(const std::string& id, const std::string& name);
    Status deleteMotion(const std::string& id);

    Result<std::shared_ptr<const regen::MotionResult>> solveMotion(const std::string& id, bool continueAfterCollision = false,
                                                                    const std::function<void(double)>& progress = {},
                                                                    const std::function<bool()>& cancelled = {});
    std::shared_ptr<const regen::MotionResult> motionFrames(const std::string& id) const;
    Status applyMotionFrame(const std::string& id, int k);
    Result<regen::DrivePreview> previewDrive(const std::string& mate, const std::string& coordinate, double value,
                                             const std::string& study = {}) const;
    Result<regen::ExtremeResult> checkExtremePositions(const std::string& study = {}) const;
    Result<std::vector<regen::TracePoint>> motionTrace(const std::string& id, const std::string& point, const std::string& relative = {}) const;
    Result<std::string> traceToSketch(const std::string& id, const std::string& point, const std::string& relative = {});

    Result<std::vector<DynamicsMass>> massTable(const std::string& id) const;
    Result<std::shared_ptr<const DynamicsResult>> solveDynamics(const std::string& id, const std::function<void(double)>& progress = {},
                                                                const std::function<bool()>& cancelled = {});
    std::shared_ptr<const DynamicsResult> dynamicsResult(const std::string& id) const;
    Result<std::string> dynamicsCsv(const std::string& id, const std::vector<std::string>& columns) const;

private:
    api::Session& s_;
};

}
